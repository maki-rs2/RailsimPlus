//
// FrameProfileRecord.h - 計測の記録の1フレームぶん(列の表と値)
//
// 列は FrameMetric の列挙と kFrameMetrics の表で持つ。CSV の見出しと要約は、この表と、
// 列車・情景のtickの段(PhaseTimes)から作る。列を足すときは、列挙と表に1行ずつ足す。
//
#pragma once

#include <array>
#include <cstddef>

#include <magic_enum/magic_enum.hpp>

#include "../scene/SceneSceneryRuntime.h"
#include "../scene/SceneTrainController.h"
#include "../workspace/CatalogCheck.h"
#include "../workspace/EnumIndex.h"
#include "PhaseTimes.h"

namespace rs::app {

enum class FrameMetric {
    DeltaTimeMs,
    GameTicks,
    CpuFrameMs,          // フレームループ1回(Present・GPU待ちを含む)
    PresentMs,
    FrameWaitMs,         // 次のフレームへ移るときのGPU待ち
    SceneTickMs,         // Sceneのtick(全tick)と車両の提出
    TrainTickMs,
    SceneryTickMs,
    TrainGroups,
    TrainVehicles,
    ScenerySlots,
    ScenerySkipped,
    SceneryRecomputed,
    TrainSubmitMs,       // 描画フレームの車両の提出
    CarRuntimeMs,
    CarPartWorldMs,
    CarBatchMs,
    CarFallbackMs,
    CarFallbackMaterialMs,
    EnsureBatchMs,
    BatchedCars,
    FallbackCars,
    BatchKeys,
    SingleCarKeys,
    ContentKeys,
    Folders,
    ModelSwaps,
    GeometryUploads,
    EnsureBatchCalls,
    EnsureBatchFailures,
    AppRenderMs,
    BeginFrameMs,
    EnvironmentUpdateMs,
    RendererMs,
    CullMs,
    CullDrawnSlots,
    CullTotalSlots,
    LocalLightGridMs,
    LocalLightCount,
    LocalLightDropped,
    LocalLightMaxCellCount,
    LocalLightOverflow,
    BatchSyncMs,
    ShadowCpuMs,
    MeshRecordMs,
    Overlay2dMs,
    RmlUiRecordMs,
    EndFrameMs,
    OverlayPolylines,
    OverlayPolylinePoints,
    OverlayCircles,
    OverlayRects,
    OverlayTexts,
    GpuFrameMs,
    GpuOpaqueMs,
    GpuTransMs,
    GpuCompositeMs,
    GpuTonemapMs,
    GpuAtmosphereMs,
    GpuIblMs,
    GpuShadowMs,
    GpuBloomMs,
    GpuFxaaMs,
    GpuPrepassMs,
    GpuAoMs,
    GpuMotionBlurMs,
    GpuDepthOfFieldMs,
    GpuVolumetricFogMs,
    GpuCloudMs,
    GpuCloudShadowMs,
};

struct FrameMetricInfo {
    FrameMetric metric;
    const char* name;  // CSV の見出し
    bool perTick;      // tickごとの値の合計か(要約で1tickあたりも出す)
    bool showZero = false;  // 上限の検証など、0件も要約へ出す列
};

inline constexpr FrameMetricInfo kFrameMetrics[] = {
    {FrameMetric::DeltaTimeMs, "deltaTimeMs", false},
    {FrameMetric::GameTicks, "gameTicks", false},
    {FrameMetric::CpuFrameMs, "cpuFrameMs", false},
    {FrameMetric::PresentMs, "presentMs", false},
    {FrameMetric::FrameWaitMs, "frameWaitMs", false},
    {FrameMetric::SceneTickMs, "sceneTickMs", false},
    {FrameMetric::TrainTickMs, "trainTickMs", true},
    {FrameMetric::SceneryTickMs, "sceneryTickMs", true},
    {FrameMetric::TrainGroups, "trainGroups", true},
    {FrameMetric::TrainVehicles, "trainVehicles", true},
    {FrameMetric::ScenerySlots, "scenerySlots", true},
    {FrameMetric::ScenerySkipped, "scenerySkipped", true},
    {FrameMetric::SceneryRecomputed, "recomputedSlots", true},
    {FrameMetric::TrainSubmitMs, "trainSubmitMs", false},
    {FrameMetric::CarRuntimeMs, "trainRuntimeMs", false},
    {FrameMetric::CarPartWorldMs, "carPartWorldMs", false},
    {FrameMetric::CarBatchMs, "carBatchMs", false},
    {FrameMetric::CarFallbackMs, "carFallbackMs", false},
    {FrameMetric::CarFallbackMaterialMs, "carFallbackMaterialMs", false},
    {FrameMetric::EnsureBatchMs, "ensureBatchMs", false},
    {FrameMetric::BatchedCars, "batchedCars", false},
    {FrameMetric::FallbackCars, "fallbackCars", false},
    {FrameMetric::BatchKeys, "batchKeys", false},
    {FrameMetric::SingleCarKeys, "singleCarKeys", false},
    {FrameMetric::ContentKeys, "contentKeys", false},
    {FrameMetric::Folders, "folders", false},
    {FrameMetric::ModelSwaps, "modelSwaps", false},
    {FrameMetric::GeometryUploads, "geometryUploads", false},
    {FrameMetric::EnsureBatchCalls, "ensureBatchCalls", false},
    {FrameMetric::EnsureBatchFailures, "ensureBatchFailures", false},
    {FrameMetric::AppRenderMs, "appRenderMs", false},
    {FrameMetric::BeginFrameMs, "beginFrameMs", false},
    {FrameMetric::EnvironmentUpdateMs, "environmentUpdateMs", false},
    {FrameMetric::RendererMs, "rendererMs", false},
    {FrameMetric::CullMs, "cullMs", false},
    {FrameMetric::CullDrawnSlots, "cullDrawnSlots", false},
    {FrameMetric::CullTotalSlots, "cullTotalSlots", false},
    {FrameMetric::LocalLightGridMs, "localLightGridMs", false, true},
    {FrameMetric::LocalLightCount, "localLightCount", false, true},
    {FrameMetric::LocalLightDropped, "localLightDropped", false, true},
    {FrameMetric::LocalLightMaxCellCount, "localLightMaxCellCount", false, true},
    {FrameMetric::LocalLightOverflow, "localLightOverflow", false, true},
    {FrameMetric::BatchSyncMs, "batchSyncMs", false},
    {FrameMetric::ShadowCpuMs, "shadowCpuMs", false},
    {FrameMetric::MeshRecordMs, "meshRecordMs", false},
    {FrameMetric::Overlay2dMs, "overlay2dMs", false},
    {FrameMetric::RmlUiRecordMs, "rmlUiRecordMs", false},
    {FrameMetric::EndFrameMs, "endFrameMs", false},
    {FrameMetric::OverlayPolylines, "overlayPolylines", false},
    {FrameMetric::OverlayPolylinePoints, "overlayPolylinePoints", false},
    {FrameMetric::OverlayCircles, "overlayCircles", false},
    {FrameMetric::OverlayRects, "overlayRects", false},
    {FrameMetric::OverlayTexts, "overlayTexts", false},
    {FrameMetric::GpuFrameMs, "gpuFrameMs", false},
    {FrameMetric::GpuOpaqueMs, "gpuOpaqueMs", false},
    {FrameMetric::GpuTransMs, "gpuTransMs", false},
    {FrameMetric::GpuCompositeMs, "gpuCompositeMs", false},
    {FrameMetric::GpuTonemapMs, "gpuTonemapMs", false},
    {FrameMetric::GpuAtmosphereMs, "gpuAtmosphereMs", false},
    {FrameMetric::GpuIblMs, "gpuIblMs", false},
    {FrameMetric::GpuShadowMs, "gpuShadowMs", false},
    {FrameMetric::GpuBloomMs, "gpuBloomMs", false},
    {FrameMetric::GpuFxaaMs, "gpuFxaaMs", false},
    {FrameMetric::GpuPrepassMs, "gpuPrepassMs", false},
    {FrameMetric::GpuAoMs, "gpuAoMs", false},
    {FrameMetric::GpuMotionBlurMs, "gpuMotionBlurMs", false},
    {FrameMetric::GpuDepthOfFieldMs, "gpuDepthOfFieldMs", false},
    {FrameMetric::GpuVolumetricFogMs, "gpuVolumetricFogMs", false},
    {FrameMetric::GpuCloudMs, "gpuCloudMs", false},
    {FrameMetric::GpuCloudShadowMs, "gpuCloudShadowMs", false},
};
static_assert(std::size(kFrameMetrics) == magic_enum::enum_count<FrameMetric>());
static_assert(workspace::IsCatalogInEnumOrder(kFrameMetrics, &FrameMetricInfo::metric));

// 1フレームぶんの値。tickの統計は、そのフレームのtickぶんを足し込む。
struct FrameProfileRecord {
    std::array<double, magic_enum::enum_count<FrameMetric>()> values{};
    PhaseTimes<TrainTickPhase> trainPhases;
    PhaseTimes<SceneryTickPhase> sceneryPhases;

    double& operator[](FrameMetric metric) { return values[workspace::EnumIndex(metric)]; }
    double operator[](FrameMetric metric) const { return values[workspace::EnumIndex(metric)]; }

    // 1回のtickの統計を足す(1フレームに何回でも)。
    void AddTick(const SceneTrainController::TickStats& train, double trainTickMs,
                 const SceneSceneryRuntime::TickStats& scenery, double sceneryTickMs);
    // 描画フレームの車両の提出の統計を入れる(1フレームに1回)。
    void AddSubmit(const SceneTrainController::RenderSubmitStats& submit);
};

} // namespace rs::app
