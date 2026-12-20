//
// SceneSlotSynchronizerRebake.cpp
//
// フォルダ一致のparkedスロットを再利用するとき(ResolveOneEntityのreusedSession経路)の、
// スイッチの焼き直しとGPU側の解放。
#include "SceneSlotSynchronizer.h"
#include "SceneSlotSyncInternal.h"
#include "SlotBatchRow.h"

#include <chrono>
#include <array>
#include <string>
#include <vector>

#include "../gpu/App.h"
#include "../plugin_session/PluginSession.h"
#include "StaticMeshCache.h"
#include "../../render/pipeline/MeshPipeline.h"

#include <spdlog/spdlog.h>
#include <magic_enum/magic_enum.hpp>

namespace rs::app {

namespace {

using SceneSlot = SceneSlotPool::Slot;

// 種類ごとに、スイッチを参照する ChangeTexture を全部実行時に評価するか。車両は、ダイヤの手順が
// ユーザースイッチや任意の名前の値を走行中に上書きするので全部評価する。情景・軌道プラグインは、
// 値の変わる経路が表示用の値の変更で、焼き直しに入るため、システムスイッチだけを実行時に評価する。
constexpr bool kRuntimeEvaluatesAllSwitches[] = {false, true, false};
static_assert(std::size(kRuntimeEvaluatesAllSwitches) == magic_enum::enum_count<rs::world::SceneEntityCategory>());
static_assert(static_cast<size_t>(rs::world::SceneEntityCategory::TrackPlugin) == 0);
static_assert(static_cast<size_t>(rs::world::SceneEntityCategory::Car) == 1);
static_assert(static_cast<size_t>(rs::world::SceneEntityCategory::Scenery) == 2);

bool HasSlotMesh(const SyncContext& ctx, const SceneSlot& slot, size_t slotIndex) {
    return slot.hasGpuMesh || ctx.app.HasSceneMesh(static_cast<UINT>(slotIndex));
}

// スイッチを焼き直す前に、スロットのGPUのメッシュを解放する。メッシュが無ければ何もしない。
// 保管前のメッシュを解放せずに上書きすると、GPUが使用中のリソースを書き換えてデバイス喪失を起こす。
// ふだんはGPUの完了を待たずに解放し、テクスチャのプールは残す(フォルダが同じなら画像の顔ぶれは
// ほぼ変わらず、画像の作り直しが切り替えの時間の大半を占めるため)。
// プールを残したまま上げ直し続けると枠は減る一方なので、残りが少なくなったときだけ、
// GPUの完了を待ってプールごと捨て、枠を巻き戻す(表示パターンごとに別の画像を持つプラグインで枠切れを防ぐ)。
void ReleaseSlotMeshForRebake(SyncContext& ctx, const rs::world::SceneEntity& entity, SceneSlot& slot,
                              size_t slotIndex) {
    if (!HasSlotMesh(ctx, slot, slotIndex)) return;
    const UINT gpuSlot = static_cast<UINT>(slotIndex);
    if (ctx.app.ScenePipeline(gpuSlot).RemainingTextureSlots() >= kReuseTexSlotHeadroom) {
        ctx.app.ReleaseSceneSlotMesh(gpuSlot);
    } else {
        ctx.app.ClearSceneSlotGeometryOnly(gpuSlot, kReuseTexSlotHeadroom);
        // 頻繁に出るなら、スロットのテクスチャ枠が足りていない。
        spdlog::debug("[scene] スロット{}のテクスチャ枠が不足のため再構築します(folder={})",
                      slotIndex, entity.folderUtf8);
    }
    ReleaseSlotMeshState(slot);
}

} // namespace

// カメラや時刻の供給タイミングを変えず、セッションの現在値を焼き込みへ引き渡す。
void BakeSwitchOptionsWithProfile(SyncContext& ctx, SceneSlotPool::Slot& slot,
                                  const rs::world::SceneEntity& entity) {
    const SwitchEvaluationInput input =
        slot.session.BuildSwitchEvaluationInput(&ctx.registry.DisplaySwitchOptions(entity));
    // スロットは実行時にも材質を評価し直す。実行時に値が変わるスイッチに依存する
    // テクスチャ差し替えを焼くと、値を戻したときの戻り先が焼き込み後のテクスチャになるため、焼き込まない。
    constexpr PluginSession::BakeMode kBakeMode = PluginSession::BakeMode::RuntimeEvaluated;
    rs::legacy_plugin::RuntimeTextureSwitches runtimeTextureSwitches;
    runtimeTextureSwitches.anySwitch = kRuntimeEvaluatesAllSwitches[static_cast<size_t>(entity.category)];
    if (!ctx.profileEnabled) {
        slot.session.ApplySwitchEvaluation(input);
        slot.session.BakeSwitchMaterials(input, kBakeMode, runtimeTextureSwitches);
        return;
    }
    using ProfClock = std::chrono::steady_clock;
    const ProfClock::time_point tBake0 = ProfClock::now();
    slot.session.ApplySwitchEvaluation(input);
    slot.session.BakeSwitchMaterials(input, kBakeMode, runtimeTextureSwitches);
    ctx.profile.bakeMs +=
        std::chrono::duration<double, std::milli>(ProfClock::now() - tBake0).count();
    ++ctx.profile.bakeCount;
}

void RebakeCarInPlace(SyncContext& ctx, const rs::world::SceneEntity& entity, size_t slotIndex) {
    SceneSlot& slot = ctx.slots[slotIndex];
    BakeSwitchOptionsWithProfile(ctx, slot, entity);
    // 世代と保管の状態は変えない(世代が変わると、個体のキーが変わって速度が前フレームの行列を使えなくなる)。
    const std::vector<int32_t>& shown = ctx.registry.DisplaySwitchOptions(entity);
    slot.residency.AssignContent(entity, shown, MakeSlotContentKey(entity, shown));
    // 焼き込んだ材質はGPUのメッシュと一緒に上がる。GPUのメッシュがあれば解放し、スロットで描くときに
    // 実行時のChangeModelと同じ経路で上げ直す(バッチで描く間は上げない)。
    ReleaseSlotMeshForRebake(ctx, entity, slot, slotIndex);
    slot.carSnapshot.carGeometryDirty = true;
    slot.carSnapshot.carPartBoundsDirty = true;
    slot.carSnapshot.carGpuMeshUploadFailed = false;
    if (ctx.profileEnabled) ++ctx.profile.inPlaceRebakeCount;
}

void RebakeReusedSlot(SyncContext& ctx, const rs::world::SceneEntity& entity, size_t slotIndex) {
    SceneSlot& slot = ctx.slots[slotIndex];
    BakeSwitchOptionsWithProfile(ctx, slot, entity);
    // バッチで描いていたスロットはGPUのメッシュを持たないので、解放するものが無い。
    ReleaseSlotMeshForRebake(ctx, entity, slot, slotIndex);
}

} // namespace rs::app
