//
// CloudTemporalShader.h - 雲を間引いて計算し、前フレームの結果を向きで引き直して埋めるシェーダ
//
// 雲の履歴は画面より粗い解像度で持つ。毎フレーム、履歴の 4×4 画素のブロックごとに1画素だけをレイマーチし、
// 残りの画素は前フレームの履歴から引き直す。雲はほぼ無限遠にあるので、引き直しは視線の向きだけで決める
// (カメラの位置の移動は無視する)。前フレームの画面の外から入ってきた画素は、そのブロックで今回計算した値で埋める。
// 計算する位置は 4×4 のベイヤー順に回し、16 フレームで全画素が1回ずつ新しくなる。
//
#pragma once

#include <cstdint>
#include <format>
#include <string>

namespace rs::render {

inline constexpr std::uint32_t kCloudSparseBlock = 4;     // 間引きのブロックの1辺の画素数
inline constexpr std::uint32_t kCloudTemporalGroupSize = 8;

// ブロックの中で計算する位置の順番(4×4 のベイヤー順)。番号 k は (k & 3, k >> 2) の位置。
inline constexpr const char* kCloudSparseOrderShader = R"HLSL(
static const uint kCloudSparseOrder[16] = {0, 10, 2, 8, 5, 15, 7, 13, 1, 11, 3, 9, 4, 14, 6, 12};
uint2 CloudSparseOffset(uint frame) {
    uint k = kCloudSparseOrder[frame & 15u];
    return uint2(k & 3u, k >> 2);
}
uint2 CloudSparsePixel(uint2 block, uint frame, uint2 size) {
    return min(block * 4u + CloudSparseOffset(frame), size - 1u);
}
float2 CloudHistoryNdc(uint2 pixel, uint2 size) {
    float2 uv = (float2(pixel) + 0.5) / float2(size);
    return float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
}
)HLSL";

// レイマーチの本体(CloudMarchShader.h)の後ろにつなぐ。gMarch.z は書き込み先の UAV。
inline constexpr const char* kCloudTemporalMarchShader = R"HLSL(
float3 CloudViewDir(float2 ndc) {
    return normalize(gForward.xyz + ndc.x * gRight.w * gRight.xyz + ndc.y * gUp.w * gUp.xyz);
}
// 地平線の近くの空(地平線より下と、上 kCloudHorizonHazeDeg 度まで)は手前の空気のかすみなので、
// 雲の影に入ったぶんを、空の光(拡散IBL)に照らされたかすみに置き換える。それより上の空は遠くの大気の色なので変えない。
static const float kCloudHorizonHazeDeg = 6.0;
float4 CloudAt(uint2 pixel) {
    float3 dir = CloudViewDir(CloudHistoryNdc(pixel, gTarget.xy));
    float aerialShadow = CloudAerialShadow(dir);
    float4 cloud = CloudComposite(CloudMarch(dir), dir, aerialShadow);
    float haze = lerp(1.0, aerialShadow, saturate(1.0 - dir.y / sin(radians(kCloudHorizonHazeDeg))));
    cloud.rgb += cloud.a * (1.0 - haze) * CloudAmbient(float3(0.0, 1.0, 0.0));
    cloud.a *= haze;
    return cloud;
}
// ブロックごとに1画素だけ計算して、ブロックの位置へ詰めて書く。
[numthreads(CLOUD_TEMPORAL_GROUP_SIZE, CLOUD_TEMPORAL_GROUP_SIZE, 1)]
void CSMarchSparse(uint3 id : SV_DispatchThreadID) {
    uint2 blocks = (gTarget.xy + 3u) / 4u;
    if (any(id.xy >= blocks)) return;
    gBindlessRwTex2D[gMarch.z][id.xy] = CloudAt(CloudSparsePixel(id.xy, gTarget.z, gTarget.xy));
}
// 履歴が使えないとき(最初のフレーム・視点の瞬間移動・大きさの変更)は、全画素を計算する。
[numthreads(CLOUD_TEMPORAL_GROUP_SIZE, CLOUD_TEMPORAL_GROUP_SIZE, 1)]
void CSMarchFull(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= gTarget.xy)) return;
    gBindlessRwTex2D[gMarch.z][id.xy] = CloudAt(id.xy);
}
// カメラから太陽への雲の透過率を1値だけ求める(レンズフレアが可視度に掛ける)。gMarch.z は書き込み先の UAV。
[numthreads(1, 1, 1)]
void CSSunTransmittance(uint3 id : SV_DispatchThreadID) {
    float transmittance = CloudMarch(gSun.xyz).transmittance;
    gBindlessRwTex2D[gMarch.z][uint2(0, 0)] = float4(transmittance, transmittance, transmittance, 1.0);
}
// 雲の影マップ。gTarget.xy=マップの大きさ、gAerial.xy=中心のXZ[km]、gAerial.z=中心から端までの幅[km]
// (このパスは大気遠近を使わないので、その枠を借りる)。gMarch.z は書き込み先の UAV。
// テクセルの横が X、縦が Z(CloudShadowShader.h の CloudShadowAt と同じ向き)。
[numthreads(CLOUD_TEMPORAL_GROUP_SIZE, CLOUD_TEMPORAL_GROUP_SIZE, 1)]
void CSShadowMap(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= gTarget.xy)) return;
    float2 unit = (float2(id.xy) + 0.5) / float2(gTarget.xy);
    gBindlessRwTex2DR[gMarch.z][id.xy] = CloudShadowTransmittance(gAerial.xy + (unit * 2.0 - 1.0) * gAerial.z);
}
// 履歴を画面へ広げて、空の上に重ねる(rgb=散乱光、a=透過率)。
float4 PSComposite(VSOut input) : SV_TARGET {
    Texture2D<float4> history = gBindlessTex2D[gTarget.w];
    return history.SampleLevel(gClamp, float2(input.ndc.x * 0.5 + 0.5, 0.5 - input.ndc.y * 0.5), 0);
}
// IBL の環境ソースのキューブの1面へ重ねる。面の向きは gForward・gRight・gUp(半画角の tan は 1)。
float4 PSEnvCloud(VSOut input) : SV_TARGET {
    float3 dir = CloudViewDir(input.ndc);
    return CloudComposite(CloudMarch(dir), dir, 1.0);
}
)HLSL";

// 履歴の組み立て。今回計算した画素はその値を、それ以外は前フレームの履歴を向きで引き直して使う。
inline constexpr const char* kCloudResolveShader = R"HLSL(
cbuffer CloudResolveConstants : register(b0) {
    float4 gRight;        // w=横の tan(半画角)
    float4 gUp;           // w=縦の tan(半画角)
    float4 gForward;
    float4 gPrevRight;    // 前フレーム。w=横の tan(半画角)
    float4 gPrevUp;       // w=縦の tan(半画角)
    float4 gPrevForward;  // w=前フレームの履歴があるか
    uint4 gTextures;      // 今回の計算結果のSRV・前の履歴のSRV・今の履歴のUAV・計算した位置の番号
    uint4 gSize;          // 履歴の幅・高さ
};
SamplerState gClamp : register(s1);
[numthreads(CLOUD_TEMPORAL_GROUP_SIZE, CLOUD_TEMPORAL_GROUP_SIZE, 1)]
void CSResolve(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= gSize.xy)) return;
    uint2 block = id.xy / 4u;
    Texture2D<float4> fresh = gBindlessTex2D[gTextures.x];
    float4 value = fresh.Load(int3(block, 0));
    if (any(id.xy != CloudSparsePixel(block, gTextures.w, gSize.xy)) && gPrevForward.w > 0.0) {
        float2 ndc = CloudHistoryNdc(id.xy, gSize.xy);
        float3 dir = normalize(gForward.xyz + ndc.x * gRight.w * gRight.xyz + ndc.y * gUp.w * gUp.xyz);
        float forward = dot(dir, gPrevForward.xyz);
        if (forward > 1e-4) {
            float2 prev = float2(dot(dir, gPrevRight.xyz) / (forward * gPrevRight.w),
                                 dot(dir, gPrevUp.xyz) / (forward * gPrevUp.w));
            if (all(abs(prev) <= 1.0)) {
                Texture2D<float4> history = gBindlessTex2D[gTextures.y];
                value = history.SampleLevel(gClamp, float2(prev.x * 0.5 + 0.5, 0.5 - prev.y * 0.5), 0);
            }
        }
    }
    gBindlessRwTex2D[gTextures.z][id.xy] = value;
}
)HLSL";

inline std::string CloudTemporalDefines() {
    static_assert(kCloudSparseBlock == 4, "シェーダのブロックは 4×4 の順番表で書いている");
    return std::format("#define CLOUD_TEMPORAL_GROUP_SIZE {}\n", kCloudTemporalGroupSize);
}

inline std::string BuildCloudResolveShader() {
    return CloudTemporalDefines() + kCloudSparseOrderShader + kCloudResolveShader;
}

} // namespace rs::render
