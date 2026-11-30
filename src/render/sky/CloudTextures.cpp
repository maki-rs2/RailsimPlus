#include "CloudTextures.h"

#include <array>
#include <cassert>
#include <format>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

#include "../../platform/EnvironmentVariable.h"
#include "../RenderPrecision.h"
#include "../resource/ComputePipeline.h"
#include "../resource/VolumeTexture.h"
#include "CloudNoiseShader.h"

namespace rs::render {
namespace {

// スレッドの組の大きさ。添字は次元数-2(2D・3D)。2Dは奥行き1なので、奥行き方向に組を作らない。
struct GroupSize { std::uint32_t xy; std::uint32_t z; };
constexpr std::array<GroupSize, 2> kGroupSizes = {{{8, 1}, {4, 4}}};
struct Constants {
    std::uint32_t outputIndex, width, height, depth;
    float coverage, type, typeVariation, precipitation, coverageFloor, coverageContrast;
};
static_assert(sizeof(Constants) == 10 * sizeof(std::uint32_t));

std::string ShaderSource() {
    using namespace cloud_noise;
    std::string source;
    const auto define = [&source](const char* name, double value) {
        source += std::format("#define {} {}\n", name, value);
    };
    const auto integer = [&source](const char* name, int value) {
        source += std::format("#define {} {}\n", name, value);
    };
    integer("PERLIN_OCTAVES", kPerlinOctaves);
    integer("CLOUD_GROUP_2D", static_cast<int>(kGroupSizes[0].xy));
    integer("CLOUD_GROUP_3D", static_cast<int>(kGroupSizes[1].xy));
    integer("WORLEY_OCTAVES", static_cast<int>(kWorleyWeights.size()));
    integer("PERLIN_CELLS", kPerlinCells);
    integer("WEATHER_CELLS", kWeatherCells);
    integer("CURL_CELLS", kCurlCells);
    integer("HIGH_CELLS_X", kHighCellsX);
    integer("HIGH_CELLS_Y", kHighCellsY);
    define("CURL_STEP", kCurlStep);
    define("CURL_STRENGTH", kCurlStrength);
    define("PRECIPITATION_CONTRAST", kPrecipitationContrast);
    define("PERLIN_FBM_LOW", kPerlinFbmRange.low);
    define("PERLIN_FBM_HIGH", kPerlinFbmRange.high);
    define("WORLEY_FBM_LOW", kWorleyFbmRange.low);
    define("WORLEY_FBM_HIGH", kWorleyFbmRange.high);
    define("PERLIN_WORLEY_LOW", kPerlinWorleyRange.low);
    define("PERLIN_WORLEY_HIGH", kPerlinWorleyRange.high);
    for (std::size_t i = 0; i < kWorleyWeights.size(); ++i) {
        define(std::format("WORLEY_WEIGHT{}", i).c_str(), kWorleyWeights[i]);
        integer(std::format("SHAPE_CELLS{}", i).c_str(), kShapeCells[i]);
        integer(std::format("DETAIL_CELLS{}", i).c_str(), kDetailCells[i]);
    }
    return source + kCloudNoiseShader;
}

// チャネル数を添字にし、使わない要素は既定の形式にしておく。
constexpr std::array<VolumeTextureFormat, 5> kFormats = {
    VolumeTextureFormat::Rgba8Unorm, VolumeTextureFormat::R8Unorm, VolumeTextureFormat::Rg8Unorm,
    VolumeTextureFormat::Rgba8Unorm, VolumeTextureFormat::Rgba8Unorm};
constexpr std::array<VolumeTextureDimension, 2> kDimensions = {
    VolumeTextureDimension::Texture2D, VolumeTextureDimension::Texture3D};

} // namespace

struct CloudTextures::Impl {
    rs::rhi::SrvHeap heap;
    std::array<VolumeTexture, cloud_noise::kTextureCount> textures;
    std::array<ComputePipeline, cloud_noise::kTextureCount> pipelines;
    cloud_noise::WeatherParams params;
    std::uint64_t generation = 0;
};

CloudTextures::CloudTextures() = default;
CloudTextures::~CloudTextures() = default;

bool CloudTextures::DebugEnabled() {
    static const bool kEnabled = [] {
        const char* value = rs::platform::ReadEnvironmentVariable("RS_DEBUG_CLOUD");
        return value && std::string_view(value) == "1";
    }();
    return kEnabled;
}

bool CloudTextures::Init(const rs::rhi::Device& device, const rs::rhi::SrvHeap& heap, std::uint32_t firstIndex,
                          CloudQuality quality) {
    impl_.reset();
    if (quality == CloudQuality::None) {
        if (DebugEnabled()) spdlog::info("[cloud] 入力テクスチャの確保: enabled=false textures=0");
        return true;
    }
    std::unique_ptr<Impl> impl = std::make_unique<Impl>();
    impl->heap = heap;
    const std::string source = ShaderSource();
    std::size_t count = 0;
    for (std::size_t i = 0; i < cloud_noise::kTextures.size(); ++i) {
        const cloud_noise::TextureSpec& spec = cloud_noise::kTextures[i];
        if (!spec.needsLowerLayer) continue;
        if (!impl->textures[i].Init(device, heap, firstIndex + static_cast<std::uint32_t>(i) * VolumeTexture::kSrvCount) ||
            !impl->textures[i].Resize(spec.width, spec.height, spec.depth, kFormats[spec.channels],
                                      kDimensions[static_cast<std::size_t>(spec.dimensions - 2)]) ||
            !impl->pipelines[i].Init(device, source, spec.entry, sizeof(Constants) / sizeof(std::uint32_t), "cloud"))
            return false;
        ++count;
    }
    impl_ = std::move(impl);
    if (DebugEnabled()) spdlog::info("[cloud] 入力テクスチャの確保: enabled=true textures={}", count);
    return true;
}

bool CloudTextures::Ready() const { return impl_ != nullptr; }

void CloudTextures::RecordWeather(const rs::rhi::CommandList& commandList, const cloud_noise::WeatherParams& params) {
    if (!Ready() || !commandList.Valid()) return;
    Impl& impl = *impl_;
    const bool first = impl.generation == 0;
    if (!first && params == impl.params) return;
    for (std::size_t i = 0; i < cloud_noise::kTextures.size(); ++i) {
        const cloud_noise::TextureSpec& spec = cloud_noise::kTextures[i];
        if (!first && !spec.weather) continue;
        VolumeTexture& texture = impl.textures[i];
        if (!texture.Ready()) continue;
        ComputePipeline& pipeline = impl.pipelines[i];
        const Constants constants = {texture.UavIndex(), spec.width, spec.height, spec.depth,
                                     ToGpuFloat(params.coverage), ToGpuFloat(params.type), ToGpuFloat(params.typeVariation),
                                     ToGpuFloat(params.precipitation), ToGpuFloat(params.coverageFloor),
                                     ToGpuFloat(params.coverageContrast)};
        texture.Transition(commandList, VolumeTextureState::UnorderedAccess);
        pipeline.Bind(commandList, impl.heap);
        pipeline.SetConstants(commandList, &constants);
        const GroupSize group = kGroupSizes[static_cast<std::size_t>(spec.dimensions - 2)];
        pipeline.Dispatch(commandList, (spec.width + group.xy - 1) / group.xy, (spec.height + group.xy - 1) / group.xy,
                          (spec.depth + group.z - 1) / group.z);
        texture.Transition(commandList, VolumeTextureState::ShaderResource);
        if (DebugEnabled())
            spdlog::info("[cloud] 入力テクスチャの生成: texture={} generation={}", spec.name, impl.generation + 1);
    }
    impl.params = params;
    ++impl.generation;
}

VolumeTexture& CloudTextures::Texture(cloud_noise::TextureKind kind) {
    assert(impl_);
    return impl_->textures[static_cast<std::size_t>(kind)];
}
const cloud_noise::WeatherParams& CloudTextures::Params() const { return impl_->params; }
std::uint64_t CloudTextures::Generation() const { return impl_ ? impl_->generation : 0; }

} // namespace rs::render
