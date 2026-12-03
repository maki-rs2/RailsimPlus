//
// MeshLocalLightOcclusionShader.h - ローカルライトの画面空間の遮蔽(短い光線たどり)の HLSL
//
// 受け側の点から光源へ向かって深度プリパスの深度の上を数歩たどり、間に物があれば、その光源の拡散と鏡面を弱める。
// 影のマップは持たないので、物の陰や壁の裏まで光が回る見え方を減らすための近似で、見えている面の手前側しか遮れない。
// 太陽・月・環境光・霧には掛けない。
// 深度から奥行きを戻す式は DepthReconstructShader.h(これの前に連結する)。射影は b2 の gViewProj で、
// プリパスが深度を描いたときと同じ行列(TAA のジッタ入り)。
// kMeshShader の cbuffer の gLocalLightOcclusion・gLocalLightOcclusionParams を読む。
//
#pragma once

namespace rs::render {

inline constexpr const char* kMeshLocalLightOcclusionShader = R"HLSL(
// 受け側の点を法線へずらす距離 = max(kOcclusionMinNormalBias, 視空間の奥行き × kOcclusionNormalBiasPerMeter)。
// 後者は、遠くで画素1〜2個ぶんになる大きさ。自分の面を遮蔽物と取り違えないための余白。
static const float kOcclusionMinNormalBias = 0.03;
static const float kOcclusionNormalBiasPerMeter = 0.002;
// 厚みのうち、遮蔽が0から1へ立ち上がる(1から0へ立ち下がる)区間の割合。段にならないよう滑らかにつなぐ。
static const float kOcclusionSoftEdgeRatio = 0.25;
// 近面より手前へ回った点は画面へ射影できないので、そこで打ち切る。
static const float kOcclusionMinClipW = 0.02;

bool LocalLightOcclusionActive() { return gLocalLightOcclusion.x != 0u; }

uint LocalLightOcclusionMaxLights() { return gLocalLightOcclusion.z >> 8u; }

// 歩の始まりをずらす 0〜1 の値(画素ごとに違い、種(フレーム)ごとに変わる。TAA が平均して消す)。
// ずらさない設定(種が0)のときは、歩の中央を使う。
float LocalLightOcclusionNoise(float3 wpos) {
    if (!LocalLightOcclusionActive() || gLocalLightOcclusion.w == 0u) return 0.5;
    float4 clip = mul(float4(wpos, 1.0), gViewProj);
    float2 size = float2(gLocalLightOcclusion.y & 0xFFFFu, gLocalLightOcclusion.y >> 16u);
    float2 pixel = floor(NdcToUv(clip.xy / max(clip.w, 1e-4)) * size);
    pixel += 5.588238 * float(gLocalLightOcclusion.w & 63u);
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

// たどり始めの点(受け側の点を法線へずらした点)と、それを射影した値。光源によらないので、画素で1回だけ求める。
struct LocalLightOcclusionOrigin {
    float3 start;
    float4 clipStart;
};

// wpos は受け側の点、vertexNormal は正規化した頂点法線。
LocalLightOcclusionOrigin MakeLocalLightOcclusionOrigin(float3 wpos, float3 vertexNormal) {
    const float depthOfReceiver = mul(float4(wpos, 1.0), gViewProj).w;
    LocalLightOcclusionOrigin origin;
    origin.start = wpos + vertexNormal * max(kOcclusionMinNormalBias, depthOfReceiver * kOcclusionNormalBiasPerMeter);
    origin.clipStart = mul(float4(origin.start, 1.0), gViewProj);
    return origin;
}

// たどり始めの点 origin から光源の位置 lightPosition までの見える割合(0=遮られた、1=遮られない)。
// noise は LocalLightOcclusionNoise の値。光源に近い位置の遮蔽ほど弱める(光源のすぐそばの物は、その光源の光を遮りにくい)。
// 射影は同次座標の上で一次式なので、歩の点の射影は、始点と終点の射影を同じ割合で補間した値と同じ。
float LocalLightVisibility(LocalLightOcclusionOrigin origin, float3 lightPosition, float noise) {
    Texture2D<float> depthTexture = gBindlessTex2DR[gLocalLightOcclusion.x];
    const float2 size = float2(gLocalLightOcclusion.y & 0xFFFFu, gLocalLightOcclusion.y >> 16u);
    const uint steps = gLocalLightOcclusion.z & 0xFFu;
    const float thickness = gLocalLightOcclusionParams.y;
    const float2 depthLin = gLocalLightOcclusionParams.zw;

    const float3 toLight = lightPosition - origin.start;
    const float lightDistance = length(toLight);
    const float3 direction = toLight / max(lightDistance, 1e-4);
    // 光源の手前で止める(灯具や発光面そのものが深度に入っているので、そこまでたどると自分に当たる)。
    const float travel = max(lightDistance - thickness, 0.0);
    const float soft = max(thickness * kOcclusionSoftEdgeRatio, 1e-4);
    const float4 clipEnd = mul(float4(origin.start + direction * travel, 1.0), gViewProj);

    float blocked = 0.0;
    [loop] for (uint i = 0u; i < steps; ++i) {
        const float along = (float(i) + noise) / float(steps);
        const float4 clip = lerp(origin.clipStart, clipEnd, along);
        if (clip.w <= kOcclusionMinClipW) break;
        const float2 ndc = clip.xy / clip.w;
        if (any(abs(ndc) > 1.0)) break;  // 画面の外へ出たら、そこから先は遮らない
        const int2 pixel = min(int2(NdcToUv(ndc) * size), int2(size) - 1);
        const float depth = depthTexture.Load(int3(pixel, 0));
        if (depth <= 0.0) continue;  // 何も描かれていない画素(空)
        // 点が見えている面より奥にあり、差が厚み以内なら遮られたとみなす。
        const float behind = clip.w - DepthToViewZ(depth, depthLin);
        const float inside = saturate(behind / soft) * saturate((thickness - behind) / soft);
        blocked = max(blocked, inside * (1.0 - along));
    }
    return 1.0 - blocked;
}
)HLSL";

} // namespace rs::render
