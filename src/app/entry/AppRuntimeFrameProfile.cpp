//
// AppRuntimeFrameProfile.cpp - フレームの終わりに、計測の記録(FrameProfiler)へ1フレームぶんを入れる
//
#include "AppRuntimeFrameInternal.h"

#include <chrono>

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

} // namespace rs::app
