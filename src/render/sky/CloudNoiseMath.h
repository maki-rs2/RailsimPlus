#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace rs::render::cloud_noise {

using Point = std::array<double, 3>;
using Texel = std::array<double, 4>;
enum class TextureKind { Shape, Detail, Weather, Curl, High, Count };
inline constexpr std::size_t kTextureCount = static_cast<std::size_t>(TextureKind::Count);

struct TextureSpec {
    TextureKind kind;
    const char* name;
    const wchar_t* entry;
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t depth;
    std::uint32_t channels;
    int dimensions;
    bool weather;
    bool needsLowerLayer;
};

inline constexpr std::array<TextureSpec, kTextureCount> kTextures = {{
    {TextureKind::Shape, "shape", L"Shape", 128, 128, 128, 4, 3, false, true},
    {TextureKind::Detail, "detail", L"Detail", 32, 32, 32, 4, 3, false, true},
    {TextureKind::Weather, "weather", L"Weather", 512, 512, 1, 4, 2, true, true},
    {TextureKind::Curl, "curl", L"Curl", 128, 128, 1, 2, 2, false, true},
    {TextureKind::High, "high", L"High", 1024, 1024, 1, 1, 2, false, false},
}};
static_assert([] {
    for (std::size_t i = 0; i < kTextures.size(); ++i)
        if (static_cast<std::size_t>(kTextures[i].kind) != i) return false;
    return true;
}());

// 周期は正規化座標で1。オクターブを増やすたび格子の周期も倍にする。
inline constexpr int kPerlinOctaves = 4;
inline constexpr std::array<double, 3> kWorleyWeights = {0.625, 0.25, 0.125};
inline constexpr std::array<int, 3> kShapeCells = {4, 8, 16};
inline constexpr std::array<int, 3> kDetailCells = {1, 2, 4};
inline constexpr int kPerlinCells = 4;
inline constexpr int kWeatherCells = 4;
inline constexpr int kCurlCells = 4;
inline constexpr int kHighCellsX = 2;
inline constexpr int kHighCellsY = 32;
inline constexpr double kCurlStep = 1.0 / 1024.0;
inline constexpr double kCurlStrength = 0.25;
// 天気マップの量 = 指定の量 + (低周波ノイズ - 0.5) × この値。大きいほど雲の有る所と無い所の差がはっきりする。
inline constexpr double kCoverageContrast = 1.5;
// 降水の濃淡。弱くして、雨の降る場所が大きなかたまりにならず、空全体で雨の強さがそろうようにする。
inline constexpr double kPrecipitationContrast = 0.3;
// fbm・Perlin-Worley の生の値が実際に取る範囲。出力の前にこの範囲を 0〜1 へ引き伸ばす。
struct NoiseRange { double low; double high; };
inline constexpr NoiseRange kPerlinFbmRange = {0.27, 0.74};
inline constexpr NoiseRange kWorleyFbmRange = {0.40, 0.98};
inline constexpr NoiseRange kPerlinWorleyRange = {0.30, 0.96};
// いちばん細かいオクターブでも、1セルが2テクセル以上に広がるようにする(細かすぎると折り返しのざらつきになる)。
inline constexpr int kWorleyOctaveScale = 1 << (static_cast<int>(kWorleyWeights.size()) - 1);
inline constexpr int kPerlinOctaveScale = 1 << (kPerlinOctaves - 1);
static_assert(kShapeCells[2] * kWorleyOctaveScale * 2 <= 128);
static_assert(kPerlinCells * kPerlinOctaveScale * 2 <= 128);
static_assert(kDetailCells[2] * kWorleyOctaveScale * 2 <= 32);
static_assert(kWeatherCells * kPerlinOctaveScale * 2 <= 512);
static_assert(kHighCellsY * kPerlinOctaveScale * 2 <= 1024);
inline constexpr double kComparisonTolerance = 2.0 / 255.0;

struct WeatherParams {
    double coverage = 0.0;
    double type = 0.0;
    double typeVariation = 0.0;
    double precipitation = 0.0;
    double coverageFloor = 0.0;   // ノイズで揺らした量の下限(降水で全面に敷く雲)
    double coverageContrast = kCoverageContrast; // 量を揺らすノイズの濃淡の強さ
    bool operator==(const WeatherParams&) const = default;
};

std::uint32_t Hash(int x, int y, int z, std::uint32_t seed);
double Perlin(Point point, std::array<int, 3> cells, std::uint32_t seed, int dimensions = 3);
double Worley(Point point, int cells, std::uint32_t seed, int dimensions = 3);
double PerlinFbm(Point point, std::array<int, 3> cells, std::uint32_t seed, int dimensions = 3);
double WorleyFbm(Point point, int cells, std::uint32_t seed, int dimensions = 3);
Texel Sample(TextureKind kind, Point point, const WeatherParams& params);
// 降水を揺らすノイズの濃淡の強さ。全体の降水が多いほど弱め、降水の多い空は場所によらず同じように降らせる。
// 少ないうちは雲の量と同じ強さで、局地的な降水にする。
double PrecipitationContrast(double precipitation);
// 天気マップの B(降水)が取る最大値。雲の球殻の上端をこの値で決める。
double MaxPrecipitation(double precipitation);
// 全体の降水に合わせて全面に敷く雲の量の下限。降水 overcastAt 以上で overcast。
double PrecipitationCoverageFloor(double precipitation, double overcast, double overcastAt);
// 雲の量を揺らすノイズの濃淡の強さ。全体の降水が evenAt に届くと0になり、どこでも同じ量になる。
double CoverageContrast(double precipitation, double evenAt);
// 下限で持ち上げた全体の雲の量。
double CoverageWithPrecipitation(double coverage, double precipitation, double overcast, double overcastAt);
Point TexelPoint(const TextureSpec& spec, double x, double y, double z);

} // namespace rs::render::cloud_noise
