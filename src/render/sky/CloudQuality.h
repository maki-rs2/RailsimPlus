#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rs::render {

enum class CloudQuality : std::uint8_t { None, Low, Medium, High, Count };
struct CloudQualitySpec {
    CloudQuality quality;
    const char* key;
    std::uint32_t maxSteps;
    std::uint32_t sunSteps;
    std::uint32_t resolutionDivisor; // 雲の履歴の解像度 = 画面の縦横をこの値で割った大きさ
    std::uint32_t scatteringOrders;
    // IBL の環境ソースへ雲を重ねるときの歩数。0 なら IBL に雲を入れない。
    std::uint32_t iblMaxSteps;
    std::uint32_t iblSunSteps;
};
inline constexpr std::array<CloudQualitySpec, static_cast<std::size_t>(CloudQuality::Count)> kCloudQualities = {{
    {CloudQuality::None, "none", 0, 0, 0, 0, 0, 0},
    {CloudQuality::Low, "low", 48, 4, 2, 1, 0, 0},
    {CloudQuality::Medium, "medium", 64, 6, 2, 2, 24, 3},
    {CloudQuality::High, "high", 96, 6, 1, 3, 32, 4},
}};
static_assert([] {
    for (std::size_t i = 0; i < kCloudQualities.size(); ++i)
        if (static_cast<std::size_t>(kCloudQualities[i].quality) != i) return false;
    return true;
}());
inline constexpr CloudQuality kDefaultCloudQuality = CloudQuality::Medium;
constexpr const CloudQualitySpec& CloudSpecOf(CloudQuality quality) {
    return kCloudQualities[static_cast<std::size_t>(quality)];
}
constexpr CloudQuality CloudQualityFromKey(std::string_view key) {
    for (const CloudQualitySpec& spec : kCloudQualities)
        if (spec.key == key) return spec.quality;
    return kDefaultCloudQuality;
}
constexpr const char* CloudQualityKey(CloudQuality quality) { return CloudSpecOf(quality).key; }

} // namespace rs::render
