#include "CloudMarchMath.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "AtmosphereParams.h"
#include "../pipeline/ShaderColor.h"
#include "../resource/RenderTuning.h"

namespace rs::render::cloud_march {
namespace {
double Dot(Point a, Point b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point Along(Point origin, Point direction, double distance) {
    for (std::size_t i = 0; i < origin.size(); ++i) origin[i] += direction[i] * distance;
    return origin;
}
double Saturate(double value) { return std::clamp(value, 0.0, 1.0); }
double Smooth(double a, double b, double x) {
    const double t = Saturate((x - a) / (b - a));
    return t * t * (3.0 - 2.0 * t);
}
Interval Sphere(Point origin, Point direction, double height) {
    const double radius = atmosphere::kBottomRadiusKm;
    const double b = Dot(origin, direction) + radius * direction[1];
    const double c = origin[0] * origin[0] + origin[2] * origin[2] +
                     (origin[1] - height) * (2.0 * radius + origin[1] + height);
    const double discriminant = b * b - c;
    if (discriminant < 0.0) return {};
    const double root = std::sqrt(discriminant);
    return {-b - root, -b + root};
}
double Fbm(const cloud_noise::Texel& value, std::size_t first) {
    double sum = 0.0;
    for (std::size_t i = 0; i < cloud_noise::kWorleyWeights.size(); ++i)
        sum += value[first + i] * cloud_noise::kWorleyWeights[i];
    return sum;
}
double HenyeyGreenstein(double cosTheta, double g) {
    const double denominator = 1.0 + g * g - 2.0 * g * cosTheta;
    return (1.0 - g * g) / (4.0 * std::numbers::pi * denominator * std::sqrt(denominator));
}
double SunOpticalDepth(Point position, Point toSun, const Params& params, const SampleTexture& sample) {
    const Interval interval = ShellInterval(position, toSun, params, false);
    const double step = std::min(interval.endKm, params.sunMaxMarchKm) / params.sunSteps;
    double opticalDepth = 0.0;
    for (unsigned i = 0; i < params.sunSteps; ++i)
        opticalDepth += Density(Along(position, toSun, (i + 0.5) * step), params, sample, true) * step;
    return opticalDepth;
}
double ProfileRow(const std::array<double, 3>& p, double height) {
    return Smooth(p[0], p[1], height) * (1.0 - Smooth(p[1], p[2], height));
}
} // namespace

Params MakeParams(const RenderTuning& tuning, CloudQuality quality) {
    const CloudQualitySpec& spec = CloudSpecOf(quality);
    const double topKm = std::lerp(tuning.cloudTopKm, tuning.cloudPrecipitationTopKm,
                                   cloud_noise::MaxPrecipitation(tuning.cloudPrecipitation));
    return {tuning.cloudBottomKm, topKm, tuning.cloudShapeScaleKm, tuning.cloudDetailScaleKm,
            tuning.cloudWeatherScaleKm, tuning.cloudDensity, tuning.cloudDetailStrength, tuning.cloudCurlStrength,
            tuning.cloudHeightProfiles, spec.maxSteps, spec.sunSteps, spec.scatteringOrders, tuning.cloudPhaseForwardG,
            tuning.cloudPhaseBackG, tuning.cloudPhaseForwardWeight, tuning.cloudMultiScatter, tuning.cloudPowderStrength, tuning.cloudAmbientOcclusion,
            tuning.cloudGroundBounceSaturation,
            tuning.cloudMaxMarchKm, tuning.cloudSunMaxMarchKm, tuning.cloudShadowMaxMarchKm,
            tuning.cloudShadowExtentKm, tuning.cloudShadowStrength,
            {tuning.cloudFarStartKm, tuning.cloudFarBlendKm, tuning.cloudFarCoverage, tuning.cloudFarType},
            cloud_noise::CoverageWithPrecipitation(tuning.cloudCoverage, tuning.cloudPrecipitation,
                                                   tuning.cloudPrecipitationOvercast, tuning.cloudPrecipitationOvercastAt),
            {tuning.cloudFarShapeScale, tuning.cloudFarShapeStartKm, tuning.cloudFarShapeBlendKm}, tuning.cloudTopKm,
            {tuning.cloudPrecipitationCoverage, tuning.cloudPrecipitationTopKm, tuning.cloudPrecipitationDensityScale},
            tuning.cloudPrecipitationProfile};
}

double Phase(double cosTheta, unsigned order, const Params& params) {
    const double anisotropy = std::pow(params.multiScatter[2], order);
    return std::lerp(HenyeyGreenstein(cosTheta, params.phaseBackG * anisotropy),
                     HenyeyGreenstein(cosTheta, params.phaseForwardG * anisotropy), params.phaseForwardWeight);
}

double HeightKm(Point positionKm) {
    const double radius = atmosphere::kBottomRadiusKm;
    const double delta = Dot(positionKm, positionKm) + 2.0 * radius * positionKm[1];
    return delta / (std::sqrt(radius * radius + delta) + radius);
}

Interval ShellInterval(Point originKm, Point direction, const Params& params, bool rejectDownward) {
    if (rejectDownward && direction[1] < 0.0) return {};
    const Interval outer = Sphere(originKm, direction, params.topKm);
    if (outer.endKm <= 0.0) return {};
    const Interval inner = Sphere(originKm, direction, params.bottomKm);
    double start = std::max(outer.startKm, 0.0);
    double end = outer.endKm;
    if (inner.endKm > start && inner.startKm <= start) start = inner.endKm;
    else if (inner.startKm > start) end = std::min(end, inner.startKm);
    if (end <= start) return {};
    return {start, end};
}

double HeightProfile(double height, double type, const Params& params) {
    if (height <= 0.0 || height >= 1.0) return 0.0;
    std::array<double, 2> profiles = {};
    for (std::size_t i = 0; i < profiles.size(); ++i) profiles[i] = ProfileRow(params.heightProfiles[i], height);
    return std::lerp(profiles[0], profiles[1], Saturate(type));
}

double Density(Point positionKm, const Params& params, const SampleTexture& sample, bool detail) {
    const double height = (HeightKm(positionKm) - params.bottomKm) / (params.topKm - params.bottomKm);
    if (height <= 0.0 || height >= 1.0) return 0.0;
    cloud_noise::Texel weather = sample(cloud_noise::TextureKind::Weather,
        {positionKm[0] / params.weatherScaleKm, positionKm[2] / params.weatherScaleKm, 0.0});
    const double dx = positionKm[0] - params.cameraKm[0], dz = positionKm[2] - params.cameraKm[2];
    const double horizontalKm = std::sqrt(dx * dx + dz * dz);
    const double farAmount = Smooth(params.farBlend[0], params.farBlend[0] + params.farBlend[1], horizontalKm);
    weather[0] = std::lerp(weather[0], std::max(weather[0], params.farBlend[2]), farAmount * Saturate(params.coverage / params.farBlend[2]));
    weather[1] = std::lerp(weather[1], params.farBlend[3], farAmount);
    const double rain = weather[2];
    weather[0] = std::lerp(weather[0], std::max(weather[0], params.precipitation[0]), rain);
    if (weather[0] <= 0.0) return 0.0;
    const double localTopKm = std::lerp(params.baseTopKm, params.precipitation[1], rain);
    const double localHeight = (HeightKm(positionKm) - params.bottomKm) / (localTopKm - params.bottomKm);
    if (localHeight >= 1.0) return 0.0;
    Point shapePoint = positionKm;
    for (double& component : shapePoint) component /= params.shapeScaleKm;
    cloud_noise::Texel shape = sample(cloud_noise::TextureKind::Shape, shapePoint);
    const double coarse = Smooth(params.farShape[1], params.farShape[1] + params.farShape[2], horizontalKm);
    if (coarse > 0.0) {
        for (double& component : shapePoint) component /= params.farShape[0];
        const cloud_noise::Texel coarseShape = sample(cloud_noise::TextureKind::Shape, shapePoint);
        for (std::size_t c = 0; c < shape.size(); ++c) shape[c] = std::lerp(shape[c], coarseShape[c], coarse);
    }
    const double low = -(1.0 - Fbm(shape, 1));
    double base = Saturate((shape[0] - low) / (1.0 - low));
    base *= std::lerp(HeightProfile(localHeight, weather[1], params), ProfileRow(params.precipitationProfile, localHeight), rain);
    base = Saturate((base - (1.0 - weather[0])) / weather[0]) * weather[0];
    if (detail && base > 0.0) {
        const cloud_noise::Texel curl = sample(cloud_noise::TextureKind::Curl,
            {positionKm[0] / params.detailScaleKm, positionKm[2] / params.detailScaleKm, 0.0});
        Point point = positionKm;
        for (double& component : point) component /= params.detailScaleKm;
        point[0] += (curl[0] * 2.0 - 1.0) * params.curlStrength;
        point[2] += (curl[1] * 2.0 - 1.0) * params.curlStrength;
        base = std::max(0.0, base - (1.0 - Fbm(sample(cloud_noise::TextureKind::Detail, point), 0)) *
                                           params.detailStrength * (1.0 - base));
    }
    return base * params.density * std::lerp(1.0, params.precipitation[2], rain);
}

Color AmbientAt(const Ambient& ambient, double heightKm, double density, const Params& params) {
    const double occlusion = params.ambientOcclusion * density;
    const double above = std::exp(-occlusion * std::max(params.topKm - heightKm, 0.0));
    const double below = std::exp(-occlusion * std::max(heightKm - params.bottomKm, 0.0));
    const std::array<double, 3>& weights = kRec709LuminanceWeights<double>;
    const double luminance = ambient.below[0] * weights[0] + ambient.below[1] * weights[1] + ambient.below[2] * weights[2];
    Color result = {};
    for (std::size_t c = 0; c < result.size(); ++c) {
        const double bounce = std::lerp(luminance, ambient.below[c], params.groundBounceSaturation);
        result[c] = 0.5 * (ambient.above[c] * above + bounce * below);
    }
    return result;
}

Result March(Point originKm, Point direction, Point toSun, const Ambient& ambient, const Params& params,
             const SampleTexture& sample, const SunLight& sunLight) {
    Result result;
    Interval interval = ShellInterval(originKm, direction, params);
    interval.endKm = std::min(interval.endKm, interval.startKm + params.maxMarchKm);
    if (params.maxSteps == 0 || interval.endKm <= interval.startKm) return result;
    const double step = (interval.endKm - interval.startKm) / params.maxSteps;
    double weightedDistance = 0.0, weightSum = 0.0;
    const double cosTheta = Dot(direction, toSun);
    // 太陽と反対を向くほど暗い縁を強く出す(太陽の側は縁が透けて白く見える)。
    const double powderAmount = Saturate(0.5 - 0.5 * cosTheta);
    unsigned i = 0;
    while (i < params.maxSteps) {
        const unsigned stride = std::min(kEmptyStride, params.maxSteps - i);
        const double coarseDistance = interval.startKm + (i + stride * 0.5) * step;
        if (Density(Along(originKm, direction, coarseDistance), params, sample, false) <= 0.0) {
            i += stride;
            continue;
        }
        for (unsigned j = 0; j < stride; ++j) {
            const double coarse = Density(Along(originKm, direction, interval.startKm + (i + j + 0.5) * step),
                                          params, sample, true);
            if (coarse <= 0.0) continue;
            const unsigned substeps = std::clamp(
                static_cast<unsigned>(std::ceil(coarse * step / kMaxStepOpticalDepth)), 1u, kMaxSubsteps);
            const double subStep = step / substeps;
            for (unsigned k = 0; k < substeps; ++k) {
                const double distance = interval.startKm + (i + j + (k + 0.5) / substeps) * step;
                const Point position = Along(originKm, direction, distance);
                const double density = substeps == 1 ? coarse : Density(position, params, sample, true);
                if (density <= 0.0) continue;
                const double transmission = std::exp(-density * subStep);
                const double weight = result.transmittance * (1.0 - transmission);
                const double opticalDepth = SunOpticalDepth(position, toSun, params, sample);
                double sunScale = 0.0;
                for (unsigned order = 0; order < params.scatteringOrders; ++order)
                    sunScale += std::pow(params.multiScatter[0], order) *
                                std::exp(-std::pow(params.multiScatter[1], order) * opticalDepth) * Phase(cosTheta, order, params);
                sunScale *= std::lerp(1.0, 1.0 - std::exp(-params.powderStrength * density), powderAmount);
                const Color sun = sunLight(position);
                const Color light = AmbientAt(ambient, HeightKm(position), density, params);
                for (std::size_t c = 0; c < result.scatter.size(); ++c)
                    result.scatter[c] += weight * (sun[c] * sunScale + light[c]);
                weightedDistance += weight * distance;
                weightSum += weight;
                result.transmittance *= transmission;
                if (result.transmittance < kStopTransmittance) break;
            }
            if (result.transmittance < kStopTransmittance) break;
        }
        if (result.transmittance < kStopTransmittance) break;
        i += stride;
    }
    if (weightSum > 0.0) result.meanDistanceKm = weightedDistance / weightSum;
    return result;
}

cloud_noise::Texel ExtendAerial(cloud_noise::Texel fog, double distanceKm, double maxDistanceKm) {
    if (distanceKm <= maxDistanceKm || maxDistanceKm <= 0.0) return fog;
    const double transmittance = std::pow(std::max(fog[3], 1e-6), distanceKm / maxDistanceKm);
    const double scale = (1.0 - transmittance) / std::max(1.0 - fog[3], 1e-4);
    for (std::size_t c = 0; c < 3; ++c) fog[c] *= scale;
    fog[3] = transmittance;
    return fog;
}

double ShadowTransmittance(double xKm, double zKm, Point toSun, const Params& params, const SampleTexture& sample) {
    if (toSun[1] <= 0.0) return 1.0;
    const Point ground = {xKm, 0.0, zKm};
    const Interval interval = ShellInterval(ground, toSun, params);
    if (interval.endKm <= interval.startKm) return 1.0;
    const double step = std::min(interval.endKm - interval.startKm, params.shadowMaxMarchKm) / kShadowSteps;
    double opticalDepth = 0.0;
    for (unsigned i = 0; i < kShadowSteps; ++i)
        opticalDepth += Density(Along(ground, toSun, interval.startKm + (i + 0.5) * step), params, sample, true) * step;
    return std::exp(-opticalDepth);
}

Point ProbeDirection(std::size_t index, Point toSun) {
    const std::array<Point, kFixedProbeCount> directions = {{{0.0, 1.0, 0.0}, {0.0, 0.01, 1.0}, toSun, {0.0, -1.0, 0.0}}};
    Point direction;
    if (index < kFixedProbeCount) {
        direction = directions[index];
    } else {
        const std::size_t ring = index - kFixedProbeCount;
        const double elevation = kProbeRingElevationsDeg[ring / kProbeRingAzimuths] * std::numbers::pi / 180.0;
        const double azimuth = static_cast<double>(ring % kProbeRingAzimuths) * 2.0 * std::numbers::pi / kProbeRingAzimuths;
        direction = {std::cos(elevation) * std::sin(azimuth), std::sin(elevation), std::cos(elevation) * std::cos(azimuth)};
    }
    const double length = std::sqrt(Dot(direction, direction));
    for (double& component : direction) component /= length;
    return direction;
}

cloud_noise::Texel TextureData::At(std::uint32_t x, std::uint32_t y, std::uint32_t z) const {
    return texels[(static_cast<std::size_t>(z) * height + y) * width + x];
}

cloud_noise::Texel TextureData::Sample(Point unit, bool wrap) const {
    const std::array<std::uint32_t, 3> size = {width, height, depth};
    std::array<std::array<std::uint32_t, 2>, 3> indices = {};
    Point blend = {};
    for (std::size_t axis = 0; axis < size.size(); ++axis) {
        double coord = Saturate(unit[axis]);
        if (wrap) coord = unit[axis] - std::floor(unit[axis]);
        coord = coord * size[axis] - 0.5;
        const int first = static_cast<int>(std::floor(coord));
        blend[axis] = coord - first;
        for (int offset = 0; offset < 2; ++offset) {
            const int count = static_cast<int>(size[axis]);
            int index = std::clamp(first + offset, 0, count - 1);
            if (wrap) index = ((first + offset) % count + count) % count;
            indices[axis][static_cast<std::size_t>(offset)] = static_cast<std::uint32_t>(index);
        }
    }
    cloud_noise::Texel result = {};
    for (std::size_t z = 0; z < 2; ++z) {
        for (std::size_t y = 0; y < 2; ++y) {
            for (std::size_t x = 0; x < 2; ++x) {
                const std::array<double, 2> wx = {1.0 - blend[0], blend[0]};
                const std::array<double, 2> wy = {1.0 - blend[1], blend[1]};
                const std::array<double, 2> wz = {1.0 - blend[2], blend[2]};
                const cloud_noise::Texel value = At(indices[0][x], indices[1][y], indices[2][z]);
                for (std::size_t c = 0; c < result.size(); ++c) result[c] += value[c] * wx[x] * wy[y] * wz[z];
            }
        }
    }
    return result;
}

Color SunLightFromLut(Point positionKm, Point toSun, const TextureData& lut, double angularRadius,
                      double radianceScale) {
    const double bottom = atmosphere::kBottomRadiusKm, top = atmosphere::kTopRadiusKm;
    positionKm[1] += bottom;
    const double radius = std::sqrt(Dot(positionKm, positionKm));
    const double zenith = Dot(positionKm, toSun) / radius;
    const double h = std::sqrt(top * top - bottom * bottom);
    const double rho = std::sqrt(std::max(0.0, radius * radius - bottom * bottom));
    const double discriminant = radius * radius * (zenith * zenith - 1.0) + top * top;
    const double distance = std::max(0.0, -radius * zenith + std::sqrt(std::max(0.0, discriminant)));
    const double minimum = top - radius;
    const cloud_noise::Texel value = lut.Sample({(distance - minimum) / (rho + h - minimum), rho / h, 0.0}, false);
    const double horizon = -std::sqrt(std::max(0.0, 1.0 - bottom * bottom / (radius * radius)));
    const double halfWidth = std::sin(angularRadius);
    const double visibility = Smooth(horizon - halfWidth, horizon + halfWidth, zenith);
    Color result = {};
    for (std::size_t c = 0; c < result.size(); ++c)
        result[c] = Saturate(value[c]) * visibility * radianceScale * atmosphere::kSunIrradiance;
    return result;
}
} // namespace rs::render::cloud_march
