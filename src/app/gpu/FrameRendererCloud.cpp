#include "FrameRenderer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <spdlog/spdlog.h>

#include "../../render/RenderPrecision.h"
#include "../../render/resource/RenderTuning.h"
#include "../../render/shadow/ShadowConstants.h"
#include "CameraMath.h"
#include "GpuFrameTimer.h"
#include "SrvLayout.h"

namespace rs::app {
bool FrameRenderer::RebuildCloudResources(const rs::rhi::Device& device, const rs::rhi::SrvHeap& heap) {
    cloudNoiseDebug_.Reset();
    const bool inputs = cloudTextures_.Init(device, heap, kSrvLayout.cloudInputs, cloudQuality_);
    const bool pass = cloudPass_.Init(device, heap, cloudQuality_, kSrvLayout.cloudTargets);
    cloudPass_.EnsureSize(targetWidth_, targetHeight_);
    if (!inputs || !pass) {
        spdlog::error("[cloud] 雲の資源の作成に失敗しました");
        return false;
    }
    return true;
}

rs::render::CloudFrameParams FrameRenderer::MakeCloudFrameParams() const {
    rs::render::CloudFrameParams params;
    const CameraView& cam = frame_.cam;
    for (std::size_t i = 0; i < params.cameraKm.size(); ++i) {
        params.cameraKm[i] = static_cast<double>(cam.eye[i]) * 0.001;
        params.right[i] = frame_.viewProj.view.m[i * 4];
        params.up[i] = frame_.viewProj.view.m[i * 4 + 1];
        params.forward[i] = frame_.viewProj.view.m[i * 4 + 2];
    }
    const rs::core::Vec3 toSun = SunDirectionToSun();
    params.toSun = {toSun.x, toSun.y, toSun.z};
    params.tanHalfFovY = std::tan(static_cast<double>(cam.fovYRadians) * 0.5);
    params.tanHalfFovX = params.tanHalfFovY * EffectiveAspect(cam, frame_.width, frame_.height);
    params.skyRadianceScale = environmentState_.skyRadianceScale;
    params.ambientScale = environmentState_.iblDiffuseIntensity;
    params.transmittanceIndex = atmosphere_.TransmittanceSrvIndex();
    params.diffuseIndex = ibl_.DiffuseSrvIndex();
    params.exposureIndex = kSrvLayout.exposure;
    params.adaptation = environmentState_.adaptation;
    params.aerialIndex = aerialPerspective_.SrvIndex();
    params.aerialSlices = static_cast<std::uint32_t>(aerialPerspective_.SliceCount());
    params.aerialTile = static_cast<std::uint32_t>(aerialPerspective_.TileSize());
    params.aerialMaxDistanceKm = aerialPerspective_.MaxDistanceKm();
    params.aerialEnabled = aerialPerspective_.Ready() && aerialCameraValid_;
    return params;
}

void FrameRenderer::FillCloudShadowConstants(rs::render::ShadowConstants& constants) const {
    const rs::render::CloudShadowArea& area = cloudPass_.ShadowArea();
    if (!CloudsActive() || !area.valid) return;
    // 太陽が地平線へ近づくと、影が極端に長く伸びるので弱める(高度 kShadowFadeDeg で強さ1)。
    const double fade = std::clamp(static_cast<double>(SunDirectionToSun().y) /
                                   std::sin(rs::render::cloud_march::kShadowFadeDeg * std::numbers::pi / 180.0), 0.0, 1.0);
    const double strength = rs::render::RenderTuning::Embedded().cloudShadowStrength * fade;
    if (strength <= 0.0) return;
    constants.cloudArea[0] = rs::render::ToGpuFloat(area.centerXM);
    constants.cloudArea[1] = rs::render::ToGpuFloat(area.centerZM);
    constants.cloudArea[2] = rs::render::ToGpuFloat(area.halfExtentM);
    constants.cloudArea[3] = rs::render::ToGpuFloat(strength);
    constants.cloudIndex[0] = area.srvIndex;
    constants.cloudIndex[1] = 1;
}

void FrameRenderer::WriteCloudOnlyShadowConstants(rs::render::MeshConstants& constants, UINT frameIndex) {
    rs::render::ShadowConstants shadowConstants = {};
    FillCloudShadowConstants(shadowConstants);
    // 雲が無いときも書く(中身がゼロなら影なし)。影のパスが走らない夜も、体積フォグの注入が影の定数を引くため。
    if (!shadowPass_.Ready()) return;
    constants.shadowConstantsAddress = shadowPass_.WriteConstants(frameIndex, shadowConstants);
}

rs::render::IblEnvOverlay* FrameRenderer::PrepareCloudEnvOverlay() {
    if (!CloudsActive()) return nullptr;
    cloudEnvOverlay_.Prepare(cloudPass_, cloudTextures_, MakeCloudFrameParams());
    return cloudEnvOverlay_.Active() ? &cloudEnvOverlay_ : nullptr;
}

void FrameRenderer::RecordCloud(const rs::rhi::CommandList& commandList, GpuFrameTimer* timer) {
    const rs::render::CloudFrameParams params = MakeCloudFrameParams();
    if (viewJumped_) cloudPass_.DiscardHistory();
    if (timer) timer->Begin(commandList.Native(), kGpuRegionCloud);
    cloudPass_.Record(commandList, cloudTextures_, params);
    if (timer) timer->End(commandList.Native(), kGpuRegionCloud);
    cloudNoiseDebug_.Step(commandList, cloudTextures_, cloudPass_, mainSrvHeap_, kSrvLayout.cloudDebug);
}
} // namespace rs::app
