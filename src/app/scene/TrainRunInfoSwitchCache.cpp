#include "TrainRunInfoSwitchCache.h"

#include <tuple>
#include <utility>

#include <spdlog/spdlog.h>

#include "../../plugins/schema/sidecar/StationSidecar.h"
#include "../../plugins/schema/sidecar/SwitchAssignmentResolve.h"
#include "../../plugins/schema/sidecar/TrainSidecar.h"
#include "../action/SwitchEditService.h"
#include "../../world/scene/SceneRegistry.h"

namespace rs::app {

void TrainRunInfoSwitchCache::PrepareTrain(rs::world::TrainId trainId,
    const rs::world::TrainRunInfo* runInfo, uint64_t generation) {
    if (generation_ != generation) {
        Clear();
        generation_ = generation;
    }
    static const rs::world::TrainRunInfo kEmpty;
    const rs::world::TrainRunInfo& current = runInfo != nullptr ? *runInfo : kEmpty;
    TrainEntry& entry = trains_[trainId];
    if (entry.runInfo == current) return;
    // 割り当てに使わない項目(直近発車駅・停車駅)だけが変わったときは、車両ごとの割り当てを作り直さない。
    const bool sameAssignment = entry.runInfo.AssignmentFields() == current.AssignmentFields();
    entry.runInfo = current;
    if (!sameAssignment) entry.cars.clear();
}

const rs::legacy_pi::sidecar::SwitchAssignment& TrainRunInfoSwitchCache::AssignmentFor(
    rs::world::TrainId trainId, const rs::world::Guid& carId, const std::string& folder,
    const std::string& definitionFile, const std::vector<rs::legacy_pi::SwitchDef>& switchDefs, const SidecarGetter& getSidecar,
    rs::world::SceneRegistry& registry) {
    using namespace rs::legacy_pi::sidecar;
    TrainEntry& entry = trains_.at(trainId);
    const auto cached = entry.cars.find(carId);
    // 控えは、同じプラグイン(フォルダと定義ファイルが同じ)で作ったものだけ使う。置き換えたあとは作り直す。
    const bool sameSource = cached != entry.cars.end() && cached->second.folder == folder &&
                            cached->second.definitionFile == definitionFile;
    if (sameSource && (cached->second.assignment.empty() || !registry.RuntimeSwitchOverrides(carId).empty()))
        return cached->second.assignment;
    SwitchAssignment assignment;
    const SwitchEditService edits({.registry = &registry});
    edits.ClearRunOverrides(carId);
    if (sameSource) {
        // 同じGUIDの車両が削除後に戻ったときは、残っている割り当てを再び結ぶ。
        assignment = cached->second.assignment;
    } else {
        const TrainSidecar& sidecar = getSidecar(folder);
        if (sidecar.loaded) {
            const rs::world::TrainRunInfo& info = entry.runInfo;
            assignment = std::apply(BuildRunInfoSwitchAssignment,
                                    std::tuple_cat(std::tie(sidecar.table), info.AssignmentFields()));
        }
    }
    bool ignored = false;
    for (auto it = assignment.begin(); it != assignment.end();) {
        const std::optional<size_t> index = FindWritableSwitchIndex(switchDefs, it->first);
        if (index.has_value()) {
            edits.Set(carId, SwitchLayer::RunOverride, *index, it->second);
            ++it;
        } else {
            ignored = true;
            it = assignment.erase(it);
        }
    }
    if (ignored && warnedFolders_.insert(folder).second)
        spdlog::warn("[plugin_sidecar] フォルダ'{}'で、未知またはシステムのスイッチラベルを無視しました", folder);
    return entry.cars.insert_or_assign(carId, CarAssignment{folder, definitionFile, std::move(assignment)})
        .first->second.assignment;
}

void TrainRunInfoSwitchCache::Remove(rs::world::TrainId trainId) { trains_.erase(trainId); }

void TrainRunInfoSwitchCache::Clear() {
    trains_.clear();
    warnedFolders_.clear();
}

} // namespace rs::app
