//
// CloudTextures.h - 雲が使う入力のテクスチャ(形・細部のノイズ、天気マップ、渦のノイズ、上層の雲)と、その作成
//
// ノイズの3枚と上層の雲は最初の1回だけ作り、天気マップは量・種類が前回と変わったときに作り直す。
// 中身の式は CloudNoiseMath の基準実装と同じ。品質が無効なら資源を持たない。
//
#pragma once

#include <cstdint>
#include <memory>

#include "../rhi/CommandList.h"
#include "../rhi/Device.h"
#include "../rhi/SrvHeap.h"
#include "../resource/VolumeTexture.h"
#include "CloudNoiseMath.h"
#include "CloudQuality.h"

namespace rs::render {
class CloudTextures {
public:
    static constexpr std::uint32_t kSrvCount =
        static_cast<std::uint32_t>(cloud_noise::kTextureCount) * VolumeTexture::kSrvCount;
    CloudTextures();
    ~CloudTextures();
    CloudTextures(const CloudTextures&) = delete;
    CloudTextures& operator=(const CloudTextures&) = delete;

    static bool DebugEnabled();
    bool Init(const rs::rhi::Device& device, const rs::rhi::SrvHeap& heap, std::uint32_t firstIndex,
              CloudQuality quality);
    bool Ready() const;
    void RecordWeather(const rs::rhi::CommandList& commandList, const cloud_noise::WeatherParams& params);
    // Ready() のときだけ呼ぶ。
    VolumeTexture& Texture(cloud_noise::TextureKind kind);
    const cloud_noise::WeatherParams& Params() const;
    std::uint64_t Generation() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rs::render
