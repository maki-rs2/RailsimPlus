#include "StationRunInfoDispatcher.h"

#include <algorithm>

#include <spdlog/spdlog.h>

#include "../../plugins/schema/sidecar/StationSidecar.h"
#include "../../plugins/schema/sidecar/SwitchAssignmentResolve.h"
#include "../../world/alignment/PlatformRegistry.h"
#include "../../world/alignment/TrackGraph.h"
#include "../../world/scene/SceneRegistry.h"
#include "StaticMeshCache.h"
#include "../action/SwitchEditService.h"

namespace rs::app {

void StationRunInfoDispatcher::SetEntry(rs::world::TrainId trainId, const rs::world::Guid& platformId,
                                        const rs::world::TrainRunInfo& info) {
    if (rs::world::GuidIsNil(platformId)) return;
    const std::unordered_map<rs::world::TrainId, TrainStationEntry, rs::world::GuidHash>::iterator existing =
        entries_.find(trainId);
    // 古い番線の分も、決め直す駅に含める。
    if (existing != entries_.end()) dirtyPlatforms_.push_back(existing->second.platformId);
    dirtyPlatforms_.push_back(platformId);
    entries_[trainId] = {platformId, info, ++nextSerial_};
}

void StationRunInfoDispatcher::MarkPlatformLocked(rs::world::TrainId trainId,
                                                   const rs::world::Guid& platformId,
                                                   const rs::world::TrainRunInfo& info) {
    SetEntry(trainId, platformId, info);
}

void StationRunInfoDispatcher::MarkPlatformArrived(rs::world::TrainId trainId,
                                                    const rs::world::Guid& platformId,
                                                    const rs::world::TrainRunInfo& info) {
    SetEntry(trainId, platformId, info);
}

void StationRunInfoDispatcher::MarkPlatformDeparted(rs::world::TrainId trainId) { RemoveTrain(trainId); }

void StationRunInfoDispatcher::RemoveTrain(rs::world::TrainId trainId) {
    const std::unordered_map<rs::world::TrainId, TrainStationEntry, rs::world::GuidHash>::iterator existing =
        entries_.find(trainId);
    if (existing == entries_.end()) return;
    dirtyPlatforms_.push_back(existing->second.platformId);
    entries_.erase(existing);
}

void StationRunInfoDispatcher::Clear() {
    entries_.clear();
    dirtyPlatforms_.clear();
    nextSerial_ = 0;
    seenStructureRevision_.reset();
}

void StationRunInfoDispatcher::ApplyDirtyEvents(
    rs::world::SceneRegistry& registry, StaticMeshCache& cache,
    const rs::world::TrackGraph& graph) {
    ApplyDirtyEvents(registry, graph,
                     [&cache](const rs::world::SceneEntity& entity, const rs::world::TrainRunInfo& info)
                         -> std::optional<StationAssignmentTarget> {
        const rs::legacy_pi::sidecar::StationSidecar& sidecar = cache.TryGetStationSidecar(entity.folderUtf8);
        if (!sidecar.loaded) return std::nullopt;
        StationAssignmentTarget target;
        target.assignment = std::apply(rs::legacy_pi::sidecar::BuildRunInfoSwitchAssignment,
                                       std::tuple_cat(std::tie(sidecar.table), info.AssignmentFields()));
        target.switchDefs = cache.TryGetSwitchDefs(entity.folderUtf8);
        if (target.assignment.empty() || target.switchDefs == nullptr) return std::nullopt;
        return target;
    });
}

void StationRunInfoDispatcher::ApplyDirtyEvents(
    rs::world::SceneRegistry& registry, const rs::world::TrackGraph& graph,
    const StationAssignmentResolver& resolver) {
    // 個体の追加・削除・差し替えで、レジストリが上書きの表を捨てることがある。構成が変わったフレームだけ、
    // 割り当てを持つ番線の駅を決め直す(同じ表示なら通知しない)。
    if (seenStructureRevision_ != registry.StructureRevision()) {
        seenStructureRevision_ = registry.StructureRevision();
        for (const std::pair<const rs::world::TrainId, TrainStationEntry>& item : entries_)
            dirtyPlatforms_.push_back(item.second.platformId);
    }
    // 番線がグラフに無い(別の情景・消えた)ものは飛ばす。
    std::vector<rs::world::Guid> stations;
    for (const rs::world::Guid& platformId : dirtyPlatforms_) {
        const rs::world::PlatformStopInfo* platform = rs::world::FindPlatformById(graph, platformId);
        if (platform == nullptr || rs::world::GuidIsNil(platform->stationEntity)) continue;
        if (std::find(stations.begin(), stations.end(), platform->stationEntity) == stations.end())
            stations.push_back(platform->stationEntity);
    }
    dirtyPlatforms_.clear();
    for (const rs::world::Guid& station : stations) ReconcileStation(registry, graph, station, resolver);
}

void StationRunInfoDispatcher::ReconcileStation(
    rs::world::SceneRegistry& registry, const rs::world::TrackGraph& graph,
    const rs::world::Guid& stationEntity, const StationAssignmentResolver& resolver) {
    const rs::world::SceneEntity* entity = registry.FindEntity(stationEntity);
    if (entity == nullptr) return;

    const TrainStationEntry* newest = nullptr;
    for (const std::pair<const rs::world::TrainId, TrainStationEntry>& item : entries_) {
        const rs::world::PlatformStopInfo* platform = rs::world::FindPlatformById(graph, item.second.platformId);
        if (platform == nullptr || platform->stationEntity != stationEntity) continue;
        if (newest == nullptr || item.second.serial > newest->serial) newest = &item.second;
    }

    std::optional<StationAssignmentTarget> target;
    if (newest != nullptr) target = resolver(*entity, newest->runInfo);
    if (!target.has_value()) {
        SwitchEditService({.registry = &registry}).ClearRunOverrides(stationEntity);
        return;
    }
    ApplySwitchAssignment(registry, stationEntity, *target->switchDefs, target->assignment,
                          entity->folderUtf8);
}

bool StationRunInfoDispatcher::ApplySwitchAssignment(
    rs::world::SceneRegistry& registry, const rs::world::Guid& entityId,
    const std::vector<rs::legacy_pi::SwitchDef>& switchDefs,
    const rs::legacy_pi::sidecar::SwitchAssignment& assignment,
    const std::string& folderUtf8) {
    if (registry.FindEntity(entityId) == nullptr) return false;

    std::vector<std::string> ignoredKeys;
    // 値が今の表示と同じ番号も上書きの表へ渡す。残さないと、停車中に保存値を変えたとき
    // その番号の表示が割り当てから外れる。表示が変わらないときの通知は、書く側が止める。
    const std::vector<std::pair<size_t, int32_t>> values =
        rs::legacy_pi::sidecar::ResolveSwitchAssignmentValues(switchDefs, assignment, &ignoredKeys);

    // 運行に合わせた表示なので保存値は変えない。
    rs::world::SceneRegistry::RunSwitchOverrides overrides;
    for (const std::pair<size_t, int32_t>& value : values) overrides[value.first] = value.second;
    const bool applied = registry.ReplaceRuntimeSwitchOptions(entityId, std::move(overrides));

    if (!ignoredKeys.empty()) {
        std::string ignoredKeysText;
        for (size_t index = 0; index < ignoredKeys.size(); ++index) {
            if (index != 0) ignoredKeysText += ", ";
            ignoredKeysText += ignoredKeys[index];
        }
        spdlog::warn("[plugin_sidecar] フォルダ'{}'で、未知またはシステムのスイッチラベルを無視しました: {}",
                     folderUtf8, ignoredKeysText);
    }
    return applied;
}

} // namespace rs::app
