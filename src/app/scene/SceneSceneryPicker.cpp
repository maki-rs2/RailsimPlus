#include "SceneSceneryPicker.h"
#include "SlotBatchRow.h"
#include "../plugin_session/SessionFrameStep.h"
#include "StaticMeshCache.h"
#include "SurfaceBoundsTracker.h"
#include "../../world/scene/ScenePlacement.h"
#include "../../plugins/load/ModelMeshHelpers.h"
#include "../../world/alignment/GuidJson.h"
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cstring>
#include <functional>
#include "../../world/alignment/TrackGraph.h"
namespace rs::app {
namespace {
ScenePickItem BuildItem(const rs::world::SceneEntity& entity, const std::vector<int32_t>& switchOptions, const rs::world::TrackGraph& graph, StaticMeshCache& staticMeshCache, std::vector<SceneSlotPool::Slot>& slots, const std::function<int(const rs::world::Guid&)>& findSlotByEntityId) {
    ScenePickItem item;
    item.entityId = entity.guid;
    item.folderUtf8 = entity.folderUtf8;
    item.switchOptions = switchOptions;
    item.definitionFile = entity.definitionFile;
    item.signalModel = entity.isSignalModel;
    item.candidate.worldMatrix = rs::world::ResolveWorldMatrix(entity.placement, graph);

    rs::legacy_plugin::PluginRenderRowBounds instancedBounds;
    if (rs::world::MayUseStaticInstancing(entity) && staticMeshCache.TryGetStaticInstanceBounds(entity.folderUtf8, switchOptions, &instancedBounds,
                                                 entity.isSignalModel, entity.definitionFile) &&
        !instancedBounds.drawsNothing) {
        item.isStaticInstanced = true;
        item.candidate.hasAabb = true;
        std::memcpy(item.candidate.aabbMin, instancedBounds.aabbMin,
                   sizeof(item.candidate.aabbMin));
        std::memcpy(item.candidate.aabbMax, instancedBounds.aabbMax,
                   sizeof(item.candidate.aabbMax));
    } else {
        // 静的インスタンス化対象から外れたScenery(可動部/時間経過アニメ持ち、
        // 発車標プラグイン等)はslotPool_側で個別セッションを持つ。
        const int slotIdx = findSlotByEntityId(entity.guid);
        if (slotIdx >= 0) {
            SceneSlotPool::Slot& slot = slots[static_cast<size_t>(slotIdx)];
            EnsureSceneryPickAabb(slot);
            if (slot.sceneryPick.sceneryPickHasAabb) {
                item.candidate.hasAabb = true;
                std::memcpy(item.candidate.aabbMin, slot.sceneryPick.sceneryPickAabbMin,
                           sizeof(item.candidate.aabbMin));
                std::memcpy(item.candidate.aabbMax, slot.sceneryPick.sceneryPickAabbMax,
                           sizeof(item.candidate.aabbMax));
            }
        }
    }
    return item;
}

// EnsureCache()はregistry.Revision()変化時のみ再構築する(SceneEntity一覧の
// 増減検出用)一方、SceneRegistry::UpdatePlacement()はRevision()を進めない
// (SceneSceneryRuntime.cpp Tick()冒頭のコメント参照)。そのためcandidate.worldMatrix
// をBuildItem時点のまま使い回すと、配置移動後もキャッシュ済みの古い変換行列と
// 新しいAABB(sceneryPick*、Tickのパーツ行列から読む直前に作る)を組み合わせてしまい、
// 「AABBは合っているのに判定位置がズレる」状態になる。AABBだけでなくworldMatrixも
// Collect/TryGetのたびに最新のentity.placementから再解決する。
void RefreshRuntimeState(std::vector<ScenePickItem>& items, const rs::world::SceneRegistry& registry,
                         const rs::world::TrackGraph& graph, std::vector<SceneSlotPool::Slot>& slots,
                         const std::function<int(const rs::world::Guid&)>& findSlotByEntityId) {
    for (ScenePickItem& item : items) {
        const rs::world::SceneEntity* entity = registry.FindEntity(item.entityId);
        if (entity) item.candidate.worldMatrix = rs::world::ResolveWorldMatrix(entity->placement, graph);

        if (item.isStaticInstanced) continue;
        item.candidate.hasAabb = false;
        const int slotIdx = findSlotByEntityId(item.entityId);
        if (slotIdx < 0) continue;
        SceneSlotPool::Slot& slot = slots[static_cast<size_t>(slotIdx)];
        EnsureSceneryPickAabb(slot);
        if (!slot.sceneryPick.sceneryPickHasAabb) continue;
        item.candidate.hasAabb = true;
        std::memcpy(item.candidate.aabbMin, slot.sceneryPick.sceneryPickAabbMin,
                    sizeof(item.candidate.aabbMin));
        std::memcpy(item.candidate.aabbMax, slot.sceneryPick.sceneryPickAabbMax,
                    sizeof(item.candidate.aabbMax));
    }
}

// 信号モデルは個別セッション(slots)を持たないので、静的インスタンス化できず箱が取れない信号は
// hasAabb=falseのまま(位置の点でだけ拾われ、赤い枠は出ない)。
ScenePickItem BuildSignalItem(const rs::world::SceneEntity& entity, const rs::world::TrackGraph& graph,
                              StaticMeshCache& staticMeshCache) {
    std::vector<SceneSlotPool::Slot> noSlots;
    return BuildItem(entity, entity.switchOptions, graph, staticMeshCache, noSlots, [](const rs::world::Guid&) { return -1; });
}

} // namespace

// 最後のtickのパーツ行列を焼き込んだメッシュから、ピッキング用のAABBを作る。
// 定義を持つ組は、定義と行(行が選んだ候補の頂点)から求める。組み立てが要る組は、組み立てのメッシュから求める。
// 箱はどちらも配置の行列を掛ける前の座標。
void EnsureSceneryPickAabb(SceneSlotPool::Slot& slot) {
    if (!slot.sceneryPick.hasLatestPose) return;
    PluginSession& session = slot.session;
    // 行はスイッチの世代で解き直されるので、キャッシュの判定より先に引き、通し番号の変化(候補の変化)も見る。
    const rs::legacy_plugin::PluginRenderRow* row = EnsureSlotRow(slot);
    const bool byRow = !SlotNeedsAssembly(slot, row);
    const uint64_t rowSerial = byRow ? slot.rowCache.serial : 0;
    if (slot.sceneryPick.sceneryPickAabbCached && slot.sceneryPick.pickRowSerial == rowSerial) return;
    slot.sceneryPick.pickRowSerial = rowSerial;
    const std::vector<rs::core::Mat4>& dynamicWorlds = slot.sceneryPick.latestDynamicWorlds;
    if (byRow) {
        std::vector<rs::core::Mat4> definitionWorlds;
        definitionWorlds.reserve(session.plugin.def.parts.size());
        for (size_t i = 0; i < session.plugin.def.parts.size(); ++i)
            definitionWorlds.push_back(DefinitionPartWorld(i, dynamicWorlds, rs::core::Mat4::Identity()));
        const rs::legacy_plugin::PluginRenderRowBounds bounds =
            rs::legacy_plugin::ComputeRowBounds(*session.plugin.renderDefinition, *row, definitionWorlds);
        std::copy(std::begin(bounds.aabbMin), std::end(bounds.aabbMin), slot.sceneryPick.sceneryPickAabbMin);
        std::copy(std::begin(bounds.aabbMax), std::end(bounds.aabbMax), slot.sceneryPick.sceneryPickAabbMax);
        slot.sceneryPick.sceneryPickHasAabb = !bounds.drawsNothing;
        slot.sceneryPick.sceneryPickAabbCached = true;
        return;
    }
    const rs::render::Mesh& assemblyMesh = session.plugin.assemblyMesh;
    const std::vector<rs::core::Mat4> assemblyPartWorlds =
        rs::legacy_plugin::GatherAssemblyPartWorlds(session.plugin, dynamicWorlds);
    size_t skippedPickVertices = 0;
    rs::legacy_plugin::ComputeBakedAabb(assemblyMesh, assemblyPartWorlds,
                                        slot.sceneryPick.sceneryPickAabbMin,
                                        slot.sceneryPick.sceneryPickAabbMax, &skippedPickVertices);
    // デバッグ用: 範囲外partIndexで無変換のまま残った頂点があると、モデル
    // 作成時のローカル座標がそのままAABBへ混入し歪む(BakeStaticPartWorldsの
    // コメント参照)。当たり判定AABBが実モデルより一回り大きく偏る原因の調査に使う。
    if (skippedPickVertices > 0) {
        spdlog::warn("[scenepicking] entity={} folder={} bakedPickMeshの頂点{}件が"
                    "partIndex範囲外で無変換のままAABBへ算入されています(全{}頂点中)",
                    rs::world::GuidToHex(slot.entityId), slot.residency.folderUtf8, skippedPickVertices,
                    assemblyMesh.vertices.size());
    }
    slot.sceneryPick.sceneryPickHasAabb = !assemblyMesh.vertices.empty();
    slot.sceneryPick.sceneryPickAabbCached = true;
}

void SceneSceneryPicker::AppendSignalItems(const SignalModelSet& signalModels, const rs::world::TrackGraph& graph,
                                           StaticMeshCache& staticMeshCache,
                                           std::vector<ScenePickItem>& out) {
    for (const rs::world::SceneEntity& entity : signalModels.Entities()) {
        out.push_back(BuildSignalItem(entity, graph, staticMeshCache));
    }
}

bool SceneSceneryPicker::TryGetSignalItem(const SignalModelSet& signalModels, const rs::world::TrackGraph& graph,
                                          StaticMeshCache& staticMeshCache, const rs::world::Guid& entityId, ScenePickItem& out) {
    const rs::world::SceneEntity* entity = signalModels.FindEntity(entityId);
    if (entity == nullptr) return false;
    out = BuildSignalItem(*entity, graph, staticMeshCache);
    return true;
}

void SceneSceneryPicker::EnsureCache(const rs::world::SceneRegistry& registry, const rs::world::TrackGraph& graph, StaticMeshCache& staticMeshCache, std::vector<SceneSlotPool::Slot>& slots, const std::function<int(const rs::world::Guid&)>& findSlotByEntityId) {
    const uint64_t generation = staticMeshCache.Generation();
    if (registry.Revision() == lastRevision_ && generation == lastCacheGeneration_) return;
    lastCacheGeneration_ = generation;
    lastRevision_ = registry.Revision();
    cachedItems_.clear();
    for (const rs::world::SceneEntity& entity : registry.Entities()) {
        if (entity.category != rs::world::SceneEntityCategory::Scenery) continue;
        if (!rs::world::IsUserPlacement(entity)) continue;
        // 地形(Surface)は配置・選択の対象にしない(下の信号機や踏切のホバーを奪わない)。
        if (IsSurfacePluginFolder(entity.folderUtf8)) continue;
        cachedItems_.push_back(BuildItem(entity, registry.DisplaySwitchOptions(entity), graph, staticMeshCache, slots, findSlotByEntityId));
    }
}

void SceneSceneryPicker::Collect(const rs::world::SceneRegistry& registry, const rs::world::TrackGraph& graph, StaticMeshCache& staticMeshCache, std::vector<SceneSlotPool::Slot>& slots, const std::function<int(const rs::world::Guid&)>& findSlotByEntityId, std::vector<ScenePickItem>& out) {
    EnsureCache(registry, graph, staticMeshCache, slots, findSlotByEntityId);
    RefreshRuntimeState(cachedItems_, registry, graph, slots, findSlotByEntityId);
    out = cachedItems_;
}

bool SceneSceneryPicker::TryGet(const rs::world::SceneRegistry& registry, const rs::world::TrackGraph& graph, StaticMeshCache& staticMeshCache, std::vector<SceneSlotPool::Slot>& slots, const std::function<int(const rs::world::Guid&)>& findSlotByEntityId, const rs::world::Guid& entityId, ScenePickItem& out) {
    EnsureCache(registry, graph, staticMeshCache, slots, findSlotByEntityId);
    RefreshRuntimeState(cachedItems_, registry, graph, slots, findSlotByEntityId);
    for (const ScenePickItem& item : cachedItems_) {
        if (item.entityId == entityId) {
            out = item;
            return true;
        }
    }
    return false;
}
} // namespace rs::app
