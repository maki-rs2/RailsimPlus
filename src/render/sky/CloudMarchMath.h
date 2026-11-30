#pragma once

#include <array>
#include <functional>
#include <vector>

#include "CloudNoiseMath.h"
#include "CloudQuality.h"

namespace rs::render {
struct RenderTuning;
namespace cloud_march {

using Point = cloud_noise::Point;
using Color = std::array<double, 3>;
using SampleTexture = std::function<cloud_noise::Texel(cloud_noise::TextureKind, Point)>;
using SunLight = std::function<Color(Point)>;
// 空振りでは2歩ずつ進み、当たった区間を細かい歩幅で調べ直す。
inline constexpr unsigned kEmptyStride = 2;
inline constexpr double kStopTransmittance = 0.01;
// 1歩で光を吸いきると、画素の色が雲に入った1点だけで決まり、その点が歩幅ごとに飛んで等高線になる。
// 1歩ぶんの光学的厚さがこの値を超える歩は、細かい歩に分けて調べ直す(分ける数の上限つき)。
inline constexpr double kMaxStepOpticalDepth = 0.5;
inline constexpr unsigned kMaxSubsteps = 16;
// 雲の影マップの大きさと、1テクセルで太陽へ進む歩数。
inline constexpr unsigned kShadowMapSize = 512;
inline constexpr unsigned kShadowSteps = 16;
// 太陽がこの高度[度]より低いと、雲の影を弱める(影が極端に長く伸びるため)。
inline constexpr double kShadowFadeDeg = 5.0;
// 曇りで大気遠近の内側散乱を弱めるとき、視線に沿って雲の影を引く点の数。
inline constexpr unsigned kAerialShadowSamples = 4;
struct Params {
    double bottomKm;
    double topKm;
    double shapeScaleKm;
    double detailScaleKm;
    double weatherScaleKm;
    double density;
    double detailStrength;
    double curlStrength;
    std::array<std::array<double, 3>, 2> heightProfiles;
    unsigned maxSteps;
    unsigned sunSteps;
    unsigned scatteringOrders;
    double phaseForwardG;
    double phaseBackG;
    double phaseForwardWeight;
    std::array<double, 3> multiScatter;
    double powderStrength;
    double ambientOcclusion;
    double groundBounceSaturation;
    double maxMarchKm;
    double sunMaxMarchKm;
    double shadowMaxMarchKm;
    double shadowExtentKm;   // 影マップの中心から端までの幅
    double shadowStrength;
    std::array<double, 4> farBlend; // 寄せ始める距離・寄せる幅[km]・遠くの量・遠くの種類
    double coverage;           // 全体の量
    std::array<double, 3> farShape; // 粗い形の周期の倍率・混ぜ始める距離・混ぜる幅[km]
    // topKm は球殻の上端で、降水の最大値で baseTopKm から伸ばしてある。高さの形は場所ごとの上端で測る。
    double baseTopKm;
    std::array<double, 3> precipitation; // 量の下限・上端[km]・消散係数の倍率
    std::array<double, 3> precipitationProfile;
    Point cameraKm = {};       // 遠くの寄せの基準。フレームごとに入れる
};
struct Interval { double startKm = 0.0; double endKm = 0.0; };
struct Result {
    Color scatter = {};
    double transmittance = 1.0;
    double meanDistanceKm = 0.0;
};
struct TextureData {
    std::uint32_t width = 0, height = 0, depth = 0;
    std::vector<cloud_noise::Texel> texels;
    cloud_noise::Texel At(std::uint32_t x, std::uint32_t y, std::uint32_t z = 0) const;
    cloud_noise::Texel Sample(Point unit, bool wrap = true) const;
};
Color SunLightFromLut(Point positionKm, Point toSun, const TextureData& lut, double angularRadius,
                      double radianceScale);
Params MakeParams(const RenderTuning& tuning, CloudQuality quality);
double HeightKm(Point positionKm);
Interval ShellInterval(Point originKm, Point direction, const Params& params, bool rejectDownward = true);
double HeightProfile(double height, double type, const Params& params);
// 前後の HG を混ぜた位相関数。多重散乱の段ごとに異方性を multiScatter[2]^段 倍にする。
double Phase(double cosTheta, unsigned order, const Params& params);
double Density(Point positionKm, const Params& params, const SampleTexture& sample, bool detail);
// 雲を照らす環境光。上から来る光(拡散IBLの真上)と、下から来る光(真下。地面の照り返し)。
struct Ambient { Color above = {}; Color below = {}; };
// 点の環境光。上下それぞれ、密度×雲の上端・下端までの距離×params.ambientOcclusion の光学的厚さで弱めて平均する。
// 下から来る光は、輝度の灰色と元の色を params.groundBounceSaturation で混ぜて色を薄める。
Color AmbientAt(const Ambient& ambient, double heightKm, double density, const Params& params);
Result March(Point originKm, Point direction, Point toSun, const Ambient& ambient, const Params& params,
             const SampleTexture& sample, const SunLight& sunLight);
// 画面の外の方向も、描画と同じレイマーチで確認する。固定の4方向(真上・地平線すれすれ・太陽・真下)のあとに、
// 仰角の段 × 方位の環を並べる(雲の無い方向ばかりにならないように、空を広く拾う)。
inline constexpr std::size_t kFixedProbeCount = 4;
inline constexpr std::array<double, 5> kProbeRingElevationsDeg = {2.0, 5.0, 10.0, 20.0, 40.0};
inline constexpr std::size_t kProbeRingAzimuths = 8;
inline constexpr std::size_t kProbeCount = kFixedProbeCount + kProbeRingElevationsDeg.size() * kProbeRingAzimuths;
// 大気遠近の LUT の最大距離より遠い雲は、最大距離の値から一様な大気として延ばす(透過率を距離の比で累乗する)。
cloud_noise::Texel ExtendAerial(cloud_noise::Texel fog, double distanceKm, double maxDistanceKm);
// y=0 の平面の点 (xKm, zKm) から太陽へ向かって雲の層を抜ける透過率(雲の影)。
double ShadowTransmittance(double xKm, double zKm, Point toSun, const Params& params, const SampleTexture& sample);
// 影の確認に使う、カメラからの水平のずれ[km]。
inline constexpr std::array<std::array<double, 2>, 3> kShadowProbeOffsetsKm = {{{0.0, 0.0}, {2.0, 0.0}, {0.0, -3.0}}};
Point ProbeDirection(std::size_t index, Point toSun);

} // namespace cloud_march
} // namespace rs::render
