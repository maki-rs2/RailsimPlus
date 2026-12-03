//
// LocalLightGridShader.h - ローカルライトの格子の引き方と光源1件の読み出しの HLSL(メッシュと霧が共用する)
//
// bindless の生バッファ(gBindlessRawBuf)に入った光源の一覧・マスの見出し・番号の一覧を引く。
// 格子の位置は LocalLightGridParams で受け取る。メッシュは cbuffer の gLocalLights・gLocalLightGrid から、
// 霧は自分の定数から組み立てて渡す。
// 光源の並びは C++ 側 LocalLightGpu(LocalLight.h)と一致させる。
//
#pragma once

namespace rs::render {

inline constexpr const char* kLocalLightGridShader = R"HLSL(
// C++側 LocalLightGpu(render/effects/LocalLight.h)と並びを一致させる。1件96バイト。
static const uint kLocalLightStride = 96u;
// 長方形は円錐の外側の余弦の欄に、余弦の範囲外の値(C++側 kRectangleConeMarker = 2)を入れる。これより大きければ長方形。
static const float kLocalLightRectangleConeThreshold = 1.0;
bool IsRectangleLight(float cosOuter) { return cosOuter > kLocalLightRectangleConeThreshold; }

struct LocalLightData {
    float3 position;     // 長方形は中心
    float range;
    float3 direction;    // 照らす向き(長方形は光る面の向き)。正規化済み
    float cosOuter;
    float3 color;        // 円錐は 強さ(照度 ÷ π の単位で距離1mの値)、長方形は面の明るさ(輝度)。fade は掛け済み
    float cosInner;
    float minDistanceSq;
    // 長方形だけ。円錐の点の光源は0。
    float3 halfU;        // 長方形の半辺。cross(halfU, halfV) は direction の向き
    float3 halfV;
    float uLength;       // halfU の長さ
    float vLength;       // halfV の長さ
    float area;          // 長方形の面積
    float sourceRadius;  // 長方形と同じ面積の円の半径
};

// 格子の引き方。srv が0なら光源が無い。
struct LocalLightGridParams {
    uint srv;            // 生バッファの SRV 絶対番号
    uint cellsOffset;    // マスの見出しのバイト位置
    uint indicesOffset;  // 番号の一覧のバイト位置
    uint side;           // 一辺のマス数
    float2 origin;       // 格子の原点(XZ)
    float cellSize;      // マスの大きさ[m]
};

// ワールド位置のマスの見出し(x=番号の一覧の始まり y=件数)。格子の外は0件。
uint2 LocalLightCellAt(LocalLightGridParams grid, float3 wpos) {
    if (grid.srv == 0u) return uint2(0u, 0u);
    int2 cell = int2(floor((wpos.xz - grid.origin) / grid.cellSize));
    if (any(cell < 0) || any(cell >= int(grid.side))) return uint2(0u, 0u);
    ByteAddressBuffer lights = gBindlessRawBuf[grid.srv];
    return lights.Load2(grid.cellsOffset + (uint(cell.y) * grid.side + uint(cell.x)) * 8u);
}

uint LocalLightIndex(LocalLightGridParams grid, uint index) {
    ByteAddressBuffer lights = gBindlessRawBuf[grid.srv];
    return lights.Load(grid.indicesOffset + index * 4u);
}

// 先頭32バイトで届かない光を飛ばした後、残りのデータを読む。
LocalLightData LoadLocalLight(LocalLightGridParams grid, uint base, float4 positionRange, float4 directionCosOuter) {
    ByteAddressBuffer lights = gBindlessRawBuf[grid.srv];
    float4 colorCosInner = asfloat(lights.Load4(base + 32u));
    float4 params = asfloat(lights.Load4(base + 48u));
    float4 halfU = asfloat(lights.Load4(base + 64u));
    float4 halfV = asfloat(lights.Load4(base + 80u));
    LocalLightData l;
    l.position = positionRange.xyz;
    l.range = params.z;
    l.direction = directionCosOuter.xyz;
    l.cosOuter = directionCosOuter.w;
    l.color = colorCosInner.rgb;
    l.cosInner = colorCosInner.w;
    l.minDistanceSq = params.x;
    l.halfU = halfU.xyz;
    l.halfV = halfV.xyz;
    l.uLength = halfU.w;
    l.vLength = halfV.w;
    l.area = params.y;
    l.sourceRadius = params.w;
    return l;
}

// wpos に届く光源を、番号の一覧の listIndex 番目から読む。判定用半径の外と、長方形の裏側は false(残りは読まない)。
bool LoadLocalLightReaching(LocalLightGridParams grid, uint listIndex, float3 wpos, out LocalLightData light) {
    ByteAddressBuffer lights = gBindlessRawBuf[grid.srv];
    uint base = LocalLightIndex(grid, listIndex) * kLocalLightStride;
    float4 positionRange = asfloat(lights.Load4(base));
    float3 offset = wpos - positionRange.xyz;
    light = (LocalLightData)0;
    [branch] if (dot(offset, offset) > positionRange.w * positionRange.w) return false;
    float4 directionCosOuter = asfloat(lights.Load4(base + 16u));
    // 長方形は円錐の余弦の欄が2。面の裏側は残りのデータを読まずに飛ばす。
    // 円錐の点の光源は、円錐の外(SpotLightAt の円錐の減衰が0になる向き)を同じく飛ばす。
    float cosToPixel = dot(offset, directionCosOuter.xyz) * rsqrt(max(dot(offset, offset), 1e-8));
    [branch] if (IsRectangleLight(directionCosOuter.w) ? cosToPixel <= 0.0 : cosToPixel <= directionCosOuter.w) return false;
    light = LoadLocalLight(grid, base, positionRange, directionCosOuter);
    return true;
}

// 届く距離の端で滑らかに0へ落とす窓(距離で急に切らない)。
float LocalLightWindow(float distanceSq, float range) {
    float ratio = distanceSq / max(range * range, 1e-8);
    float window = saturate(1.0 - ratio * ratio);
    return window * window;
}

// 円錐の点の光源が wpos を照らす向き(toLight。単位ベクトル)と光の色(強さ・距離の減衰・円錐の減衰を掛けた値)。
// 届かない画素は color=0 を返す。
void SpotLightAt(LocalLightData l, float3 wpos, out float3 toLight, out float3 color) {
    float3 offset = l.position - wpos;
    float distanceSq = dot(offset, offset);
    toLight = offset * rsqrt(max(distanceSq, 1e-8));
    // 円錐: 照らす向きから外側の角度で0、内側の角度から先は1。
    float spot = smoothstep(l.cosOuter, l.cosInner, dot(-toLight, l.direction));
    color = l.color * (LocalLightWindow(distanceSq, l.range) * spot / max(distanceSq, l.minDistanceSq));
}
)HLSL";

} // namespace rs::render
