#include "CloudNoiseMath.h"

#include <algorithm>
#include <cmath>

namespace rs::render::cloud_noise {
namespace {

double Saturate(double value) { return std::clamp(value, 0.0, 1.0); }
int Wrap(int value, int period) { return (value % period + period) % period; }
double Fade(double value) { return value * value * value * (value * (value * 6.0 - 15.0) + 10.0); }
double Stretch(double value, NoiseRange range) { return Saturate((value - range.low) / (range.high - range.low)); }
double Random(std::uint32_t value) { return static_cast<double>(value & 0xffffu) / 65536.0; }

double PerlinWorley(Point point, int cells, int dimensions) {
    const double perlin = PerlinFbm(point, {cells, cells, cells}, 11, dimensions);
    const double worley = WorleyFbm(point, cells, 23, dimensions);
    return Stretch((perlin + 1.0 - worley) / (2.0 - worley), kPerlinWorleyRange);
}

Texel Shape(Point point, const WeatherParams&) {
    return {PerlinWorley(point, kPerlinCells, 3), WorleyFbm(point, kShapeCells[0], 31),
            WorleyFbm(point, kShapeCells[1], 31), WorleyFbm(point, kShapeCells[2], 31)};
}
Texel Detail(Point point, const WeatherParams&) {
    return {WorleyFbm(point, kDetailCells[0], 47), WorleyFbm(point, kDetailCells[1], 47),
            WorleyFbm(point, kDetailCells[2], 47), 0.0};
}
// 量と降水は同じノイズで揺らし、雲の多い場所ほど降水も多くする。0 と 1 はノイズを使わずに全面その値にする。
double Contrasted(double amount, double noise, double contrast) {
    if (amount >= 1.0) return 1.0;
    if (amount <= 0.0) return 0.0;
    return Saturate(amount + (noise - 0.5) * contrast);
}
Texel Weather(Point point, const WeatherParams& params) {
    const double noise = PerlinWorley(point, kWeatherCells, 2);
    const double variation = PerlinFbm(point, {kWeatherCells, kWeatherCells, 1}, 71, 2);
    return {std::max(Contrasted(params.coverage, noise, params.coverageContrast), params.coverageFloor), Saturate(params.type + (variation - 0.5) * params.typeVariation),
            Contrasted(params.precipitation, noise, PrecipitationContrast(params.precipitation)), 0.0};
}
Texel Curl(Point point, const WeatherParams&) {
    Point plusY = point, minusY = point, plusX = point, minusX = point;
    plusY[1] += kCurlStep;
    minusY[1] -= kCurlStep;
    plusX[0] += kCurlStep;
    minusX[0] -= kCurlStep;
    const std::array<int, 3> cells = {kCurlCells, kCurlCells, 1};
    const double dx = (Perlin(plusX, cells, 83, 2) - Perlin(minusX, cells, 83, 2)) / (2.0 * kCurlStep);
    const double dy = (Perlin(plusY, cells, 83, 2) - Perlin(minusY, cells, 83, 2)) / (2.0 * kCurlStep);
    return {Saturate(0.5 + 0.5 * dy * kCurlStrength), Saturate(0.5 - 0.5 * dx * kCurlStrength), 0.0, 0.0};
}
Texel High(Point point, const WeatherParams&) {
    return {PerlinFbm(point, {kHighCellsX, kHighCellsY, 1}, 97, 2), 0.0, 0.0, 0.0};
}

using Sampler = Texel (*)(Point, const WeatherParams&);
constexpr std::array<Sampler, kTextureCount> kSamplers = {Shape, Detail, Weather, Curl, High};

} // namespace

std::uint32_t Hash(int x, int y, int z, std::uint32_t seed) {
    // PCG の整数出力変換。符号なしの乗算は32bitで巡回する。
    std::uint32_t state = static_cast<std::uint32_t>(x) * 1597334677u ^
                          static_cast<std::uint32_t>(y) * 3812015801u ^
                          static_cast<std::uint32_t>(z) * 2798796415u ^ seed;
    state = state * 747796405u + 2891336453u;
    const std::uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

double Perlin(Point point, std::array<int, 3> cells, std::uint32_t seed, int dimensions) {
    std::array<int, 3> base;
    Point fraction, fade;
    for (int axis = 0; axis < 3; ++axis) {
        const double coordinate = point[axis] * cells[axis];
        base[axis] = static_cast<int>(std::floor(coordinate));
        fraction[axis] = coordinate - std::floor(coordinate);
        fade[axis] = Fade(fraction[axis]);
    }
    double value = 0.0;
    for (int z = 0; z < dimensions - 1; ++z) {
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 2; ++x) {
                const std::uint32_t hash = Hash(Wrap(base[0] + x, cells[0]), Wrap(base[1] + y, cells[1]),
                                                Wrap(base[2] + z, cells[2]), seed);
                const Point offset = {fraction[0] - x, fraction[1] - y, fraction[2] - z};
                const std::array<int, 3> corner = {x, y, z};
                double gradient = 0.0, weight = 1.0;
                for (int axis = 0; axis < dimensions; ++axis) {
                    gradient += offset[axis] * (static_cast<double>((hash >> axis) & 1u) * 2.0 - 1.0);
                    weight *= corner[axis] == 0 ? 1.0 - fade[axis] : fade[axis];
                }
                value += gradient * weight / std::sqrt(static_cast<double>(dimensions));
            }
        }
    }
    return Saturate(0.5 + 0.5 * value);
}

double Worley(Point point, int cells, std::uint32_t seed, int dimensions) {
    std::array<int, 3> base;
    Point fraction;
    for (int axis = 0; axis < 3; ++axis) {
        const double coordinate = point[axis] * cells;
        base[axis] = static_cast<int>(std::floor(coordinate));
        fraction[axis] = coordinate - std::floor(coordinate);
    }
    double nearestSquared = static_cast<double>(dimensions);
    for (int z = 2 - dimensions; z <= dimensions - 2; ++z) {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                const int cx = Wrap(base[0] + x, cells), cy = Wrap(base[1] + y, cells);
                const int cz = Wrap(base[2] + z, cells) * (dimensions - 2);
                const Point feature = {x + Random(Hash(cx, cy, cz, seed)),
                                       y + Random(Hash(cx, cy, cz, seed + 1u)),
                                       z + Random(Hash(cx, cy, cz, seed + 2u))};
                double distanceSquared = 0.0;
                for (int axis = 0; axis < dimensions; ++axis) {
                    const double delta = feature[axis] - fraction[axis];
                    distanceSquared += delta * delta;
                }
                nearestSquared = std::min(nearestSquared, distanceSquared);
            }
        }
    }
    return Saturate(1.0 - std::sqrt(nearestSquared / dimensions));
}

double PerlinFbm(Point point, std::array<int, 3> cells, std::uint32_t seed, int dimensions) {
    double value = 0.0, amplitude = 1.0, total = 0.0;
    for (int octave = 0; octave < kPerlinOctaves; ++octave) {
        value += amplitude * Perlin(point, cells, seed + static_cast<std::uint32_t>(octave), dimensions);
        total += amplitude;
        amplitude *= 0.5;
        for (int& cell : cells) cell *= 2;
    }
    return Stretch(value / total, kPerlinFbmRange);
}

double WorleyFbm(Point point, int cells, std::uint32_t seed, int dimensions) {
    double value = 0.0;
    for (std::size_t octave = 0; octave < kWorleyWeights.size(); ++octave) {
        value += kWorleyWeights[octave] * Worley(point, cells, seed + static_cast<std::uint32_t>(octave) * 3u, dimensions);
        cells *= 2;
    }
    return Stretch(value, kWorleyFbmRange);
}

double PrecipitationCoverageFloor(double precipitation, double overcast, double overcastAt) {
    return overcast * Saturate(precipitation / overcastAt);
}

double CoverageWithPrecipitation(double coverage, double precipitation, double overcast, double overcastAt) {
    return std::max(coverage, PrecipitationCoverageFloor(precipitation, overcast, overcastAt));
}

double CoverageContrast(double precipitation, double evenAt) {
    return kCoverageContrast * (1.0 - Saturate(precipitation / evenAt));
}

double PrecipitationContrast(double precipitation) {
    return kPrecipitationContrast * (1.0 - Saturate(precipitation));
}

double MaxPrecipitation(double precipitation) {
    if (precipitation >= 1.0) return 1.0;
    if (precipitation <= 0.0) return 0.0;
    return Saturate(precipitation + 0.5 * PrecipitationContrast(precipitation));
}

Texel Sample(TextureKind kind, Point point, const WeatherParams& params) {
    return kSamplers[static_cast<std::size_t>(kind)](point, params);
}

Point TexelPoint(const TextureSpec& spec, double x, double y, double z) {
    // 2DではZを0に固定し、全軸で周期1のテクセル中心を評価する。
    return {(x + 0.5) / spec.width, (y + 0.5) / spec.height,
            (z + 0.5) / spec.depth * (spec.dimensions - 2)};
}

} // namespace rs::render::cloud_noise
