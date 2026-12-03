//
// AppRuntimeFrameProfile.cpp - フレームの終わりに、計測の記録(FrameProfiler)へ1フレームぶんを入れる
//
#include "AppRuntimeFrameInternal.h"

#include <chrono>

#include <spdlog/spdlog.h>

#include "../action/FormationAction.h"
#include "../../world/alignment/GuidJson.h"

namespace rs::app {

namespace {

// 描画まわりのCPU区間の内訳から写す列。
struct CpuRenderColumn {
    FrameMetric metric;
    double CpuRenderBreakdown::*value;
};
constexpr CpuRenderColumn kCpuRenderColumns[] = {
    {FrameMetric::AppRenderMs, &CpuRenderBreakdown::appRenderMs},
    {FrameMetric::BeginFrameMs, &CpuRenderBreakdown::beginFrameMs},
    {FrameMetric::EnvironmentUpdateMs, &CpuRenderBreakdown::environmentUpdateMs},
    {FrameMetric::RendererMs, &CpuRenderBreakdown::rendererMs},
    {FrameMetric::CullMs, &CpuRenderBreakdown::cullMs},
    {FrameMetric::CullDrawnSlots, &CpuRenderBreakdown::cullDrawnSlots},
    {FrameMetric::CullTotalSlots, &CpuRenderBreakdown::cullTotalSlots},
    {FrameMetric::LocalLightGridMs, &CpuRenderBreakdown::localLightGridMs},
    {FrameMetric::LocalLightCount, &CpuRenderBreakdown::localLightCount},
    {FrameMetric::LocalLightDropped, &CpuRenderBreakdown::localLightDropped},
    {FrameMetric::LocalLightMaxCellCount, &CpuRenderBreakdown::localLightMaxCellCount},
    {FrameMetric::LocalLightOverflow, &CpuRenderBreakdown::localLightOverflow},
    {FrameMetric::BatchSyncMs, &CpuRenderBreakdown::batchSyncMs},
    {FrameMetric::ShadowCpuMs, &CpuRenderBreakdown::shadowCpuMs},
    {FrameMetric::MeshRecordMs, &CpuRenderBreakdown::meshRecordMs},
    {FrameMetric::Overlay2dMs, &CpuRenderBreakdown::overlay2dMs},
    {FrameMetric::RmlUiRecordMs, &CpuRenderBreakdown::rmlUiRecordMs},
    {FrameMetric::EndFrameMs, &CpuRenderBreakdown::endFrameMs},
    {FrameMetric::OverlayPolylines, &CpuRenderBreakdown::overlayPolylines},
    {FrameMetric::OverlayPolylinePoints, &CpuRenderBreakdown::overlayPolylinePoints},
    {FrameMetric::OverlayCircles, &CpuRenderBreakdown::overlayCircles},
    {FrameMetric::OverlayRects, &CpuRenderBreakdown::overlayRects},
    {FrameMetric::OverlayTexts, &CpuRenderBreakdown::overlayTexts},
};

// Appから読む列(Present・GPU待ち・パス別のGPU実時間)。
struct AppTimingColumn {
    FrameMetric metric;
    double (App::*value)() const;
};
constexpr AppTimingColumn kAppTimingColumns[] = {
    {FrameMetric::PresentMs, &App::LastPresentMs},
    {FrameMetric::FrameWaitMs, &App::LastFrameWaitMs},
    {FrameMetric::GpuFrameMs, &App::LastGpuFrameMs},
    {FrameMetric::GpuOpaqueMs, &App::LastGpuOpaqueMs},
    {FrameMetric::GpuTransMs, &App::LastGpuTransparentMs},
    {FrameMetric::GpuCompositeMs, &App::LastGpuCompositeMs},
    {FrameMetric::GpuTonemapMs, &App::LastGpuTonemapMs},
    {FrameMetric::GpuAtmosphereMs, &App::LastGpuAtmosphereMs},
    {FrameMetric::GpuIblMs, &App::LastGpuIblMs},
    {FrameMetric::GpuShadowMs, &App::LastGpuShadowMs},
    {FrameMetric::GpuBloomMs, &App::LastGpuBloomMs},
    {FrameMetric::GpuFxaaMs, &App::LastGpuFxaaMs},
    {FrameMetric::GpuPrepassMs, &App::LastGpuPrepassMs},
    {FrameMetric::GpuAoMs, &App::LastGpuAoMs},
    {FrameMetric::GpuMotionBlurMs, &App::LastGpuMotionBlurMs},
    {FrameMetric::GpuDepthOfFieldMs, &App::LastGpuDepthOfFieldMs},
    {FrameMetric::GpuVolumetricFogMs, &App::LastGpuVolumetricFogMs},
    {FrameMetric::GpuCloudMs, &App::LastGpuCloudMs},
    {FrameMetric::GpuCloudShadowMs, &App::LastGpuCloudShadowMs},
};

} // namespace

void RecordFrameProfile(FrameLoopState& loopState, FrameScratch& scratch) {
    if (!loopState.frameProfiler.Recording()) return;
    const App& app = loopState.globals.app;
    FrameProfileRecord& record = scratch.profile;
    record[FrameMetric::CpuFrameMs] =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - scratch.tCpuFrame0).count();
    record[FrameMetric::DeltaTimeMs] = loopState.deltaSeconds * 1000.0;
    record[FrameMetric::GameTicks] = static_cast<double>(scratch.gameTicksThisFrame);
    const CpuRenderBreakdown& cpuRender = app.LastCpuRenderBreakdown();
    for (const CpuRenderColumn& column : kCpuRenderColumns) record[column.metric] = cpuRender.*column.value;
    for (const AppTimingColumn& column : kAppTimingColumns) record[column.metric] = (app.*column.value)();
    loopState.frameProfiler.Record(record);
}

namespace {

// --train-view: 列車が出るのを待つ上限のフレーム数。
constexpr int kStartupTrainViewMaxWaitFrames = 600;

// アクティブSceneの最初の列車へ、画面の操作と同じ関数で視点を切り替える。
// 列車がまだ無いか、まだ描かれていない(編成情報カードを出せない)ときはfalse。
bool ApplyStartupTrainView(FrameLoopState& loopState) {
    AppRuntimeGlobals& globals = loopState.globals;
    AppRuntimeState& state = loopState.state;
    FormationAction action({state.pluginSelector, state.sceneRegistry, state.sceneRenderer,
                            state.modePanels.TrainPlacementUi(), state.layoutDocument, globals.cabinCamera,
                            globals.camera, state.localization});
    const FormationViewModel viewModel = action.ViewModel();
    for (const PlacedGroupViewModel& group : viewModel.placedGroups) {
        if (!group.sceneIndex.has_value() || *group.sceneIndex != state.layoutSession.activeIndex) continue;
        rs::core::Vec3 anchor;
        if (!action.ResolveLeadCarAnchor(group.trainId, anchor)) return false;
        if (*state.cli.startupTrainView == AppCommandLine::StartupTrainView::Cabin) {
            action.SetCabinViewActive(group.trainId, true);
        } else if (!rs::world::GuidIsNil(group.sourceFormationId)) {
            action.FollowFormation(group.sourceFormationId);
        } else {
            action.FollowTrain(group.trainId);
        }
        spdlog::info("[train_view] 列車 {} (編成 {}): 運転台視点={} 追従={}", rs::world::GuidToHex(group.trainId),
                     rs::world::GuidToHex(group.sourceFormationId), globals.cabinCamera.active,
                     globals.camera.IsFollowing());
        return true;
    }
    return false;
}

} // namespace

void TickStartupDrivers(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    // --screen と --profile-frames の画面への入口は、同じ関数を通す。
    const auto enterScreen = [&state](const workspace::StartupScreen& screen) {
        if (rmlui::RmlUiWorkspaceView* const view = state.rmlUiIntegration.WorkspaceView()) view->EnterStartupScreen(screen);
    };
    const bool loadSettled = loopState.frame > 0 && !state.startupLayoutPending &&
                             !state.LayoutAction().HasPendingLoad() && !state.LayoutAction().IsLoading() &&
                             !state.sceneRenderer.LoadSettling();
    // --screen: 読込が落ち着いたら1回だけ入る。
    if (loopState.startupScreenPending && loadSettled) {
        loopState.startupScreenPending = false;
        enterScreen(*state.cli.startupScreen);
    }
    // --train-view: 画面に入ったあと、列車が出たら1回だけ切り替える。
    if (loopState.startupTrainViewPending && loadSettled && !loopState.startupScreenPending) {
        if (ApplyStartupTrainView(loopState)) {
            loopState.startupTrainViewPending = false;
        } else if (++loopState.startupTrainViewWaitFrames >= kStartupTrainViewMaxWaitFrames) {
            loopState.startupTrainViewPending = false;
            spdlog::warn("[train_view] アクティブSceneに描かれた列車が無いので切り替えません");
        }
    }
    // --profile-frames: 読込が落ち着いたら次のレイアウトを開く。全部終えたら終了する。
    loopState.profileRun.Tick(state.startupLayoutPending, state.LayoutAction(), state.sceneRenderer,
                              loopState.frameProfiler, enterScreen);
    if (loopState.profileRun.Finished()) PostQuitMessage(0);
}

} // namespace rs::app
