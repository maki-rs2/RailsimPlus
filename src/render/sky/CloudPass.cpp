#include "CloudPass.h"

#include <array>
#include <cmath>
#include <numbers>
#include <spdlog/spdlog.h>

#include "CloudMarchShader.h"
#include "CloudTemporalShader.h"
#include "CloudTextures.h"
#include "../RenderPrecision.h"
#include "../postprocess/FullscreenPassPipelines.h"
#include "../resource/ComputePipeline.h"
#include "../resource/RenderTuning.h"
#include "../resource/VolumeTexture.h"

namespace rs::render {
namespace {
struct GpuParams {
    float camera[4], right[4], up[4], forward[4], sun[4];
    float layer[4], noise[4], profiles[2][4];
    std::uint32_t inputs[4], lighting[4], march[4];
    float aerial[4];
    std::uint32_t target[4];
};
static_assert(sizeof(GpuParams) == 56 * sizeof(std::uint32_t));

struct ResolveParams {
    float right[4], up[4], forward[4], prevRight[4], prevUp[4], prevForward[4];
    std::uint32_t textures[4], size[4];
};
static_assert(sizeof(ResolveParams) == 32 * sizeof(std::uint32_t));

void FillBasis(const CloudFrameParams& frame, float (&right)[4], float (&up)[4], float (&forward)[4]) {
    for (std::size_t i = 0; i < frame.right.size(); ++i) {
        right[i] = ToGpuFloat(frame.right[i]);
        up[i] = ToGpuFloat(frame.up[i]);
        forward[i] = ToGpuFloat(frame.forward[i]);
    }
    right[3] = ToGpuFloat(frame.tanHalfFovX);
    up[3] = ToGpuFloat(frame.tanHalfFovY);
}

std::uint32_t GroupsFor(std::uint32_t size) { return (size + kCloudTemporalGroupSize - 1) / kCloudTemporalGroupSize; }
std::uint32_t BlocksFor(std::uint32_t size) { return (size + kCloudSparseBlock - 1) / kCloudSparseBlock; }

GpuParams MakeGpuParams(const CloudFrameParams& frame, const cloud_march::Params& params, CloudTextures& textures) {
    GpuParams gpu = {};
    for (std::size_t i = 0; i < frame.cameraKm.size(); ++i) {
        gpu.camera[i] = ToGpuFloat(frame.cameraKm[i]);
        gpu.right[i] = ToGpuFloat(frame.right[i]);
        gpu.up[i] = ToGpuFloat(frame.up[i]);
        gpu.forward[i] = ToGpuFloat(frame.forward[i]);
        gpu.sun[i] = ToGpuFloat(frame.toSun[i]);
    }
    gpu.camera[3] = ToGpuFloat(params.coverage);
    gpu.right[3] = ToGpuFloat(frame.tanHalfFovX);
    gpu.up[3] = ToGpuFloat(frame.tanHalfFovY);
    gpu.forward[3] = ToGpuFloat(frame.skyRadianceScale);
    gpu.sun[3] = ToGpuFloat(frame.ambientScale);
    const std::array<double, 4> layer = {params.bottomKm, params.topKm, params.density, params.detailStrength};
    const std::array<double, 4> noise = {params.shapeScaleKm, params.detailScaleKm, params.weatherScaleKm, params.curlStrength};
    for (std::size_t i = 0; i < layer.size(); ++i) {
        gpu.layer[i] = ToGpuFloat(layer[i]);
        gpu.noise[i] = ToGpuFloat(noise[i]);
    }
    for (std::size_t i = 0; i < params.heightProfiles.size(); ++i)
        for (std::size_t j = 0; j < params.heightProfiles[i].size(); ++j)
            gpu.profiles[i][j] = ToGpuFloat(params.heightProfiles[i][j]);
    gpu.profiles[0][3] = ToGpuFloat(params.baseTopKm);
    const std::array<cloud_noise::TextureKind, 4> inputs = {cloud_noise::TextureKind::Shape,
        cloud_noise::TextureKind::Detail, cloud_noise::TextureKind::Weather, cloud_noise::TextureKind::Curl};
    for (std::size_t i = 0; i < inputs.size(); ++i) gpu.inputs[i] = textures.Texture(inputs[i]).SrvIndex();
    gpu.lighting[0] = frame.transmittanceIndex;
    gpu.lighting[1] = frame.diffuseIndex;
    gpu.lighting[2] = frame.exposureIndex;
    gpu.lighting[3] = static_cast<std::uint32_t>(frame.adaptation);
    gpu.march[0] = params.maxSteps;
    gpu.march[1] = params.sunSteps;
    gpu.march[3] = frame.aerialIndex;
    gpu.aerial[0] = ToGpuFloat(frame.aerialSlices);
    gpu.aerial[1] = ToGpuFloat(frame.aerialTile);
    gpu.aerial[2] = ToGpuFloat(frame.aerialMaxDistanceKm);
    gpu.aerial[3] = ToGpuFloat(frame.aerialEnabled);
    return gpu;
}
} // namespace

constexpr std::size_t kCompositeShader = 0;
constexpr std::size_t kEnvCloudShader = 1;

struct CloudPass::Impl {
    FullscreenPassPipelines pipelines;
    ComputePipeline probes;
    ComputePipeline marchSparse;
    ComputePipeline marchFull;
    ComputePipeline resolve;
    ComputePipeline sunTransmittance;
    ComputePipeline shadowMap;
    VolumeTexture shadow;
    CloudShadowArea shadowArea;
    std::array<double, 3> shadowKey = {};   // 中心・天気マップの版
    cloud_march::Point shadowSun = {};      // 影マップを作ったときの太陽の向き
    VolumeTexture fresh;
    VolumeTexture sun;  // カメラから太陽への雲の透過率(1×1)
    bool sunWritten = false;
    std::array<VolumeTexture, 2> history;
    std::size_t current = 0;     // 最後に書いた履歴
    bool historyValid = false;
    std::uint32_t frameIndex = 0;
    CloudFrameParams previous;
    rs::rhi::SrvHeap heap;
    CloudQuality quality = CloudQuality::None;
    CloudFrameParams frame;
    cloud_march::Params params = {};
    GpuParams gpu = {};
};
CloudPass::CloudPass() = default;
CloudPass::~CloudPass() = default;

bool CloudPass::Init(const rs::rhi::Device& device, const rs::rhi::SrvHeap& heap, CloudQuality quality,
                     std::uint32_t firstTargetSrv) {
    impl_.reset();
    if (quality == CloudQuality::None) {
        if (CloudTextures::DebugEnabled()) spdlog::info("[cloud] 描画パスの確保: enabled=false render_targets=0");
        return true;
    }
    std::unique_ptr<Impl> impl = std::make_unique<Impl>();
    impl->heap = heap;
    impl->quality = quality;
    // 雲の影マップは描画先の5枚目(SRV・UAVの順の先頭)。
    const std::uint32_t shadowSrv = firstTargetSrv + 4 * VolumeTexture::kSrvCount;
    const std::string source = BuildCloudMarchShader(cloud_march::MakeParams(RenderTuning::Embedded(), quality), shadowSrv);
    constexpr std::uint32_t kDwords = sizeof(GpuParams) / sizeof(std::uint32_t);
    if (!impl->pipelines.Init(device, heap, source, "cloud", kDwords) ||
        !impl->pipelines.AddPixelShader(L"PSComposite", HdrTargetFormat::Half16, true) ||
        !impl->pipelines.AddPixelShader(L"PSEnvCloud", HdrTargetFormat::Half16, true)) return false;
    if (!impl->marchSparse.Init(device, source, L"CSMarchSparse", kDwords, "cloud") ||
        !impl->marchFull.Init(device, source, L"CSMarchFull", kDwords, "cloud") ||
        !impl->sunTransmittance.Init(device, source, L"CSSunTransmittance", kDwords, "cloud") ||
        !impl->shadowMap.Init(device, source, L"CSShadowMap", kDwords, "cloud") ||
        !impl->resolve.Init(device, BuildCloudResolveShader(), L"CSResolve",
                            sizeof(ResolveParams) / sizeof(std::uint32_t), "cloud")) return false;
    const std::array<VolumeTexture*, 5> targets = {&impl->fresh, &impl->history[0], &impl->history[1], &impl->sun,
                                                   &impl->shadow};
    for (std::size_t i = 0; i < targets.size(); ++i)
        if (!targets[i]->Init(device, heap, firstTargetSrv + static_cast<std::uint32_t>(i) * VolumeTexture::kSrvCount))
            return false;
    if (!impl->sun.Resize(1, 1, 1, VolumeTextureFormat::Rgba16Float, VolumeTextureDimension::Texture2D) ||
        !impl->shadow.Resize(cloud_march::kShadowMapSize, cloud_march::kShadowMapSize, 1, VolumeTextureFormat::R8Unorm,
                             VolumeTextureDimension::Texture2D)) return false;
    if (CloudTextures::DebugEnabled() && !impl->probes.Init(device, source, L"CSProbe", kDwords, "cloud")) return false;
    impl_ = std::move(impl);
    if (CloudTextures::DebugEnabled()) spdlog::info("[cloud] 描画パスの確保: enabled=true render_targets={} quality={}", targets.size(), CloudQualityKey(quality));
    return true;
}
bool CloudPass::Ready() const { return impl_ != nullptr; }

void CloudPass::EnsureSize(std::uint32_t screenWidth, std::uint32_t screenHeight) {
    if (!impl_ || screenWidth == 0 || screenHeight == 0) return;
    Impl& impl = *impl_;
    const std::uint32_t divisor = CloudSpecOf(impl.quality).resolutionDivisor;
    const std::uint32_t width = (screenWidth + divisor - 1) / divisor;
    const std::uint32_t height = (screenHeight + divisor - 1) / divisor;
    if (impl.history[0].Ready() && impl.history[0].Width() == width && impl.history[0].Height() == height) return;
    for (VolumeTexture& texture : impl.history)
        texture.Resize(width, height, 1, VolumeTextureFormat::Rgba16Float, VolumeTextureDimension::Texture2D);
    impl.fresh.Resize(BlocksFor(width), BlocksFor(height), 1, VolumeTextureFormat::Rgba16Float,
                      VolumeTextureDimension::Texture2D);
    impl.historyValid = false;
}

void CloudPass::DiscardHistory() {
    if (impl_) impl_->historyValid = false;
}

void CloudPass::Record(const rs::rhi::CommandList& commandList, CloudTextures& textures, const CloudFrameParams& frame) {
    if (!Ready() || !textures.Ready() || !commandList.Valid()) return;
    Impl& impl = *impl_;
    impl.frame = frame;
    impl.params = cloud_march::MakeParams(RenderTuning::Embedded(), impl.quality);
    impl.params.cameraKm = frame.cameraKm;
    impl.gpu = MakeGpuParams(frame, impl.params, textures);
    impl.gpu.profiles[1][3] = impl.shadowArea.valid ? 1.0f : 0.0f;
    if (!impl.fresh.Ready() || !impl.history[0].Ready() || !impl.history[1].Ready()) return;
    VolumeTexture& previous = impl.history[impl.current];
    VolumeTexture& output = impl.history[impl.current ^ 1];
    const std::uint32_t width = output.Width();
    const std::uint32_t height = output.Height();
    impl.gpu.target[0] = width;
    impl.gpu.target[1] = height;
    impl.gpu.target[2] = impl.frameIndex;
    GpuParams march = impl.gpu;
    if (impl.historyValid) {
        march.march[2] = impl.fresh.UavIndex();
        impl.fresh.Transition(commandList, VolumeTextureState::UnorderedAccess);
        impl.marchSparse.Bind(commandList, impl.heap);
        impl.marchSparse.SetConstants(commandList, &march);
        impl.marchSparse.Dispatch(commandList, GroupsFor(impl.fresh.Width()), GroupsFor(impl.fresh.Height()), 1);
        impl.fresh.Transition(commandList, VolumeTextureState::ShaderResource);
        ResolveParams resolve = {};
        FillBasis(frame, resolve.right, resolve.up, resolve.forward);
        FillBasis(impl.previous, resolve.prevRight, resolve.prevUp, resolve.prevForward);
        resolve.prevForward[3] = 1.0f;
        resolve.textures[0] = impl.fresh.SrvIndex();
        resolve.textures[1] = previous.SrvIndex();
        resolve.textures[2] = output.UavIndex();
        resolve.textures[3] = impl.frameIndex;
        resolve.size[0] = width;
        resolve.size[1] = height;
        output.Transition(commandList, VolumeTextureState::UnorderedAccess);
        impl.resolve.Bind(commandList, impl.heap);
        impl.resolve.SetConstants(commandList, &resolve);
        impl.resolve.Dispatch(commandList, GroupsFor(width), GroupsFor(height), 1);
    } else {
        march.march[2] = output.UavIndex();
        output.Transition(commandList, VolumeTextureState::UnorderedAccess);
        impl.marchFull.Bind(commandList, impl.heap);
        impl.marchFull.SetConstants(commandList, &march);
        impl.marchFull.Dispatch(commandList, GroupsFor(width), GroupsFor(height), 1);
    }
    output.Transition(commandList, VolumeTextureState::ShaderResource);
    impl.gpu.target[3] = output.SrvIndex();
    impl.pipelines.Bind(commandList, &impl.gpu);
    impl.pipelines.DrawBound(commandList, kCompositeShader);
    GpuParams sunParams = impl.gpu;
    sunParams.march[2] = impl.sun.UavIndex();
    impl.sun.Transition(commandList, VolumeTextureState::UnorderedAccess);
    impl.sunTransmittance.Bind(commandList, impl.heap);
    impl.sunTransmittance.SetConstants(commandList, &sunParams);
    impl.sunTransmittance.Dispatch(commandList, 1, 1, 1);
    impl.sun.Transition(commandList, VolumeTextureState::ShaderResource);
    impl.sunWritten = true;
    impl.current ^= 1;
    impl.historyValid = true;
    impl.previous = frame;
    ++impl.frameIndex;
}

CloudQuality CloudPass::Quality() const { return impl_ ? impl_->quality : CloudQuality::None; }
std::uint32_t CloudPass::SunTransmittanceSrvIndex() const {
    return impl_ && impl_->sunWritten ? impl_->sun.SrvIndex() : 0;
}
bool CloudPass::EnvCloudsEnabled() const { return Ready() && CloudSpecOf(impl_->quality).iblMaxSteps > 0; }

bool CloudPass::RecordEnvFace(const rs::rhi::CommandList& commandList, CloudTextures& textures,
                              const CloudFrameParams& frame) {
    if (!EnvCloudsEnabled() || !textures.Ready() || !commandList.Valid()) return false;
    const CloudQualitySpec& spec = CloudSpecOf(impl_->quality);
    cloud_march::Params params = cloud_march::MakeParams(RenderTuning::Embedded(), impl_->quality);
    params.cameraKm = frame.cameraKm;
    params.maxSteps = spec.iblMaxSteps;
    params.sunSteps = spec.iblSunSteps;
    CloudFrameParams face = frame;
    face.aerialEnabled = false;
    GpuParams gpu = MakeGpuParams(face, params, textures);
    impl_->pipelines.Bind(commandList, &gpu);
    impl_->pipelines.DrawBound(commandList, kEnvCloudShader);
    return true;
}

void CloudPass::RecordShadow(const rs::rhi::CommandList& commandList, CloudTextures& textures,
                             const CloudFrameParams& frame) {
    if (!Ready() || !textures.Ready() || textures.Generation() == 0 || !commandList.Valid()) return;
    Impl& impl = *impl_;
    const cloud_march::Params params = [&] {
        cloud_march::Params p = cloud_march::MakeParams(RenderTuning::Embedded(), impl.quality);
        p.cameraKm = frame.cameraKm;
        return p;
    }();
    const double halfKm = params.shadowExtentKm;
    const double cellKm = halfKm * 0.5;
    const double centerXKm = std::round(frame.cameraKm[0] / cellKm) * cellKm;
    const double centerZKm = std::round(frame.cameraKm[2] / cellKm) * cellKm;
    const std::array<double, 3> key = {centerXKm, centerZKm, static_cast<double>(textures.Generation())};
    // 時刻が進むと太陽は毎フレームわずかに動くので、kShadowRegenerateDeg 以上動いたときだけ作り直す。
    constexpr double kShadowRegenerateDeg = 0.1;
    const double sunCos = frame.toSun[0] * impl.shadowSun[0] + frame.toSun[1] * impl.shadowSun[1] +
                          frame.toSun[2] * impl.shadowSun[2];
    const bool sunMoved = sunCos < std::cos(kShadowRegenerateDeg * std::numbers::pi / 180.0);
    if (impl.shadowArea.valid && key == impl.shadowKey && !sunMoved) return;
    CloudFrameParams shadowFrame = frame;
    shadowFrame.aerialEnabled = false;
    GpuParams gpu = MakeGpuParams(shadowFrame, params, textures);
    gpu.march[2] = impl.shadow.UavIndex();
    gpu.target[0] = cloud_march::kShadowMapSize;
    gpu.target[1] = cloud_march::kShadowMapSize;
    gpu.aerial[0] = ToGpuFloat(centerXKm);
    gpu.aerial[1] = ToGpuFloat(centerZKm);
    gpu.aerial[2] = ToGpuFloat(halfKm);
    impl.shadow.Transition(commandList, VolumeTextureState::UnorderedAccess);
    impl.shadowMap.Bind(commandList, impl.heap);
    impl.shadowMap.SetConstants(commandList, &gpu);
    impl.shadowMap.Dispatch(commandList, GroupsFor(cloud_march::kShadowMapSize), GroupsFor(cloud_march::kShadowMapSize), 1);
    impl.shadow.Transition(commandList, VolumeTextureState::ShaderResource);
    impl.shadowKey = key;
    impl.shadowSun = frame.toSun;
    impl.shadowArea = {centerXKm * 1000.0, centerZKm * 1000.0, halfKm * 1000.0, impl.shadow.SrvIndex(), true};
}

const CloudShadowArea& CloudPass::ShadowArea() const {
    static const CloudShadowArea kNone;
    return impl_ ? impl_->shadowArea : kNone;
}

void CloudPass::RecordProbes(const rs::rhi::CommandList& commandList, VolumeTexture& output) {
    if (!Ready() || !impl_->probes.Ready()) return;
    GpuParams params = impl_->gpu;
    params.march[2] = output.UavIndex();
    output.Transition(commandList, VolumeTextureState::UnorderedAccess);
    impl_->probes.Bind(commandList, impl_->heap);
    impl_->probes.SetConstants(commandList, &params);
    impl_->probes.Dispatch(commandList, (output.Width() + kCloudProbeGroupSize - 1) / kCloudProbeGroupSize,
                           (output.Height() + kCloudProbeGroupSize - 1) / kCloudProbeGroupSize, 1);
    output.Transition(commandList, VolumeTextureState::ShaderResource);
}
const CloudFrameParams& CloudPass::Frame() const { return impl_->frame; }
const cloud_march::Params& CloudPass::MarchParams() const { return impl_->params; }
} // namespace rs::render
