#pragma once

namespace rs::render {

inline constexpr const char* kCloudNoiseShader = R"HLSL(
cbuffer CloudConstants : register(b0) {
    uint outputIndex;
    uint width;
    uint height;
    uint depth;
    float coverage;
    float cloudType;
    float typeVariation;
    float precipitation;
    float coverageFloor;
    float coverageContrast;
};
// 量と降水は同じノイズで揺らし、雲の多い場所ほど降水も多くする。0 と 1 はノイズを使わずに全面その値にする。
float Contrasted(float amount, float noise, float contrast) {
    if (amount >= 1.0) return 1.0;
    if (amount <= 0.0) return 0.0;
    return saturate(amount + (noise - 0.5) * contrast);
}
// 降水の濃淡は、全体の降水が多いほど弱める(CPU 側の PrecipitationContrast と同じ式)。
float PrecipitationContrast(float amount) { return PRECIPITATION_CONTRAST * (1.0 - saturate(amount)); }

uint Hash(int3 p, uint seed) {
    uint state = uint(p.x) * 1597334677u ^ uint(p.y) * 3812015801u ^ uint(p.z) * 2798796415u ^ seed;
    state = state * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}
int3 Wrap(int3 p, int3 period) { return (p % period + period) % period; }
float Stretch(float value, float low, float high) { return saturate((value - low) / (high - low)); }
float Random(uint value) { return float(value & 0xffffu) / 65536.0; }
float Perlin(float3 p, int3 cells, uint seed, int dimensions) {
    float3 coordinate = p * cells;
    int3 base = int3(floor(coordinate));
    float3 f = frac(coordinate);
    float3 fade = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float value = 0.0;
    for (int z = 0; z < dimensions - 1; ++z) {
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 2; ++x) {
                int3 corner = int3(x, y, z);
                uint hash = Hash(Wrap(base + corner, cells), seed);
                float3 offset = f - corner;
                float gradient = 0.0, weight = 1.0;
                for (int axis = 0; axis < dimensions; ++axis) {
                    gradient += offset[axis] * (float((hash >> axis) & 1u) * 2.0 - 1.0);
                    weight *= corner[axis] == 0 ? 1.0 - fade[axis] : fade[axis];
                }
                value += gradient * weight / sqrt(float(dimensions));
            }
        }
    }
    return saturate(0.5 + 0.5 * value);
}
float Worley(float3 p, int cells, uint seed, int dimensions) {
    float3 coordinate = p * cells;
    int3 base = int3(floor(coordinate));
    float3 f = frac(coordinate);
    float nearestSquared = float(dimensions);
    for (int z = 2 - dimensions; z <= dimensions - 2; ++z) {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                int3 cell = Wrap(base + int3(x, y, z), int3(cells, cells, cells));
                cell.z *= dimensions - 2;
                float3 feature = float3(x + Random(Hash(cell, seed)), y + Random(Hash(cell, seed + 1u)),
                                        z + Random(Hash(cell, seed + 2u)));
                float distanceSquared = 0.0;
                for (int axis = 0; axis < dimensions; ++axis) {
                    float delta = feature[axis] - f[axis];
                    distanceSquared += delta * delta;
                }
                nearestSquared = min(nearestSquared, distanceSquared);
            }
        }
    }
    return saturate(1.0 - sqrt(nearestSquared / dimensions));
}
float PerlinFbm(float3 p, int3 cells, uint seed, int dimensions) {
    float value = 0.0, amplitude = 1.0, total = 0.0;
    for (int octave = 0; octave < PERLIN_OCTAVES; ++octave) {
        value += amplitude * Perlin(p, cells, seed + uint(octave), dimensions);
        total += amplitude;
        amplitude *= 0.5;
        cells *= 2;
    }
    return Stretch(value / total, PERLIN_FBM_LOW, PERLIN_FBM_HIGH);
}
float WorleyFbm(float3 p, int cells, uint seed, int dimensions) {
    const float weights[] = {WORLEY_WEIGHT0, WORLEY_WEIGHT1, WORLEY_WEIGHT2};
    float value = 0.0;
    for (uint octave = 0; octave < WORLEY_OCTAVES; ++octave) {
        value += weights[octave] * Worley(p, cells, seed + octave * 3u, dimensions);
        cells *= 2;
    }
    return Stretch(value, WORLEY_FBM_LOW, WORLEY_FBM_HIGH);
}
float PerlinWorley(float3 p, int cells, int dimensions) {
    float perlin = PerlinFbm(p, int3(cells, cells, cells), 11, dimensions);
    float worley = WorleyFbm(p, cells, 23, dimensions);
    return Stretch((perlin + 1.0 - worley) / (2.0 - worley), PERLIN_WORLEY_LOW, PERLIN_WORLEY_HIGH);
}
float3 Point3(uint3 id) { return (float3(id) + 0.5) / float3(width, height, depth); }
float3 Point2(uint3 id) { return float3((float2(id.xy) + 0.5) / float2(width, height), 0.0); }

[numthreads(CLOUD_GROUP_3D, CLOUD_GROUP_3D, CLOUD_GROUP_3D)]
void Shape(uint3 id : SV_DispatchThreadID) {
    if (any(id >= uint3(width, height, depth))) return;
    float3 p = Point3(id);
    gBindlessRwTex3D[outputIndex][id] = float4(PerlinWorley(p, PERLIN_CELLS, 3),
        WorleyFbm(p, SHAPE_CELLS0, 31, 3), WorleyFbm(p, SHAPE_CELLS1, 31, 3), WorleyFbm(p, SHAPE_CELLS2, 31, 3));
}
[numthreads(CLOUD_GROUP_3D, CLOUD_GROUP_3D, CLOUD_GROUP_3D)]
void Detail(uint3 id : SV_DispatchThreadID) {
    if (any(id >= uint3(width, height, depth))) return;
    float3 p = Point3(id);
    gBindlessRwTex3D[outputIndex][id] = float4(WorleyFbm(p, DETAIL_CELLS0, 47, 3),
        WorleyFbm(p, DETAIL_CELLS1, 47, 3), WorleyFbm(p, DETAIL_CELLS2, 47, 3), 0.0);
}
[numthreads(CLOUD_GROUP_2D, CLOUD_GROUP_2D, 1)]
void Weather(uint3 id : SV_DispatchThreadID) {
    if (any(id >= uint3(width, height, depth))) return;
    float3 p = Point2(id);
    float noise = PerlinWorley(p, WEATHER_CELLS, 2);
    float n2 = PerlinFbm(p, int3(WEATHER_CELLS, WEATHER_CELLS, 1), 71, 2);
    gBindlessRwTex2D[outputIndex][id.xy] = float4(max(Contrasted(coverage, noise, coverageContrast), coverageFloor),
        saturate(cloudType + (n2 - 0.5) * typeVariation), Contrasted(precipitation, noise, PrecipitationContrast(precipitation)), 0.0);
}
[numthreads(CLOUD_GROUP_2D, CLOUD_GROUP_2D, 1)]
void Curl(uint3 id : SV_DispatchThreadID) {
    if (any(id >= uint3(width, height, depth))) return;
    float3 p = Point2(id);
    int3 cells = int3(CURL_CELLS, CURL_CELLS, 1);
    float dx = (Perlin(p + float3(CURL_STEP, 0, 0), cells, 83, 2) -
                Perlin(p - float3(CURL_STEP, 0, 0), cells, 83, 2)) / (2.0 * CURL_STEP);
    float dy = (Perlin(p + float3(0, CURL_STEP, 0), cells, 83, 2) -
                Perlin(p - float3(0, CURL_STEP, 0), cells, 83, 2)) / (2.0 * CURL_STEP);
    gBindlessRwTex2DRg[outputIndex][id.xy] = saturate(0.5 + 0.5 * float2(dy, -dx) * CURL_STRENGTH);
}
[numthreads(CLOUD_GROUP_2D, CLOUD_GROUP_2D, 1)]
void High(uint3 id : SV_DispatchThreadID) {
    if (any(id >= uint3(width, height, depth))) return;
    gBindlessRwTex2DR[outputIndex][id.xy] = PerlinFbm(Point2(id), int3(HIGH_CELLS_X, HIGH_CELLS_Y, 1), 97, 2);
}
)HLSL";

} // namespace rs::render
