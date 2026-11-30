//
// CloudShadowShader.h - 雲の影を受ける側のHLSL(メッシュ・ボリュメトリックフォグ・粒子が共有する)
//
// 雲の影マップは、y=0 の平面の上で、各点から太陽へ向かって雲の層を抜ける透過率を持つ(CloudPass が作る)。
// 受ける点は、太陽の方向に沿って y=0 の平面へ写してから引く。マップの外は、いちばん近い端の値を使う
// (外を日なたにすると、曇った空の下で遠くの山だけ日が当たって見えるため)。
// 使う側は、この関数の前に gBindlessTex2DR(bindless の Texture2D<float>)を宣言しておく。
//
#pragma once

namespace rs::render {

inline constexpr const char* kCloudShadowShader = R"HLSL(
// 太陽の直射光に掛ける雲の影の係数(1=日なた)。area・index は ShadowConstants の cloudArea・cloudIndex と同じ並び。
float CloudShadowAt(float3 wpos, float3 toSun, float4 area, uint4 index, SamplerState smp) {
    if (index.y == 0u || area.w <= 0.0) return 1.0;
    float2 xz = wpos.xz - toSun.xz / max(toSun.y, 0.05) * wpos.y;
    float2 local = clamp((xz - area.xy) / area.z, -1.0, 1.0);
    Texture2D<float> map = gBindlessTex2DR[index.x];
    float transmittance = map.SampleLevel(smp, local * 0.5 + 0.5, 0);
    return lerp(1.0, transmittance, area.w);
}
// from から to までの視線に沿った雲の影の平均(1=日なた)。影マップの幅より先は、幅の分だけを見る。
// 大気遠近・フォグの太陽に照らされた散乱を、曇ったぶん弱めるのに使う。
static const uint kCloudShadowRaySamples = 4;
float CloudShadowAlongRay(float3 from, float3 to, float3 toSun, float4 area, uint4 index, SamplerState smp) {
    if (index.y == 0u || area.w <= 0.0) return 1.0;
    float3 ray = to - from;
    float rayLength = length(ray);
    if (rayLength <= 0.0) return CloudShadowAt(from, toSun, area, index, smp);
    float3 step = ray / rayLength * min(rayLength, area.z);
    float sum = 0.0;
    [unroll] for (uint i = 0; i < kCloudShadowRaySamples; ++i)
        sum += CloudShadowAt(from + step * ((float(i) + 0.5) / float(kCloudShadowRaySamples)), toSun, area, index, smp);
    return sum / float(kCloudShadowRaySamples);
}
)HLSL";

} // namespace rs::render
