#pragma once

#include <algorithm>
#include <format>
#include <string>

#include "../pipeline/ShaderColor.h"
#include "AerialSamplingShader.h"
#include "AmbientLightShader.h"
#include "AtmosphereShader.h"
#include "CloudMarchMath.h"
#include "ExposureShader.h"
#include "SunColorShader.h"
#include "CloudTemporalShader.h"

namespace rs::render {
inline constexpr std::uint32_t kCloudProbeGroupSize = 8;
inline constexpr const char* kCloudMarchShader = R"HLSL(
cbuffer CloudConstants : register(b0) {
    float4 gCamera;  // w=全体の量
    float4 gRight;
    float4 gUp;
    float4 gForward; // w=空の放射輝度の倍率
    float4 gSun;     // w=拡散IBLの倍率
    float4 gLayer;   // 下端・上端[km]、消散係数[1/km]、細部の強さ
    float4 gNoise;   // 形・細部・天気の周期[km]、渦の強さ
    float4 gProfiles[2]; // [0].w=降水が無い場所の上端[km]、[1].w=雲の影マップができているか(0/1)
    uint4 gInputs;   // 形・細部・天気・渦
    uint4 gLighting; // 透過率・拡散IBL・露出・暗順応が有効か
    uint4 gMarch;    // 最大歩数・太陽への歩数・確認用UAV・大気遠近
    float4 gAerial;  // スライス数・タイル幅・最大距離[km]・有効か
    uint4 gTarget;   // 履歴の幅・高さ、今フレームに計算し直す位置の番号、合成で読む履歴のSRV
};
#define gAdaptation uint4(gLighting.zw, 0, 0)
SamplerState gWrap : register(s0);
SamplerState gClamp : register(s1);
)HLSL";

inline constexpr const char* kCloudMarchBodyShader = R"HLSL(
float CloudHeight(float3 p) {
    float delta = dot(p, p) + 2.0 * kBottomRadius * p.y;
    return delta / (sqrt(kBottomRadius * kBottomRadius + delta) + kBottomRadius);
}
float2 CloudSphere(float3 origin, float3 dir, float height) {
    float b = dot(origin, dir) + kBottomRadius * dir.y;
    float c = dot(origin.xz, origin.xz) + (origin.y - height) * (2.0 * kBottomRadius + origin.y + height);
    float discriminant = b * b - c;
    if (discriminant < 0.0) return 0.0;
    return -b + float2(-1.0, 1.0) * sqrt(discriminant);
}
float2 CloudShell(float3 origin, float3 dir) {
    float2 outer = CloudSphere(origin, dir, gLayer.y);
    if (outer.y <= 0.0) return 0.0;
    float2 inner = CloudSphere(origin, dir, gLayer.x);
    float start = max(outer.x, 0.0);
    float end = outer.y;
    if (inner.y > start && inner.x <= start) start = inner.y;
    else if (inner.x > start) end = min(end, inner.x);
    if (end <= start) return 0.0;
    return float2(start, end);
}
float CloudProfileRow(float3 p, float height) {
    return smoothstep(p.x, p.y, height) * (1.0 - smoothstep(p.y, p.z, height));
}
float CloudProfile(float height, float type) {
    return lerp(CloudProfileRow(gProfiles[0].xyz, height), CloudProfileRow(gProfiles[1].xyz, height), saturate(type));
}
float CloudDensity(float3 p, bool detail) {
    float heightKm = CloudHeight(p);
    float shellHeight = (heightKm - gLayer.x) / (gLayer.y - gLayer.x);
    if (shellHeight <= 0.0 || shellHeight >= 1.0) return 0.0;
    Texture2D<float4> weatherTexture = gBindlessTex2D[gInputs.z];
    float3 weather = weatherTexture.SampleLevel(gWrap, p.xz / gNoise.z, 0).rgb;
    // 遠くの雲を、量を少し上げて積雲の側へ寄せる。量0の空には出さない。
    float horizontalKm = length(p.xz - gCamera.xz);
    float farAmount = smoothstep(kCloudFar.x, kCloudFar.x + kCloudFar.y, horizontalKm);
    weather.x = lerp(weather.x, max(weather.x, kCloudFar.z), farAmount * saturate(gCamera.w / kCloudFar.z));
    weather.y = lerp(weather.y, kCloudFar.w, farAmount);
    // 降水の多い場所は、量を持ち上げ、上端を伸ばし、積乱雲の高さの形へ寄せて濃くする。
    float rain = weather.z;
    weather.x = lerp(weather.x, max(weather.x, kCloudPrecipitation.x), rain);
    if (weather.x <= 0.0) return 0.0;
    float height = (heightKm - gLayer.x) / (lerp(gProfiles[0].w, kCloudPrecipitation.y, rain) - gLayer.x);
    if (height >= 1.0) return 0.0;
    Texture3D<float4> shapeTexture = gBindlessTex3D[gInputs.x];
    float4 shape = shapeTexture.SampleLevel(gWrap, p / gNoise.x, 0);
    // 遠くは粗い周期の形へ混ぜる。周期を距離で連続に変えると、カメラの移動で模様がうねるので2つを混ぜる。
    float coarse = smoothstep(kCloudFarShape.y, kCloudFarShape.y + kCloudFarShape.z, horizontalKm);
    if (coarse > 0.0)
        shape = lerp(shape, shapeTexture.SampleLevel(gWrap, p / (gNoise.x * kCloudFarShape.x), 0), coarse);
    float low = -(1.0 - dot(shape.gba, kCloudFbmWeights));
    float base = saturate((shape.r - low) / (1.0 - low)) *
                 lerp(CloudProfile(height, weather.y), CloudProfileRow(kCloudPrecipitationProfile, height), rain);
    base = saturate((base - (1.0 - weather.x)) / weather.x) * weather.x;
    if (detail && base > 0.0) {
        Texture2D<float4> curlTexture = gBindlessTex2D[gInputs.w];
        float2 curl = curlTexture.SampleLevel(gWrap, p.xz / gNoise.y, 0).rg * 2.0 - 1.0;
        float3 coord = p / gNoise.y;
        coord.xz += curl * gNoise.w;
        Texture3D<float4> detailTexture = gBindlessTex3D[gInputs.y];
        float erosion = 1.0 - dot(detailTexture.SampleLevel(gWrap, coord, 0).rgb, kCloudFbmWeights);
        base = max(0.0, base - erosion * gLayer.w * (1.0 - base));
    }
    return base * gLayer.z * lerp(1.0, kCloudPrecipitation.z, rain);
}
float CloudSunOpticalDepth(float3 p) {
    float stepKm = min(CloudShell(p, gSun.xyz).y, kCloudSunMaxMarchKm) / float(gMarch.y);
    float opticalDepth = 0.0;
    for (uint i = 0; i < gMarch.y; ++i)
        opticalDepth += CloudDensity(p + gSun.xyz * ((float(i) + 0.5) * stepKm), true) * stepKm;
    return opticalDepth;
}
// y=0 の平面の点 xzKm から太陽へ向かって雲の層を抜ける透過率(雲の影)。
float CloudShadowTransmittance(float2 xzKm) {
    if (gSun.y <= 0.0) return 1.0;
    float3 ground = float3(xzKm.x, 0.0, xzKm.y);
    float2 shell = CloudShell(ground, gSun.xyz);
    if (shell.y <= shell.x) return 1.0;
    float stepKm = min(shell.y - shell.x, kCloudShadowMaxMarchKm) / float(kCloudShadowSteps);
    float opticalDepth = 0.0;
    for (uint i = 0; i < kCloudShadowSteps; ++i)
        opticalDepth += CloudDensity(ground + gSun.xyz * (shell.x + (float(i) + 0.5) * stepKm), true) * stepKm;
    return exp(-opticalDepth);
}
float CloudHenyeyGreenstein(float cosTheta, float g) {
    float denominator = 1.0 + g * g - 2.0 * g * cosTheta;
    return (1.0 - g * g) / (4.0 * kPi * denominator * sqrt(denominator));
}
// 多重散乱の段ごとの、散乱の重み×位相(x)と消散の倍率(y)。視線の向きで決まるので、1本の視線で1回だけ求める。
void CloudScatterOrders(float cosTheta, out float2 orders[kCloudScatterOrders]) {
    [unroll] for (uint i = 0; i < kCloudScatterOrders; ++i) {
        float anisotropy = pow(kCloudMultiScatter.z, float(i));
        float phase = lerp(CloudHenyeyGreenstein(cosTheta, kCloudPhase.y * anisotropy),
                           CloudHenyeyGreenstein(cosTheta, kCloudPhase.x * anisotropy), kCloudPhase.z);
        orders[i] = float2(pow(kCloudMultiScatter.x, float(i)) * phase, pow(kCloudMultiScatter.y, float(i)));
    }
}
// 雲を照らす環境光。direction=(0,1,0) で上から来る光、(0,-1,0) で下から来る光(地面の照り返し)。
float3 CloudAmbient(float3 direction) {
    TextureCube<float4> diffuseCube = gBindlessTexCube[gLighting.y];
    return StandardSkyAmbientLightFrom(diffuseCube, gClamp, direction, gSun.w, IblExposureCorrection());
}
// 点の環境光。上下それぞれ、密度×雲の上端・下端までの距離の光学的厚さで弱めて平均する。
// 下から来る光は、輝度の灰色と元の色を kCloudGroundBounceSaturation で混ぜて色を薄める。
float3 CloudAmbientAt(float3 above, float3 below, float3 p, float density) {
    float heightKm = CloudHeight(p);
    float occlusion = kCloudAmbientOcclusion * density;
    float3 bounce = lerp(dot(below, kCloudLuminanceWeights).xxx, below, kCloudGroundBounceSaturation);
    return 0.5 * (above * exp(-occlusion * max(gLayer.y - heightKm, 0.0)) +
                  bounce * exp(-occlusion * max(heightKm - gLayer.x, 0.0)));
}
float3 CloudSunLight(float3 p) {
    Texture2D<float4> transmittance = gBindlessTex2D[gLighting.x];
    float3 radial = p + float3(0.0, kBottomRadius, 0.0);
    float radius = length(radial);
    return kSunIrradiance * SunLightFromTransmittance(transmittance, gClamp, radius,
        dot(radial / radius, gSun.xyz)) * AdaptationGainFromTexture();
}
struct CloudResult { float3 scatter; float transmittance; float meanDistance; };
CloudResult CloudMarch(float3 dir) {
    CloudResult result = {float3(0.0, 0.0, 0.0), 1.0, 0.0};
    if (dir.y < 0.0 || gMarch.x == 0) return result;
    float2 interval = CloudShell(gCamera.xyz, dir);
    if (interval.y <= interval.x) return result;
    interval.y = min(interval.y, interval.x + kCloudMaxMarchKm);
    float stepKm = (interval.y - interval.x) / float(gMarch.x);
    float weightedDistance = 0.0;
    float weightSum = 0.0;
    float3 ambientAbove = CloudAmbient(float3(0.0, 1.0, 0.0));
    float3 ambientBelow = CloudAmbient(float3(0.0, -1.0, 0.0));
    float cosTheta = dot(dir, gSun.xyz);
    float2 orders[kCloudScatterOrders];
    CloudScatterOrders(cosTheta, orders);
    // 太陽と反対を向くほど暗い縁を強く出す(太陽の側は縁が透けて白く見える)。
    float powderAmount = saturate(0.5 - 0.5 * cosTheta);
    uint i = 0;
    [loop] while (i < gMarch.x) {
        uint stride = min(kCloudEmptyStride, gMarch.x - i);
        float distance = interval.x + (float(i) + float(stride) * 0.5) * stepKm;
        if (CloudDensity(gCamera.xyz + dir * distance, false) <= 0.0) {
            i += stride;
            continue;
        }
        for (uint j = 0; j < stride; ++j) {
            float coarse = CloudDensity(gCamera.xyz + dir * (interval.x + (float(i + j) + 0.5) * stepKm), true);
            if (coarse <= 0.0) continue;
            uint substeps = clamp(uint(ceil(coarse * stepKm / kCloudMaxStepOpticalDepth)), 1u, kCloudMaxSubsteps);
            float subKm = stepKm / float(substeps);
            for (uint k = 0; k < substeps; ++k) {
                distance = interval.x + (float(i + j) + (float(k) + 0.5) / float(substeps)) * stepKm;
                float3 p = gCamera.xyz + dir * distance;
                float density = substeps == 1u ? coarse : CloudDensity(p, true);
                if (density <= 0.0) continue;
                float transmission = exp(-density * subKm);
                // 密度×光×(1-exp(-密度×歩幅))/密度で、密度が約分される。
                float weight = result.transmittance * (1.0 - transmission);
                float opticalDepth = CloudSunOpticalDepth(p);
                float sunScale = 0.0;
                [unroll] for (uint order = 0; order < kCloudScatterOrders; ++order)
                    sunScale += orders[order].x * exp(-orders[order].y * opticalDepth);
                sunScale *= lerp(1.0, 1.0 - exp(-kCloudPowderStrength * density), powderAmount);
                result.scatter += weight * (CloudSunLight(p) * sunScale + CloudAmbientAt(ambientAbove, ambientBelow, p, density));
                weightedDistance += weight * distance;
                weightSum += weight;
                result.transmittance *= transmission;
                if (result.transmittance < kCloudStopTransmittance) break;
            }
            if (result.transmittance < kCloudStopTransmittance) break;
        }
        if (result.transmittance < kCloudStopTransmittance) break;
        i += stride;
    }
    if (weightSum > 0.0) result.meanDistance = weightedDistance / weightSum;
    return result;
}
float2 CloudScreenUnit(float3 dir) {
    float forward = dot(dir, gForward.xyz);
    float2 unit = 0.5;
    if (forward > 1e-3) unit = saturate(float2(dot(dir, gRight.xyz) / (forward * gRight.w),
        -dot(dir, gUp.xyz) / (forward * gUp.w)) * 0.5 + 0.5);
    return unit;
}
// 視線に沿った雲の層の下の空気が、雲の影に入っていない割合の平均(1=日なた)。曇ると大気遠近の内側散乱を弱める。
// 影マップの中心は、CloudPass::RecordShadow と同じくカメラを幅の半分の升目へ丸めた位置。
float CloudAerialShadow(float3 dir) {
    if (gProfiles[1].w <= 0.0 || gSun.y <= 0.0) return 1.0;
    float cell = kCloudShadowHalfKm * 0.5;
    float2 center = round(gCamera.xz / cell) * cell;
    float strength = kCloudShadowStrength * saturate(gSun.y / sin(radians(kCloudShadowFadeDeg)));
    // 見るのは、雲の層の下端(上向き)か地面(下向き)までの空気と、影マップの幅まで
    // (層や地面を突き抜けた先の遠くの影を拾うと、視線ごとにばらついて筋になる)。
    float horizontal = max(length(dir.xz), 1e-3);
    float lengthKm = kCloudShadowHalfKm / horizontal;
    if (dir.y > 0.0) lengthKm = min(lengthKm, max(gLayer.x - gCamera.y, 0.0) / dir.y);
    else if (dir.y < 0.0) lengthKm = min(lengthKm, max(gCamera.y, 0.0) / -dir.y);
    Texture2D<float> map = gBindlessTex2DR[kCloudShadowSrv];
    float sum = 0.0;
    [unroll] for (uint i = 0; i < kCloudAerialShadowSamples; ++i) {
        float t = (float(i) + 0.5) / float(kCloudAerialShadowSamples) * lengthKm;
        float3 p = gCamera.xyz + dir * t;
        p.y = min(p.y, gLayer.x);
        float2 xz = p.xz - gSun.xz / max(gSun.y, 0.05) * p.y;
        float2 local = clamp((xz - center) / kCloudShadowHalfKm, -1.0, 1.0);
        sum += lerp(1.0, map.SampleLevel(gClamp, local * 0.5 + 0.5, 0), strength);
    }
    return sum / float(kCloudAerialShadowSamples);
}
// aerialShadow: 大気遠近の内側散乱に掛ける雲の影(画面の描画は CloudAerialShadow、CPU と比べる経路は1)。
float4 CloudComposite(CloudResult result, float3 dir, float aerialShadow) {
    if (gAerial.w > 0.0 && result.meanDistance > 0.0) {
        Texture2D<float4> aerial = gBindlessTex2D[gMarch.w];
        float4 fog = SampleAerialPerspective(aerial, gClamp, CloudScreenUnit(dir), min(result.meanDistance, gAerial.z),
                                             gAerial.x, gAerial.y, gAerial.z);
        // LUT の最大距離より遠い雲は、最大距離の値から一様な大気として延ばす。
        if (result.meanDistance > gAerial.z) {
            float transmittance = pow(max(fog.a, 1e-6), result.meanDistance / gAerial.z);
            fog.rgb *= (1.0 - transmittance) / max(1.0 - fog.a, 1e-4);
            fog.a = transmittance;
        }
        result.scatter = result.scatter * fog.a + fog.rgb * aerialShadow * (1.0 - result.transmittance) *
                         gForward.w * AdaptationGainFromTexture();
        // 雲の影に入った空気は、太陽のかわりに空の光(拡散IBL)に照らされる(メッシュの大気遠近と同じ扱い)。
        if (aerialShadow < 1.0)
            result.scatter += (1.0 - aerialShadow) * (1.0 - fog.a) * (1.0 - result.transmittance) *
                              CloudAmbient(float3(0.0, 1.0, 0.0));
    }
    return float4(result.scatter, result.transmittance);
}
struct VSOut { float4 position : SV_POSITION; float2 ndc : TEXCOORD0; };
VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.ndc = uv * 2.0 - 1.0;
    o.position = float4(o.ndc, 0.0, 1.0);
    return o;
}
float3 CloudProbe(uint index) {
    float3 directions[kCloudFixedProbeCount] = {float3(0, 1, 0), float3(0, 0.01, 1), gSun.xyz, float3(0, -1, 0)};
    if (index < kCloudFixedProbeCount) return normalize(directions[index]);
    uint ring = index - kCloudFixedProbeCount;
    float elevation = kCloudProbeElevationsDeg[ring / kCloudProbeAzimuths] * (kPi / 180.0);
    float azimuth = float(ring % kCloudProbeAzimuths) * (2.0 * kPi / float(kCloudProbeAzimuths));
    return float3(cos(elevation) * sin(azimuth), sin(elevation), cos(elevation) * cos(azimuth));
}
// 上段は太陽のLUT、中段は大気遠近のLUT、末尾に方向ごとの結果と環境光を並べる。
[numthreads(CLOUD_PROBE_GROUP_SIZE, CLOUD_PROBE_GROUP_SIZE, 1)]
void CSProbe(uint3 id : SV_DispatchThreadID) {
    uint apWidth = uint(gAerial.x * gAerial.y);
    uint apHeight = uint(gAerial.y);
    uint dataRow = uint(kTransmittanceSize.y) + apHeight;
    RWTexture2D<float4> output = gBindlessRwTex2D[gMarch.z];
    uint width, height;
    output.GetDimensions(width, height);
    if (any(id.xy >= uint2(width, height))) return;
    float4 value = 0.0;
    if (id.y < uint(kTransmittanceSize.y) && id.x < uint(kTransmittanceSize.x)) {
        Texture2D<float4> lut = gBindlessTex2D[gLighting.x];
        value = lut.Load(int3(id.xy, 0));
    } else if (gAerial.w > 0.0 && id.y >= uint(kTransmittanceSize.y) && id.y < dataRow && id.x < apWidth) {
        Texture2D<float4> lut = gBindlessTex2D[gMarch.w];
        value = lut.Load(int3(id.x, id.y - uint(kTransmittanceSize.y), 0));
    } else if (id.y == dataRow && id.x < kCloudProbeCount) {
        float3 dir = CloudProbe(id.x);
        value = CloudComposite(CloudMarch(dir), dir, 1.0);
    } else if (id.y == dataRow + 1 && id.x == 0) {
        value = float4(CloudAmbient(float3(0.0, 1.0, 0.0)), AdaptationGainFromTexture());
    } else if (id.y == dataRow + 1 && id.x == 1) {
        value = float4(CloudAmbient(float3(0.0, -1.0, 0.0)), 0.0);
    } else if (id.y == dataRow + 2 && id.x < kCloudShadowProbeCount) {
        value = float4(CloudShadowTransmittance(gCamera.xz + kCloudShadowProbeOffsetsKm[id.x]), 0.0, 0.0, 0.0);
    }
    output[id.xy] = value;
}
)HLSL";

inline std::string ProbeElevationList() {
    std::string list;
    for (double elevation : cloud_march::kProbeRingElevationsDeg) list += std::format("{}{}", list.empty() ? "" : ", ", elevation);
    return list;
}

// 調整値と品質の段数は、根の定数に入りきらないので文字列で埋め込む。品質の切り替えでパイプラインを作り直す。
inline std::string CloudLightingConstants(const cloud_march::Params& params) {
    const std::array<double, 3>& m = params.multiScatter;
    return std::format(
        "static const uint kCloudScatterOrders = {};\nstatic const float3 kCloudPhase = float3({}, {}, {});\n"
        "static const float3 kCloudMultiScatter = float3({}, {}, {});\nstatic const float kCloudPowderStrength = {};\n"
        "static const float kCloudAmbientOcclusion = {};\nstatic const float kCloudGroundBounceSaturation = {};\n"
        "static const float3 kCloudLuminanceWeights = float3({}, {}, {});\n"
        "static const float kCloudMaxMarchKm = {};\nstatic const float kCloudSunMaxMarchKm = {};\nstatic const float4 kCloudFar = float4({}, {}, {}, {});\n"
        "static const float3 kCloudPrecipitation = float3({}, {}, {});\n"
        "static const float3 kCloudPrecipitationProfile = float3({}, {}, {});\n"
        "static const float3 kCloudFarShape = float3({}, {}, {});\n",
        std::max(params.scatteringOrders, 1u), params.phaseForwardG, params.phaseBackG, params.phaseForwardWeight,
        m[0], m[1], m[2], params.powderStrength, params.ambientOcclusion, params.groundBounceSaturation,
        kRec709LuminanceWeights<double>[0], kRec709LuminanceWeights<double>[1], kRec709LuminanceWeights<double>[2],
        params.maxMarchKm, params.sunMaxMarchKm, params.farBlend[0], params.farBlend[1], params.farBlend[2],
        params.farBlend[3], params.precipitation[0], params.precipitation[1], params.precipitation[2],
        params.precipitationProfile[0], params.precipitationProfile[1], params.precipitationProfile[2],
        params.farShape[0], params.farShape[1], params.farShape[2]);
}

// 雲の影マップを作る歩数・長さと、CPU と比べる点(カメラからの水平のずれ)。
inline std::string CloudShadowConstants(const cloud_march::Params& params, std::uint32_t shadowSrv) {
    std::string offsets;
    for (const std::array<double, 2>& offset : cloud_march::kShadowProbeOffsetsKm)
        offsets += std::format("{}float2({}, {})", offsets.empty() ? "" : ", ", offset[0], offset[1]);
    return std::format("static const uint kCloudShadowSteps = {};\nstatic const float kCloudShadowMaxMarchKm = {};\n"
                       "static const uint kCloudShadowProbeCount = {};\n"
                       "static const float2 kCloudShadowProbeOffsetsKm[{}] = {{{}}};\n"
                       "static const uint kCloudShadowSrv = {};\nstatic const float kCloudShadowHalfKm = {};\n"
                       "static const float kCloudShadowStrength = {};\nstatic const float kCloudShadowFadeDeg = {};\n"
                       "static const uint kCloudAerialShadowSamples = {};\n",
                       cloud_march::kShadowSteps, params.shadowMaxMarchKm, cloud_march::kShadowProbeOffsetsKm.size(),
                       cloud_march::kShadowProbeOffsetsKm.size(), offsets, shadowSrv, params.shadowExtentKm,
                       params.shadowStrength, cloud_march::kShadowFadeDeg, cloud_march::kAerialShadowSamples);
}

inline std::string BuildCloudMarchShader(const cloud_march::Params& params, std::uint32_t shadowSrv) {
    const std::array<double, 3>& weights = cloud_noise::kWorleyWeights;
    const std::string constants = std::format(
        "static const uint kCloudEmptyStride = {};\nstatic const float kCloudStopTransmittance = {};\n"
        "static const float kCloudMaxStepOpticalDepth = {};\nstatic const uint kCloudMaxSubsteps = {};\n"
        "static const float3 kCloudFbmWeights = float3({}, {}, {});\n"
        "static const uint kCloudProbeCount = {};\nstatic const uint kCloudFixedProbeCount = {};\n"
        "static const uint kCloudProbeAzimuths = {};\nstatic const float kCloudProbeElevationsDeg[{}] = {{{}}};\n"
        "#define CLOUD_PROBE_GROUP_SIZE {}\n",
        cloud_march::kEmptyStride, cloud_march::kStopTransmittance, cloud_march::kMaxStepOpticalDepth,
        cloud_march::kMaxSubsteps, weights[0], weights[1], weights[2],
        cloud_march::kProbeCount, cloud_march::kFixedProbeCount, cloud_march::kProbeRingAzimuths,
        cloud_march::kProbeRingElevationsDeg.size(), ProbeElevationList(), kCloudProbeGroupSize);
    return BuildAtmosphereConstantsShader() + constants + CloudLightingConstants(params) + CloudShadowConstants(params, shadowSrv) + CloudTemporalDefines() + kTransmittanceUvShader + kSunColorShader +
           kCloudMarchShader + kExposureShader + kAmbientLightShader + kAerialSamplingShader + kCloudMarchBodyShader +
           kCloudSparseOrderShader + kCloudTemporalMarchShader;
}
} // namespace rs::render
