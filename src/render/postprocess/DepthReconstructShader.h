//
// DepthReconstructShader.h - Reversed-Z の深度から視空間の位置を戻す HLSL 関数(資源・定数に依存しない)
//
// AO(AmbientOcclusionShader.h)とメッシュのローカルライトの遮蔽(MeshLocalLightOcclusionShader.h)が、
// 先頭に連結して使う。depthLin は (A, B) で、視空間の z = B / (d - A)(C++ 側は DepthReconstruct.h)。
// 視空間は左手系で z が奥。uv は左上が原点、NDC は上が正。
//
#pragma once

namespace rs::render {

inline constexpr const char* kDepthReconstructShader = R"HLSL(
float DepthToViewZ(float d, float2 depthLin) { return depthLin.y / (d - depthLin.x); }

float2 UvToNdc(float2 uv) { return float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0); }
float2 NdcToUv(float2 ndc) { return float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5); }

// 深度 d の画素(画面の uv)の視空間の位置。tanHalf は (tan(水平視野/2), tan(垂直視野/2))。
float3 ViewPosFromDepth(float d, float2 uv, float2 tanHalf, float2 depthLin) {
    float z = DepthToViewZ(d, depthLin);
    return float3(UvToNdc(uv) * tanHalf * z, z);
}
)HLSL";

} // namespace rs::render
