#pragma once

namespace rs::render {
inline constexpr const char* kAerialSamplingShader = R"HLSL(
float ApSubUvFromUnit(float u, float resolution) { return (u * (resolution - 1.0) + 0.5) / resolution; }

float4 SampleAerialPerspective(Texture2D<float4> lut, SamplerState smp, float2 unitXy,
                               float distanceKm, float sliceCount, float tileSize, float maxDistanceKm) {
    float slicePos = sqrt(saturate(distanceKm / maxDistanceKm)) * (sliceCount - 1.0);
    float slice0 = floor(slicePos);
    float slice1 = min(slice0 + 1.0, sliceCount - 1.0);
    float atlasWidth = sliceCount * tileSize;
    float inTileU = ApSubUvFromUnit(unitXy.x, tileSize) * tileSize;
    float v = ApSubUvFromUnit(unitXy.y, tileSize);
    float4 a = lut.SampleLevel(smp, float2((slice0 * tileSize + inTileU) / atlasWidth, v), 0);
    float4 b = lut.SampleLevel(smp, float2((slice1 * tileSize + inTileU) / atlasWidth, v), 0);
    return lerp(a, b, slicePos - slice0);
}
)HLSL";
} // namespace rs::render
