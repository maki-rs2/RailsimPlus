#include "SlotBatchRow.h"

#include <algorithm>

#include "../../plugins/load/ModelMeshHelpers.h"
#include "../plugin_session/PluginSession.h"
#include "ParsedPluginCache.h"

// スロットを定義と行から描く判定。GPU に触れないので、バッチを作る SlotBatchRow.cpp とは別にしている。
namespace rs::app {
namespace {

} // namespace

bool JointForcesAssembly(const PluginSession& session, bool isTrainCar) {
    return isTrainCar && session.hasUnresolvedJointPart;
}

bool DrawsFromDefinitionRow(const PluginSession& session) {
    const rs::legacy_plugin::PluginRenderDefinition* definition = session.plugin.renderDefinition.get();
    return definition != nullptr && !definition->hasStretchZy && !session.HasDynamicStretchZy();
}

const rs::legacy_plugin::PluginRenderRow* EnsureSlotRow(const PluginSession& session,
                                                        uint64_t residencyGeneration, SlotRowCache& cache) {
    if (!DrawsFromDefinitionRow(session)) return nullptr;
    const rs::legacy_plugin::PluginRenderDefinition& definition = *session.plugin.renderDefinition;
    if (cache.definition != &definition || cache.switchGeneration != session.SwitchGeneration() ||
        cache.residencyGeneration != residencyGeneration) {
        cache.row = rs::legacy_plugin::ResolvePluginRenderRow(definition, session.ActiveSwitchTriggers(),
            session.DayAlpha(), session.MaterialBakeMode() == PluginSession::BakeMode::RuntimeEvaluated,
            session.RuntimeTextureSwitches());
        cache.definition = &definition;
        cache.switchGeneration = session.SwitchGeneration();
        cache.residencyGeneration = residencyGeneration;
        ++cache.serial;
    }
    return &cache.row;
}

const rs::legacy_plugin::PluginRenderRow* EnsureSlotRow(const SceneSlotPool::Slot& slot) {
    return EnsureSlotRow(slot.session, slot.residency.generation, slot.rowCache);
}

bool SlotDrawsNothing(const PluginSession& session, const rs::legacy_plugin::PluginRenderRow* row) {
    if (row != nullptr && DrawsFromDefinitionRow(session))
        return rs::legacy_plugin::RowDrawsNothing(*session.plugin.renderDefinition, *row);
    return session.plugin.assemblyPlacements.empty() || session.plugin.assemblyMesh.vertices.empty() ||
           session.plugin.assemblyMesh.indices.empty();
}

bool RowSlotDrawsNothing(const SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row) {
    return !SlotNeedsAssembly(slot, row) && SlotDrawsNothing(slot.session, row);
}

SlotDrawCandidate MakeSlotDrawCandidate(const PluginSession& session, bool isTrainCar,
                                        const rs::legacy_plugin::PluginRenderRow* row) {
    SlotDrawCandidate candidate;
    candidate.dynamicStretchZy = session.HasDynamicStretchZy();
    candidate.definition = session.plugin.renderDefinition.get();
    candidate.unresolvedJoint = JointForcesAssembly(session, isTrainCar);
    candidate.emptyAssembly = SlotDrawsNothing(session, row);
    return candidate;
}

bool SlotNeedsAssembly(const SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row) {
    return row == nullptr || JointForcesAssembly(slot.session, slot.isTrainCar);
}

void ReleaseSlotMeshState(SceneSlotPool::Slot& slot) {
    slot.hasGpuMesh = false;
    slot.rowMesh = {};
    // スロットで描いた状態も戻し、上げ直したあとの最初のフレームで姿勢と材質を書き直す。
    slot.sceneryDraw.drawnBySlot = false;
}

bool UpdateSlotDynamicModels(SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row) {
    if (!SlotNeedsAssembly(slot, row)) return false;
    return slot.session.UpdateDynamicModels(slot.session.ActiveSwitchTriggers());
}

bool RequestSlotMeshIfOutdated(SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row) {
    SceneSlotPool::SlotRowMesh& state = slot.rowMesh;
    // メッシュを持たないスロットは、描く段が上げる(控えは、メッシュを手放したときに ReleaseSlotMeshState が捨てている)。
    if (!slot.hasGpuMesh) return false;
    static const std::string kAssemblyKey;
    const bool byRow = !SlotNeedsAssembly(slot, row);
    if (byRow) {
        // 行を解き直したときだけキーを作る。
        if (state.checkedRowSerial != slot.rowCache.serial) {
            state.wantedKey = MakePluginRowGeometryKey(*slot.session.plugin.renderDefinition, *row);
            state.checkedRowSerial = slot.rowCache.serial;
        }
    }
    const std::string& wanted = byRow ? state.wantedKey : kAssemblyKey;
    if (wanted == state.geometryKey || wanted == state.requestedKey) return false;
    state.requestedKey = wanted;
    return true;
}

bool CanDrawSlotByBatch(const PluginSession& session, bool isTrainCar) {
    // 読込の時点なので控えが無い。その場で行を1回だけ解く。
    SlotRowCache cache;
    SlotDrawCandidate candidate =
        MakeSlotDrawCandidate(session, isTrainCar, EnsureSlotRow(session, 0, cache));
    candidate.hasBatchKey = candidate.definition != nullptr;
    return !FirstSlotDrawReason(candidate).has_value();
}

} // namespace rs::app
