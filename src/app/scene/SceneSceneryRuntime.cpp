#include "../gpu/App.h"
#include "SceneSceneryRuntime.h"
#include "ViewContext.h"
#include "../../render/RenderPrecision.h"
#include "ParsedPluginCache.h"
#include "SlotBatchRow.h"

#include <optional>
#include <cstring>
#include <cstdlib>
#include "PlatformParentDriver.h"
#include "../plugin_session/PluginRuntimeApplier.h"
#include "../plugin_session/SessionFrameStep.h"
#include "../../plugins/load/ModelMeshHelpers.h"
#include "../../plugins/load/runtime/SoundEffectWorldTracker.h"
#include "../../plugins/load/runtime/StretchZyRuntime.h"
#include "../../world/alignment/GuidJson.h"
#include "../../world/scene/ScenePlacement.h"
#include <spdlog/spdlog.h>
#include "../../world/alignment/TrackGraph.h"
namespace rs::app {
namespace {
// `_CAMDIST`を参照するスロットだけ、配置のワールド位置(行列の平行移動成分)から視点距離を
// 更新する。参照しないスロットでは配置行列の計算ごと省く。量子化で値が変わらなければ
// RefreshSwitchGeneration()が世代を進めないので、毎tick呼んでも再ベイクは起きない。
// RefreshSwitchGeneration()より前に呼ぶこと。
void UpdateSceneryCamDist(PluginSession& session, const rs::world::SceneEntity& entity,
                          const rs::world::TrackGraph& graph, const float eye[3],
                          float viewerFovYRadians) {
    if (!session.ReferencesCamDist()) return;
    const rs::core::Mat4 world = rs::world::ResolveWorldMatrix(entity.placement, graph);
    const float unitOrigin[3] = {world.m[12], world.m[13], world.m[14]};
    session.UpdateCamDist(eye, unitOrigin, viewerFovYRadians);
}

// 参照している視点・光源の基準姿勢が、前回パーツ行列を計算したときと同じか。
bool ViewFramesUnchanged(const PluginSession& session, const SystemJointFrames& cached,
                         const SystemJointFrames& current) {
    if (session.referencesCameraFrame &&
        std::memcmp(cached.camera.m, current.camera.m, sizeof(current.camera.m)) != 0)
        return false;
    return !session.referencesLightFrame ||
           std::memcmp(cached.light.m, current.light.m, sizeof(current.light.m)) == 0;
}

// ChangeModelでジオメトリが差し替わったスロット(または未アップロードのスロット)の
// GPUメッシュを再アップロードする。上げ直したら真を返す。
bool UploadSceneryGeometryIfNeeded(App& app, SceneSlotPool::Slot& slot, size_t slotIndex,
                                   const rs::legacy_plugin::PluginRenderRow* row) {
    if (slot.sceneryGpuMeshUploadFailed || !(slot.sceneryGeometryDirty || !slot.hasGpuMesh)) return false;
    if (SlotDrawsNothing(slot.session, row)) {
        slot.sceneryGpuMeshUploadFailed = true;
        return false;
    }
    if (UploadSlotMesh(app, slot, slotIndex, row)) {
        slot.sceneryGeometryDirty = false;
        return true;
    }
    slot.sceneryGpuMeshUploadFailed = true;
    return false;
}

// スロットの MeshPipeline で描く個体の、姿勢・材質・アニメを書く。バッチで描いていた個体が戻ってきた
// 最初のフレーム(と、メッシュを上げ直したフレーム)は、パイプラインに前の内容が無いので、すべて書き直す。
// 時間で動くアニメを持つなら真を返す。row は EnsureSlotRow の結果。
bool DrawSceneryBySlot(App& app, SceneSlotPool::Slot& slot, size_t slotIndex,
                       const rs::legacy_plugin::PluginRenderRow* row) {
    SceneSlotPool::ScenerySlotDraw& draw = slot.sceneryDraw;
    PluginSession& session = slot.session;
    const UINT gpuSlot = static_cast<UINT>(slotIndex);
    // 行が何も描かない間は、上げずに隠す。失敗の印を立てないので、行が変われば次のフレームで描ける。
    if (RowSlotDrawsNothing(slot, row)) {
        app.SetSceneSlotVisible(gpuSlot, false);
        draw.drawnBySlot = false;
        return session.hasTimedAnimation;
    }
    // 定義の行から描く組は、行の候補が変わったときも上げ直す(待たない差し替えに任せるので、先に解放しない)。
    if (RequestSlotMeshIfOutdated(slot, row)) {
        slot.sceneryGeometryDirty = true;
        slot.sceneryGpuMeshUploadFailed = false;
    }
    const bool uploaded = UploadSceneryGeometryIfNeeded(app, slot, slotIndex, row);
    const bool rewrite = uploaded || !draw.drawnBySlot;
    // 上げたメッシュが定義と行から作ったものなら、バッチと同じ評価と、パーツ定義の並びの行列で描く。
    const std::optional<RowMaterialRoute> route = SlotRowMaterialRoute(slot);
    app.SetSceneSlotVisible(gpuSlot, true);
    if (rewrite || draw.pushedPoseRevision != draw.poseRevision) {
        const std::vector<rs::core::Mat4>& dynamicWorlds = slot.sceneryPick.latestDynamicWorlds;
        app.SetScenePartWorlds(gpuSlot,
                               route ? BuildDefinitionPartXforms(session.plugin.def.parts.size(), dynamicWorlds, slot.cachedEntityWorld)
                                     : BuildAssemblyPartXforms(session, dynamicWorlds, slot.cachedEntityWorld),
                               slot.residency.generation);
        if (slot.hasGpuMesh && !slot.sceneryGeometryDirty && session.HasDynamicStretchZy()) {
            const std::vector<rs::render::MeshVertex> vertices =
                rs::legacy_plugin::BuildStretchZyDynamicVertices(session.plugin, dynamicWorlds);
            if (!vertices.empty()) app.SetSceneDynamicVertices(gpuSlot, vertices);
        }
        draw.pushedPoseRevision = draw.poseRevision;
    }
    draw.drawnBySlot = true;
    slot.batchedFramesWithMesh = 0;
    // 材質(スイッチ値が変化したフレームだけ)とアニメの反映は
    // ApplySessionMaterial と ApplySessionAnimation の順に行う。
    const SessionMaterialApplication application = ApplySessionMaterial(
        app, app.ScenePipeline(gpuSlot), session, slot.appliedMaterialSwitchGeneration, rewrite,
        route ? &*route : nullptr);
    return ApplySessionAnimation(session, slot.appliedMaterialSwitchGeneration, application);
}

}

void SceneSceneryRuntime::UpdateSlotSwitches(SceneSlotPool::Slot& slot, const rs::world::SceneEntity& entity, const rs::world::TrackGraph& graph, const std::unordered_map<rs::world::Guid, rs::sim::StationApproachMask, rs::world::GuidHash>& approachMasks, const TimeSwitchFrame* timeFrame, const ViewContext& view) {
    const bool refreshFrameSwitches = timeFrame != nullptr;
    PluginSession& session = slot.session;
    // 時刻・影・環境マップ由来のシステムスイッチ(_YEAR〜_SEASON、_NIGHT、_SHADOW、_ENVMAP。単体プラグイン表示
    // AppRuntimeFrameSim.cppやCar編成SceneTrainRenderSubmit.cppと同じ呼び出し)。
    // 不変スキップ判定より前に置き、スイッチ変化だけのフレームを取りこぼさない
    // (UpdateStationSwitchesを直後に置く理由と同じ)。
    // 時計・太陽・視点は描画フレームごとに1回決まるので、フレームの最後のtick
    // (描画と静的配置の経路が読む時計と同じ時刻)でだけ書く。
    if (refreshFrameSwitches) {
        session.ApplyTimeSwitches(*timeFrame, !entity.isTemporary || writeCalendarForTemporary_);
        // 視点距離の`_CAMDIST`も同じ理由で不変スキップより前に更新する
        // (列車と同じ UpdateCamDist 呼び出し)。
        UpdateSceneryCamDist(session, entity, graph, view.eye, view.viewerFovYRadians);
    }
    bool stationSwitchesChanged = false;

    // 駅舎の接近判定スイッチ。下の不変スキップは
    // RefreshSwitchGeneration()より前に走るため、スイッチ値だけが変わったフレームを
    // ここで拾ってpartWorldsDirtyを立てないと、静止中の可動部(閉じたままの遮断棒等)が
    // 永久に動き出さない。マスクに載っていない駅舎には0を書き、列車が去れば元へ戻す。
    if (!entity.sourceAddress.empty()) {
        const std::unordered_map<rs::world::Guid, rs::sim::StationApproachMask,
                                 rs::world::GuidHash>::const_iterator
            maskIt = approachMasks.find(entity.guid);
        const rs::sim::StationApproachMask mask =
            (maskIt != approachMasks.end()) ? maskIt->second : rs::sim::StationApproachMask{};
        if (session.UpdateStationSwitches(static_cast<int32_t>(mask.approach1),
                                          static_cast<int32_t>(mask.approach2),
                                          static_cast<int32_t>(mask.stopping))) {
            slot.partWorldsDirty = true;
            stationSwitchesChanged = true;
        }
    }

    // スイッチの確定(RefreshSwitchGeneration+可動部の発動判定)。下の不変スキップより前に行う
    // (スキップされると、スイッチだけが変わったフレームの発動判定が飛んでしまうため)。
    // スイッチ値が変わりうるのは、上の書き込みと、tickの外(UI操作など)だけ。tickの外の変更は
    // フレームの最後のtickで拾う。使い始めたばかりのスロットは、最初の姿勢計算の前に確定させる。
    const bool switchesMayChange = refreshFrameSwitches || stationSwitchesChanged || slot.partWorldsDirty;
    if (!switchesMayChange) return;
    ConfirmSessionSwitches(session);
    // ChangeModel の組み立ての作り直し(車両のSceneTrainRenderSubmit.cppと同じ)は、組み立てが要る組だけ。
    // 定義を持つ組の候補の変化は、描く段のRequestSlotMeshIfOutdatedが行の通し番号で拾い、メッシュと姿勢を書き直す。
    // 行はスイッチの世代で解くので、世代の確定の後に引く。
    if (UpdateSlotDynamicModels(slot, EnsureSlotRow(slot))) {
        slot.sceneryGeometryDirty = true;
        slot.sceneryGpuMeshUploadFailed = false;
        slot.partWorldsDirty = true;
    }
}

void SceneSceneryRuntime::Tick(App& app, rs::world::SceneRegistry& registry, rs::world::TrackGraph* activeGraph, std::vector<SceneSlotPool::Slot>& slots, uint64_t activeGraphRevision, double dt, const std::unordered_map<rs::world::Guid, rs::sim::StationApproachMask, rs::world::GuidHash>& approachMasks, const rs::world::GameClock& clock, const rs::world::SolarState& sun, double latitudeDeg, double nightThresholdSin, const ViewContext& view, bool refreshFrameSwitches) {
    if (!activeGraph) return; // 呼び出し側が前提を破っている(通常起きない、防御的return)

    lastTickStats_ = {};
    PhaseTimes<SceneryTickPhase>& phases = lastTickStats_.phases;
    // 時刻スイッチの値はどのスロットでも同じなので、書くtickで1回だけ求める。
    const TimeSwitchFrame timeFrame = refreshFrameSwitches
        ? ComputeTimeSwitchFrame(clock, sun, latitudeDeg, nightThresholdSin, app.ShadowsEnabled(), app.EnvMapEnabled())
        : TimeSwitchFrame{};
    // 親の駅を削除された番線のレールは、最後の姿勢で止まらず休止姿勢へ戻す。
    ResetOrphanedParentDeltas(*activeGraph, [&registry](const rs::world::Guid& guid) {
        return registry.FindEntity(guid) != nullptr;
    });
    for (size_t i = 0; i < slots.size(); ++i) {
        if (!slots[i].used || slots[i].isTrainCar) continue;
        ++lastTickStats_.slots;
        const rs::world::SceneEntity* e = registry.FindEntity(slots[i].entityId);
        if (!e) continue; // Sync()未反映の1フレームだけ起こりうる

        SceneSlotPool::Slot& slot = slots[i];
        PluginSession& session = slot.session;
        std::optional<ScopedPhase<SceneryTickPhase>> switchesPhase(std::in_place, phases,
                                                                   SceneryTickPhase::Switches);

        // animationClockSecondsは下のスキップ判定に関わらず必ず毎フレーム進める。
        // 再生位相の実際の反映(PartAnimationRuntime::Update呼び出し)はここでは
        // 行わず、UpdateSceneAnimations()が描画フレームごとに1回まとめて行う
        // (Tick()自体は1フレームに複数回走りうる固定tickループのため、ここで
        // 反映すると同一フレームで重複書き込みが起きる)。
        session.animationClockSeconds += dt;

        UpdateSlotSwitches(slot, *e, *activeGraph, approachMasks,
                           refreshFrameSwitches ? &timeFrame : nullptr, view);
        switchesPhase.reset();

        // entityWorldはSceneRegistry::UpdatePlacementがRevision()を進めないため
        // (=配置の変更をこの比較でしか検出できない)、スロットあたりO(1)で安いことも
        // あり毎フレーム無条件に計算する。
        // 不変スキップ: 前回計算時からentityWorldが変わっておらず、かつ全moverが
        // 静止(位相・回転が動かない)なら、パーツ行列の再計算・GPU反映は無駄になる
        // ため丸ごとスキップする。
        const bool moversSettled = AllMoversSettled(session);
        const bool poseInvariant = !session.requiresDynamicPartWorlds ||
                                   (!session.referencesViewFrame && moversSettled);
        // 視点・光源の基準姿勢を参照していても、可動部が静止していて、参照している基準姿勢が
        // 前回の計算時と同じなら、パーツ行列は変わらない(1フレームの2回目以降のtickは必ずこれに当たる)。
        const bool poseUnchanged =
            poseInvariant || (moversSettled && ViewFramesUnchanged(session, slot.cachedViewFrames, view.worldFrames));
        if (poseUnchanged && !slot.partWorldsDirty &&
            slot.cachedPlacementRevision == e->placementRevision &&
            slot.cachedGraphRevision == activeGraphRevision) {
            ++lastTickStats_.skipped;
            rs::app::ZeroSoundEffectVelocities(session.soundEffectStates);
            continue;
        }

        const rs::core::Mat4 entityWorld = rs::world::ResolveWorldMatrix(e->placement, *activeGraph);
        if (poseUnchanged && !slot.partWorldsDirty &&
            std::memcmp(entityWorld.m, slot.cachedEntityWorld.m, sizeof(entityWorld.m)) == 0) {
            ++lastTickStats_.skipped;
            rs::app::ZeroSoundEffectVelocities(session.soundEffectStates);
            continue;
        }
        ++lastTickStats_.recomputed;

        // 組立表示(plugin.hasAssembly)は複数パーツから成り、各パーツの頂点はpartIndexで
        // パーツ行列を引く。可動部・Joint3D・音源位置・パーツ行列(配置の行列込み)は、
        // UpdateSessionPose で求める(ResolveDynamicPartWorldsはfloat dtを
        // 取るため、ここがdouble→float境界)。
        SessionPoseInput poseInput;
        poseInput.dt = rs::render::ToGpuFloat(dt);
        poseInput.clockSecondsOfDay = clock.SecondsOfDay();
        poseInput.entityWorld = entityWorld;
        poseInput.continuousMotion = !poseInvariant;
        if (session.referencesViewFrame) poseInput.worldFrames = &view.worldFrames;
        std::optional<ScopedPhase<SceneryTickPhase>> posePhase(std::in_place, phases, SceneryTickPhase::Pose);
        SessionPose pose = UpdateSessionPose(session, poseInput);
        posePhase.reset();
        const std::vector<rs::core::Mat4>& dynamicWorlds = pose.dynamicWorlds;
        // 親に追従するレールの今の姿勢。駅のアニメ評価の後に更新する(RailSim II は station->Simulate の中で
        // 駅のアニメ評価に続けて番線のレールを動かす)。描画フレームの車軸解決はこの後に走る。
        {
            const ScopedPhase<SceneryTickPhase> parentPhase(phases, SceneryTickPhase::PlatformParent);
            UpdatePlatformParentDeltas(*activeGraph, e->guid, session.plugin.def, dynamicWorlds, entityWorld);
        }

        {
            const ScopedPhase<SceneryTickPhase> pickPhase(phases, SceneryTickPhase::PickBox);
            slot.sceneryPick.latestDynamicWorlds = dynamicWorlds;
            slot.sceneryPick.hasLatestPose = true;
            slot.sceneryPick.sceneryPickAabbCached = false;
        }

        // GPUへは書かない。描く段(UpdateAnimations)が、バッチかスロットのどちらで描くかを決めて、
        // 版が進んでいれば姿勢を書く(1フレームに複数回走るtickごとには書かない)。
        ++slot.sceneryDraw.poseRevision;
        slot.partWorldsDirty = false;
        slot.cachedEntityWorld = entityWorld;
        slot.cachedViewFrames = view.worldFrames;
        slot.cachedPlacementRevision = e->placementRevision;
        slot.cachedGraphRevision = activeGraphRevision;
    }
}
void SceneSceneryRuntime::UpdateAnimations(App& app, std::vector<SceneSlotPool::Slot>& slots) {
    size_t animatedCount = 0;
    size_t releasedMeshCount = 0;
    batching_.BeginFrame(slots.size());
    for (size_t i = 0; i < slots.size(); ++i) {
        if (!slots[i].used || slots[i].isTrainCar) continue;
        SceneSlotPool::Slot& slot = slots[i];
        const UINT gpuSlot = static_cast<UINT>(i);
        batching_.CountSlot(slot.sceneryPick.hasLatestPose);
        // 姿勢をまだ一度も計算していない個体は、単位行列で原点に出さないよう、描かない。
        if (!slot.sceneryPick.hasLatestPose) {
            app.SetSceneSlotVisible(gpuSlot, false);
            slot.sceneryDraw.drawnBySlot = false;
            continue;
        }
        if (!batching_.TryAddInstance(app, i, slot).has_value()) {
            // バッチで描く間は、スロットの MeshPipeline にも GPU のメッシュにも触れない。
            // 戻ってから一定フレーム経ったら、使われないメッシュを解放する(GPUの完了は待たない)。
            if (ReleaseIdleBatchedSlotMesh(app, slot, i)) ++releasedMeshCount;
            app.SetSceneSlotVisible(gpuSlot, false);
            slot.sceneryDraw.drawnBySlot = false;
            if (slot.session.hasTimedAnimation) ++animatedCount;
            continue;
        }
        if (DrawSceneryBySlot(app, slot, i, EnsureSlotRow(slot))) ++animatedCount;
    }
    batching_.EndFrame(app, slots);
    if (releasedMeshCount > 0)
        spdlog::info("[scene] バッチへ戻った情景のスロットのメッシュを解放しました: {}件", releasedMeshCount);
    if (animatedCount != lastAnimatedSlotCount_) { lastAnimatedSlotCount_ = animatedCount; spdlog::info("[scene] 時間駆動アニメのスロット: {}", animatedCount); }
}
} // namespace rs::app
