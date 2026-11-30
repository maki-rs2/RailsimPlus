#include "CloudNoiseDebug.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <spdlog/spdlog.h>

#include "../resource/VolumeTexture.h"
#include "CloudTextures.h"
#include "CloudPass.h"
#include "AtmosphereMath.h"
#include "AtmosphereParams.h"
#include "../resource/RenderTuning.h"

using Microsoft::WRL::ComPtr;

namespace rs::render {
namespace {

constexpr int kRecordFrame = 6;
constexpr int kReadbackDelayPolls = 4;
constexpr double kUnormScale = 255.0;

ComPtr<ID3D12Resource> CreateReadback(ID3D12Device* device, std::uint64_t bytes) {
    D3D12_HEAP_PROPERTIES heap = {};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc = {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buffer;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(&buffer)))) {
        spdlog::error("[cloud] 読み戻しバッファの作成に失敗しました");
        return nullptr;
    }
    return buffer;
}

struct Readback {
    ComPtr<ID3D12Resource> buffer;
    std::uint32_t rowPitch = 0;

    cloud_march::TextureData Load(std::uint32_t width, std::uint32_t height, std::uint32_t depth,
                                  std::uint32_t channels, bool floating = false) const {
        cloud_march::TextureData data = {width, height, depth, {}};
        std::uint8_t* mapped = nullptr;
        const D3D12_RANGE range = {0, static_cast<SIZE_T>(rowPitch) * height * depth};
        if (FAILED(buffer->Map(0, &range, reinterpret_cast<void**>(&mapped)))) return data;
        data.texels.resize(static_cast<std::size_t>(width) * height * depth);
        for (std::uint32_t z = 0; z < depth; ++z) {
            for (std::uint32_t y = 0; y < height; ++y) {
                for (std::uint32_t x = 0; x < width; ++x) {
                    cloud_noise::Texel& texel = data.texels[(static_cast<std::size_t>(z) * height + y) * width + x];
                    for (std::uint32_t c = 0; c < channels; ++c) {
                        const std::size_t index = (static_cast<std::size_t>(z) * height + y) * rowPitch;
                        const std::size_t component = static_cast<std::size_t>(x) * channels + c;
                        double value = mapped[index + component] / kUnormScale;
                        if (floating) {
                            float pixel = 0.0f;
                            std::memcpy(&pixel, mapped + index + component * sizeof(float), sizeof(pixel));
                            value = pixel;
                        }
                        texel[c] = value;
                    }
                }
            }
        }
        const D3D12_RANGE written = {0, 0};
        buffer->Unmap(0, &written);
        return data;
    }

    double Read(const std::uint8_t* mapped, const cloud_noise::TextureSpec& spec,
                std::uint32_t x, std::uint32_t y, std::uint32_t z, std::uint32_t channel) const {
        const std::size_t offset = (static_cast<std::size_t>(z) * spec.height + y) * rowPitch +
                                   static_cast<std::size_t>(x) * spec.channels + channel;
        return mapped[offset] / kUnormScale;
    }

    void Log(const cloud_noise::TextureSpec& spec, const cloud_noise::WeatherParams& params) const {
        std::uint8_t* mapped = nullptr;
        const D3D12_RANGE range = {0, static_cast<SIZE_T>(rowPitch) * spec.height * spec.depth};
        if (FAILED(buffer->Map(0, &range, reinterpret_cast<void**>(&mapped)))) {
            spdlog::error("[cloud] 読み戻しバッファのMapに失敗しました: texture={}", spec.name);
            return;
        }
        for (std::uint32_t channel = 0; channel < spec.channels; ++channel) {
            double sum = 0.0, minimum = 1.0, maximum = 0.0;
            for (std::uint32_t z = 0; z < spec.depth; ++z) {
                for (std::uint32_t y = 0; y < spec.height; ++y) {
                    for (std::uint32_t x = 0; x < spec.width; ++x) {
                        const double value = Read(mapped, spec, x, y, z, channel);
                        sum += value;
                        minimum = std::min(minimum, value);
                        maximum = std::max(maximum, value);
                    }
                }
            }
            const double count = static_cast<double>(spec.width) * spec.height * spec.depth;
            spdlog::info("[cloud] チャネル統計: texture={} channel={} mean={:.6f} min={:.6f} max={:.6f}",
                         spec.name, channel, sum / count, minimum, maximum);
        }
        const int w = static_cast<int>(spec.width), h = static_cast<int>(spec.height), d = static_cast<int>(spec.depth);
        const std::array<std::array<int, 3>, 10> samples = {{
            {0, 0, 0}, {w - 1, h - 1, d - 1}, {w / 2, h / 2, d / 2}, {w / 3, h / 5, d / 7},
            {-1, 0, 0}, {w, 0, 0}, {0, -1, 0}, {0, h, 0}, {0, 0, -1}, {0, 0, d},
        }};
        double maxError = 0.0;
        for (const std::array<int, 3>& sample : samples) {
            const std::uint32_t x = static_cast<std::uint32_t>((sample[0] % w + w) % w);
            const std::uint32_t y = static_cast<std::uint32_t>((sample[1] % h + h) % h);
            const std::uint32_t z = static_cast<std::uint32_t>((sample[2] % d + d) % d);
            const cloud_noise::Point point = cloud_noise::TexelPoint(spec, sample[0], sample[1], sample[2]);
            const cloud_noise::Texel expected = cloud_noise::Sample(spec.kind, point, params);
            for (std::uint32_t channel = 0; channel < spec.channels; ++channel)
                maxError = std::max(maxError, std::abs(Read(mapped, spec, x, y, z, channel) - expected[channel]));
        }
        spdlog::info("[cloud] CPUとの比較: texture={} samples={} max_error={:.8f} limit={:.8f}",
                     spec.name, samples.size(), maxError, cloud_noise::kComparisonTolerance);
        if (maxError > cloud_noise::kComparisonTolerance)
            spdlog::warn("[cloud] CPUとの誤差が許容値を超えました: texture={} max_error={:.8f}", spec.name, maxError);
        const D3D12_RANGE written = {0, 0};
        buffer->Unmap(0, &written);
    }
};

double Dot(cloud_march::Point a, cloud_march::Point b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

cloud_noise::Texel AerialSample(const cloud_march::TextureData& snapshot, const CloudFrameParams& frame,
                               cloud_march::Point direction, double distanceKm) {
    double x = 0.5, y = 0.5;
    const double forward = Dot(direction, frame.forward);
    if (forward > 1e-3) {
        x = std::clamp(Dot(direction, frame.right) / (forward * frame.tanHalfFovX) * 0.5 + 0.5, 0.0, 1.0);
        y = std::clamp(-Dot(direction, frame.up) / (forward * frame.tanHalfFovY) * 0.5 + 0.5, 0.0, 1.0);
    }
    const double slice = atmosphere::AerialUnitFromDistanceKm(distanceKm, frame.aerialMaxDistanceKm) *
                         (frame.aerialSlices - 1);
    const int first = static_cast<int>(std::floor(slice));
    std::array<cloud_noise::Texel, 2> values;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const int index = std::min(first + static_cast<int>(i), static_cast<int>(frame.aerialSlices) - 1);
        const double u = atmosphere::AerialAtlasU(x, index, static_cast<int>(frame.aerialTile),
                                                 static_cast<int>(frame.aerialSlices));
        const double pixelX = u * frame.aerialSlices * frame.aerialTile;
        const double pixelY = atmosphere::kTransmittanceLutHeight + y * (frame.aerialTile - 1) + 0.5;
        values[i] = snapshot.Sample({pixelX / snapshot.width, pixelY / snapshot.height, 0.0}, false);
    }
    cloud_noise::Texel result = {};
    for (std::size_t c = 0; c < result.size(); ++c) result[c] = std::lerp(values[0][c], values[1][c], slice - first);
    return result;
}

} // namespace

struct CloudNoiseDebug::Impl {
    std::array<Readback, cloud_noise::kTextureCount> readbacks;
    cloud_noise::WeatherParams params;
    std::uint64_t recordedGeneration = 0;
    int framesSeen = 0;
    int pollsLeft = 0;
    VolumeTexture probes;
    Readback probeReadback;
    CloudFrameParams frame;
    cloud_march::Params march = {};
    RenderTuning tuning;
    void LogMarch() const;
};

void CloudNoiseDebug::Impl::LogMarch() const {
    std::array<cloud_march::TextureData, cloud_noise::kTextureCount> data;
    for (std::size_t i = 0; i < data.size(); ++i) {
        const cloud_noise::TextureSpec& spec = cloud_noise::kTextures[i];
        if (readbacks[i].buffer) {
            data[i] = readbacks[i].Load(spec.width, spec.height, spec.depth, spec.channels);
            if (data[i].texels.empty()) return;
        }
    }
    const cloud_march::TextureData snapshot = probeReadback.Load(probes.Width(), probes.Height(), 1, 4, true);
    if (snapshot.texels.empty()) return;
    cloud_march::TextureData sunLut = {atmosphere::kTransmittanceLutWidth, atmosphere::kTransmittanceLutHeight, 1, {}};
    for (std::uint32_t y = 0; y < sunLut.height; ++y)
        for (std::uint32_t x = 0; x < sunLut.width; ++x) sunLut.texels.push_back(snapshot.At(x, y));
    const std::uint32_t row = atmosphere::kTransmittanceLutHeight + frame.aerialTile;
    const cloud_noise::Texel light = snapshot.At(0, row + 1);
    const cloud_noise::Texel lightBelow = snapshot.At(1, row + 1);
    const cloud_march::Ambient ambient = {{light[0], light[1], light[2]}, {lightBelow[0], lightBelow[1], lightBelow[2]}};
    const auto sample = [&data](cloud_noise::TextureKind kind, cloud_march::Point point) {
        return data[static_cast<std::size_t>(kind)].Sample(point);
    };
    const auto sun = [&](cloud_march::Point point) {
        return cloud_march::SunLightFromLut(point, frame.toSun, sunLut, tuning.SunAngularRadiusRad(),
                                           tuning.SunLightRadianceScale() * light[3]);
    };
    // サンプラの補間の丸めと、球殻・指数関数のfloat演算の差を許す。
    constexpr double kTransmissionLimit = 0.02;
    constexpr double kScatterAbsoluteLimit = 0.005;
    constexpr double kScatterRelativeLimit = 0.03;
    std::size_t hits = 0, failures = 0;
    for (std::size_t i = 0; i < cloud_march::kProbeCount; ++i) {
        const cloud_march::Point direction = cloud_march::ProbeDirection(i, frame.toSun);
        cloud_march::Result expected = cloud_march::March(frame.cameraKm, direction, frame.toSun, ambient, march, sample, sun);
        if (frame.aerialEnabled && expected.meanDistanceKm > 0.0) {
            const cloud_noise::Texel fog = cloud_march::ExtendAerial(
                AerialSample(snapshot, frame, direction, std::min(expected.meanDistanceKm, frame.aerialMaxDistanceKm)),
                expected.meanDistanceKm, frame.aerialMaxDistanceKm);
            for (std::size_t c = 0; c < expected.scatter.size(); ++c)
                expected.scatter[c] = expected.scatter[c] * fog[3] + fog[c] * (1.0 - expected.transmittance) *
                                      frame.skyRadianceScale * light[3];
        }
        const cloud_noise::Texel gpu = snapshot.At(static_cast<std::uint32_t>(i), row);
        double scatterError = 0.0, scatterMagnitude = 0.0;
        bool finite = true;
        for (std::size_t c = 0; c < expected.scatter.size(); ++c) {
            finite = finite && std::isfinite(gpu[c]) && std::isfinite(expected.scatter[c]);
            scatterError = std::max(scatterError, std::abs(gpu[c] - expected.scatter[c]));
            scatterMagnitude = std::max({scatterMagnitude, std::abs(gpu[c]), std::abs(expected.scatter[c])});
        }
        const double tError = std::abs(gpu[3] - expected.transmittance);
        const double sLimit = kScatterAbsoluteLimit + kScatterRelativeLimit * scatterMagnitude;
        const bool valid = finite && std::isfinite(tError) && std::isfinite(scatterError) && tError <= kTransmissionLimit && scatterError <= sLimit;
        spdlog::info("[cloud] レイマーチのCPU比較: probe={} gpu_t={:.8f} cpu_t={:.8f} gpu_s=({:.8f},{:.8f},{:.8f}) cpu_s=({:.8f},{:.8f},{:.8f}) t_error={:.8f} s_error={:.8f} t_limit={} s_limit={:.8f} passed={}",
            i, gpu[3], expected.transmittance, gpu[0], gpu[1], gpu[2], expected.scatter[0], expected.scatter[1], expected.scatter[2],
            tError, scatterError, kTransmissionLimit, sLimit, valid);
        if (!valid) spdlog::warn("[cloud] レイマーチのCPU比較が許容値を超えました: probe={}", i);
        hits += expected.transmittance < 1.0 ? 1 : 0;
        failures += valid ? 0 : 1;
    }
    constexpr double kShadowLimit = 0.02;
    for (std::size_t i = 0; i < cloud_march::kShadowProbeOffsetsKm.size(); ++i) {
        const std::array<double, 2>& offset = cloud_march::kShadowProbeOffsetsKm[i];
        const double expected = cloud_march::ShadowTransmittance(frame.cameraKm[0] + offset[0], frame.cameraKm[2] + offset[1],
                                                                 frame.toSun, march, sample);
        const double gpu = snapshot.At(static_cast<std::uint32_t>(i), row + 2)[0];
        const bool valid = std::isfinite(gpu) && std::abs(gpu - expected) <= kShadowLimit;
        spdlog::info("[cloud] 雲の影のCPU比較: point={} gpu={:.6f} cpu={:.6f} passed={}", i, gpu, expected, valid);
        failures += valid ? 0 : 1;
    }
    spdlog::info("[cloud] レイマーチのCPU比較のまとめ: probes={} hits={} failures={}", cloud_march::kProbeCount, hits, failures);
}

CloudNoiseDebug::CloudNoiseDebug() = default;
CloudNoiseDebug::~CloudNoiseDebug() = default;

void CloudNoiseDebug::Reset() { impl_.reset(); }

void CloudNoiseDebug::Step(const rs::rhi::CommandList& commandList, CloudTextures& textures, CloudPass& pass,
                           const rs::rhi::SrvHeap& heap, std::uint32_t debugIndex) {
    if (!CloudTextures::DebugEnabled() || !textures.Ready() || textures.Generation() == 0 || !commandList.Valid()) return;
    if (!impl_) impl_ = std::make_unique<Impl>();
    Impl& impl = *impl_;
    ++impl.framesSeen;
    if (impl.pollsLeft > 0 && --impl.pollsLeft == 0) {
        for (std::size_t i = 0; i < cloud_noise::kTextures.size(); ++i)
            if (impl.readbacks[i].buffer) impl.readbacks[i].Log(cloud_noise::kTextures[i], impl.params);
        impl.LogMarch();
    }
    if (impl.pollsLeft > 0 || impl.framesSeen < kRecordFrame ||
        impl.recordedGeneration == textures.Generation()) return;
    ComPtr<ID3D12Device> device;
    if (FAILED(commandList.Native()->GetDevice(IID_PPV_ARGS(&device)))) return;
    for (std::size_t i = 0; i < cloud_noise::kTextures.size(); ++i) {
        VolumeTexture& texture = textures.Texture(cloud_noise::kTextures[i].kind);
        if (!texture.Ready()) continue;
        Readback& readback = impl.readbacks[i];
        readback.buffer = CreateReadback(device.Get(), texture.ReadbackByteSize());
        if (!readback.buffer) return;
        readback.rowPitch = texture.ReadbackRowPitch();
    }
    for (std::size_t i = 0; i < cloud_noise::kTextures.size(); ++i)
        if (impl.readbacks[i].buffer &&
            !textures.Texture(cloud_noise::kTextures[i].kind).RecordCopyToBuffer(commandList, impl.readbacks[i].buffer.Get()))
            return;
    impl.frame = pass.Frame();
    impl.march = pass.MarchParams();
    impl.tuning = RenderTuning::Embedded();
    const std::uint32_t width = std::max(atmosphere::kTransmittanceLutWidth, impl.frame.aerialSlices * impl.frame.aerialTile);
    // LUT の下に、方向ごとの結果・環境光・雲の影の3行を並べる。
    const std::uint32_t height = atmosphere::kTransmittanceLutHeight + impl.frame.aerialTile + 3;
    if (!impl.probes.Ready()) {
        if (!impl.probes.Init(rs::rhi::Device(device.Get()), heap, debugIndex) ||
            !impl.probes.Resize(width, height, 1, VolumeTextureFormat::Rgba32Float, VolumeTextureDimension::Texture2D)) return;
    }
    pass.RecordProbes(commandList, impl.probes);
    impl.probeReadback.buffer = CreateReadback(device.Get(), impl.probes.ReadbackByteSize());
    if (!impl.probeReadback.buffer) return;
    impl.probeReadback.rowPitch = impl.probes.ReadbackRowPitch();
    if (!impl.probes.RecordCopyToBuffer(commandList, impl.probeReadback.buffer.Get())) return;
    impl.params = textures.Params();
    impl.recordedGeneration = textures.Generation();
    impl.pollsLeft = kReadbackDelayPolls;
}

} // namespace rs::render
