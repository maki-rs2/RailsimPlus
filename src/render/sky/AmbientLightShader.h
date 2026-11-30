#pragma once

namespace rs::render {
inline constexpr const char* kAmbientLightShader = R"HLSL(
// 向き direction の面が受ける環境光(拡散IBLの値)。
float3 StandardSkyAmbientLightFrom(TextureCube<float4> diffuseCube, SamplerState smp, float3 direction,
                                   float scale, float exposureCorrection) {
    return scale * diffuseCube.SampleLevel(smp, direction, 0).rgb * exposureCorrection;
}
float3 StandardSkyAmbientLight(TextureCube<float4> diffuseCube, SamplerState smp,
                                float scale, float exposureCorrection) {
    return StandardSkyAmbientLightFrom(diffuseCube, smp, float3(0.0, 1.0, 0.0), scale, exposureCorrection);
}
)HLSL";
} // namespace rs::render
