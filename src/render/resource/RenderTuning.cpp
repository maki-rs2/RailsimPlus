#include "RenderTuning.h"

#include "../../core/ConfigJson.h"

#include <cmath>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "EmbeddedRenderTuning.h"
#include "../../core/TuningSlot.h"

namespace rs::render {

namespace {

// キーが無い・数値でない・NaN・範囲外のときは fallback を返す。
template <typename T>
T ReadInRange(const nlohmann::json& root, const char* key, T fallback, T minValue, T maxValue) {
    const T value = root.value(key, fallback);
    if (!std::isfinite(value) || value < minValue || value > maxValue) return fallback;
    return value;
}

void ReadCacheTuning(const nlohmann::json& root, RenderTuning& tuning) {
    rs::core::ReadFields(root, tuning,
        "modelCacheBudgetBytes", &RenderTuning::modelCacheBudgetBytes,
        "textureCacheBudgetBytes", &RenderTuning::textureCacheBudgetBytes);
}

void ReadLightingTuning(const nlohmann::json& root, RenderTuning& tuning) {
    rs::core::ReadFields(root, tuning,
        "cutoutOccluderAlphaThreshold", &RenderTuning::cutoutOccluderAlphaThreshold,
        "semiAlphaLow", &RenderTuning::semiAlphaLow,
        "semiAlphaHigh", &RenderTuning::semiAlphaHigh,
        "semiAlphaMinFraction", &RenderTuning::semiAlphaMinFraction,
        "ambientIntensity", &RenderTuning::ambientIntensity,
        "nightAmbientIntensity", &RenderTuning::nightAmbientIntensity,
        "nightAmbientFloor", &RenderTuning::nightAmbientFloor,
        "specularAaStrength", &RenderTuning::specularAaStrength,
        "nightAdaptationStart", &RenderTuning::nightAdaptationStart,
        "nightAdaptationExponent", &RenderTuning::nightAdaptationExponent,
        "nightAdaptationMaxGain", &RenderTuning::nightAdaptationMaxGain,
        "nightAdaptationBoost", &RenderTuning::nightAdaptationBoost,
        "dayAdaptationStart", &RenderTuning::dayAdaptationStart,
        "dayAdaptationExponent", &RenderTuning::dayAdaptationExponent,
        "tonemapExposure", &RenderTuning::tonemapExposure,
        "skyRadianceScale", &RenderTuning::skyRadianceScale,
        "sunDiskIntensity", &RenderTuning::sunDiskIntensity,
        "sunDiskAngularDiameterDeg", &RenderTuning::sunDiskAngularDiameterDeg,
        "atmosphereAerosolOpticalDepth", &RenderTuning::atmosphereAerosolOpticalDepth,
        "atmosphereFollowCameraHeight", &RenderTuning::atmosphereFollowCameraHeight);
}

// 範囲外は既定値へ戻す。
void ReadAtmosphereTuning(const nlohmann::json& root, const RenderTuning& defaults, RenderTuning& tuning) {
    tuning.cloudCoverage = ReadInRange(root, "cloudCoverage", defaults.cloudCoverage, 0.0, 1.0);
    tuning.cloudType = ReadInRange(root, "cloudType", defaults.cloudType, 0.0, 1.0);
    tuning.cloudTypeVariation = ReadInRange(root, "cloudTypeVariation", defaults.cloudTypeVariation, 0.0, 1.0);
    tuning.cloudPrecipitation = ReadInRange(root, "cloudPrecipitation", defaults.cloudPrecipitation, 0.0, 1.0);
    tuning.cloudBottomKm = ReadInRange(root, "cloudBottomKm", defaults.cloudBottomKm, 0.01, 20.0);
    tuning.cloudTopKm = ReadInRange(root, "cloudTopKm", defaults.cloudTopKm, tuning.cloudBottomKm + 0.01, 30.0);
    if (tuning.cloudTopKm <= tuning.cloudBottomKm) {
        tuning.cloudBottomKm = defaults.cloudBottomKm;
        tuning.cloudTopKm = defaults.cloudTopKm;
    }
    tuning.cloudShapeScaleKm = ReadInRange(root, "cloudShapeScaleKm", defaults.cloudShapeScaleKm, 0.01, 100.0);
    tuning.cloudDetailScaleKm = ReadInRange(root, "cloudDetailScaleKm", defaults.cloudDetailScaleKm, 0.01, 100.0);
    tuning.cloudWeatherScaleKm = ReadInRange(root, "cloudWeatherScaleKm", defaults.cloudWeatherScaleKm, 0.01, 1000.0);
    tuning.cloudDensity = ReadInRange(root, "cloudDensity", defaults.cloudDensity, 0.0, 100.0);
    tuning.cloudDetailStrength = ReadInRange(root, "cloudDetailStrength", defaults.cloudDetailStrength, 0.0, 1.0);
    tuning.cloudCurlStrength = ReadInRange(root, "cloudCurlStrength", defaults.cloudCurlStrength, 0.0, 1.0);
    tuning.cloudPhaseForwardG = ReadInRange(root, "cloudPhaseForwardG", defaults.cloudPhaseForwardG, 0.0, 0.99);
    tuning.cloudPhaseBackG = ReadInRange(root, "cloudPhaseBackG", defaults.cloudPhaseBackG, -0.99, 0.0);
    tuning.cloudPhaseForwardWeight = ReadInRange(root, "cloudPhaseForwardWeight", defaults.cloudPhaseForwardWeight, 0.0, 1.0);
    const auto multiScatter = root.find("cloudMultiScatter");
    if (multiScatter != root.end() && multiScatter->is_array() && multiScatter->size() == tuning.cloudMultiScatter.size()) {
        for (std::size_t i = 0; i < tuning.cloudMultiScatter.size(); ++i) {
            const nlohmann::json& value = (*multiScatter)[i];
            if (value.is_number() && value.get<double>() >= 0.0 && value.get<double>() <= 1.0)
                tuning.cloudMultiScatter[i] = value.get<double>();
        }
    }
    tuning.cloudGroundBounceSaturation =
        ReadInRange(root, "cloudGroundBounceSaturation", defaults.cloudGroundBounceSaturation, 0.0, 1.0);
    tuning.cloudAmbientOcclusion = ReadInRange(root, "cloudAmbientOcclusion", defaults.cloudAmbientOcclusion, 0.0, 100.0);
    tuning.cloudPowderStrength = ReadInRange(root, "cloudPowderStrength", defaults.cloudPowderStrength, 0.0, 100.0);
    tuning.cloudShadowExtentKm = ReadInRange(root, "cloudShadowExtentKm", defaults.cloudShadowExtentKm, 0.1, 100.0);
    tuning.cloudShadowMaxMarchKm = ReadInRange(root, "cloudShadowMaxMarchKm", defaults.cloudShadowMaxMarchKm, 0.1, 1000.0);
    tuning.cloudExposureCompensation =
        ReadInRange(root, "cloudExposureCompensation", defaults.cloudExposureCompensation, 0.0, 1.0);
    tuning.cloudShadowStrength = ReadInRange(root, "cloudShadowStrength", defaults.cloudShadowStrength, 0.0, 1.0);
    tuning.cloudSunMaxMarchKm = ReadInRange(root, "cloudSunMaxMarchKm", defaults.cloudSunMaxMarchKm, 0.1, 1000.0);
    tuning.cloudMaxMarchKm = ReadInRange(root, "cloudMaxMarchKm", defaults.cloudMaxMarchKm, 1.0, 1000.0);
    tuning.cloudFarStartKm = ReadInRange(root, "cloudFarStartKm", defaults.cloudFarStartKm, 0.0, 1000.0);
    tuning.cloudFarBlendKm = ReadInRange(root, "cloudFarBlendKm", defaults.cloudFarBlendKm, 0.01, 1000.0);
    tuning.cloudFarCoverage = ReadInRange(root, "cloudFarCoverage", defaults.cloudFarCoverage, 0.01, 1.0);
    tuning.cloudFarType = ReadInRange(root, "cloudFarType", defaults.cloudFarType, 0.0, 1.0);
    tuning.cloudPrecipitationOvercast =
        ReadInRange(root, "cloudPrecipitationOvercast", defaults.cloudPrecipitationOvercast, 0.0, 1.0);
    tuning.cloudPrecipitationOvercastAt =
        ReadInRange(root, "cloudPrecipitationOvercastAt", defaults.cloudPrecipitationOvercastAt, 0.01, 1.0);
    tuning.cloudPrecipitationEvenAt =
        ReadInRange(root, "cloudPrecipitationEvenAt", defaults.cloudPrecipitationEvenAt, 0.01, 1.0);
    tuning.cloudPrecipitationCoverage =
        ReadInRange(root, "cloudPrecipitationCoverage", defaults.cloudPrecipitationCoverage, 0.0, 1.0);
    tuning.cloudPrecipitationTopKm =
        ReadInRange(root, "cloudPrecipitationTopKm", defaults.cloudPrecipitationTopKm, tuning.cloudTopKm, 30.0);
    tuning.cloudPrecipitationDensityScale =
        ReadInRange(root, "cloudPrecipitationDensityScale", defaults.cloudPrecipitationDensityScale, 0.0, 100.0);
    const auto precipitationProfile = root.find("cloudPrecipitationProfile");
    if (precipitationProfile != root.end() && precipitationProfile->is_array() && precipitationProfile->size() == 3 &&
        (*precipitationProfile)[0].is_number() && (*precipitationProfile)[1].is_number() &&
        (*precipitationProfile)[2].is_number()) {
        const std::array<double, 3> p = {(*precipitationProfile)[0].get<double>(),
                                         (*precipitationProfile)[1].get<double>(), (*precipitationProfile)[2].get<double>()};
        if (p[0] >= 0.0 && p[0] < p[1] && p[1] < p[2] && p[2] <= 1.0) tuning.cloudPrecipitationProfile = p;
    }
    tuning.cloudFarShapeScale = ReadInRange(root, "cloudFarShapeScale", defaults.cloudFarShapeScale, 1.0, 100.0);
    tuning.cloudFarShapeStartKm = ReadInRange(root, "cloudFarShapeStartKm", defaults.cloudFarShapeStartKm, 0.0, 1000.0);
    tuning.cloudFarShapeBlendKm = ReadInRange(root, "cloudFarShapeBlendKm", defaults.cloudFarShapeBlendKm, 0.01, 1000.0);
    const auto profiles = root.find("cloudHeightProfiles");
    if (profiles != root.end() && profiles->is_array() && profiles->size() == tuning.cloudHeightProfiles.size()) {
        for (std::size_t i = 0; i < tuning.cloudHeightProfiles.size(); ++i) {
            const nlohmann::json& row = (*profiles)[i];
            if (!row.is_array() || row.size() != 3) continue;
            if (!row[0].is_number() || !row[1].is_number() || !row[2].is_number()) continue;
            const std::array<double, 3> p = {row[0].get<double>(), row[1].get<double>(), row[2].get<double>()};
            if (p[0] >= 0.0 && p[0] < p[1] && p[1] < p[2] && p[2] <= 1.0) tuning.cloudHeightProfiles[i] = p;
        }
    }
    // APのLUTの大きさ。2未満(スライスの割り算が0除算になる)・巨大(テクスチャの上限)・NaNは既定値へ戻す。
    rs::core::ReadFields(root, tuning,
        "aerialPerspectiveSliceCount", &RenderTuning::aerialPerspectiveSliceCount,
        "aerialPerspectiveTileSize", &RenderTuning::aerialPerspectiveTileSize,
        "aerialPerspectiveMaxDistanceKm", &RenderTuning::aerialPerspectiveMaxDistanceKm);
    if (tuning.aerialPerspectiveSliceCount < 2 || tuning.aerialPerspectiveSliceCount > kAerialMaxSliceCount)
        tuning.aerialPerspectiveSliceCount = defaults.aerialPerspectiveSliceCount;
    if (tuning.aerialPerspectiveTileSize < 2 || tuning.aerialPerspectiveTileSize > kAerialMaxTileSize)
        tuning.aerialPerspectiveTileSize = defaults.aerialPerspectiveTileSize;
    if (!std::isfinite(tuning.aerialPerspectiveMaxDistanceKm) || tuning.aerialPerspectiveMaxDistanceKm <= 0.0f)
        tuning.aerialPerspectiveMaxDistanceKm = defaults.aerialPerspectiveMaxDistanceKm;
    // 高さフォグ。範囲外・NaNは既定値へ戻す。
    tuning.heightFogDensity = ReadInRange(root, "heightFogDensity", defaults.heightFogDensity, 0.0f, 0.05f);
    tuning.heightFogHeightScale =
        ReadInRange(root, "heightFogHeightScale", defaults.heightFogHeightScale, 1.0f, 5000.0f);
    tuning.heightFogBaseHeight =
        ReadInRange(root, "heightFogBaseHeight", defaults.heightFogBaseHeight, -1000.0f, 10000.0f);
    tuning.heightFogAlbedo = ReadInRange(root, "heightFogAlbedo", defaults.heightFogAlbedo, 0.0f, 1.0f);
}

void ReadSkyTuning(const nlohmann::json& root, const RenderTuning& defaults, RenderTuning& tuning) {
    rs::core::ReadFields(root, tuning,
        "iblRegenerateThresholdDeg", &RenderTuning::iblRegenerateThresholdDeg,
        "iblDiffuseIntensity", &RenderTuning::iblDiffuseIntensity,
        "iblSpecularIntensity", &RenderTuning::iblSpecularIntensity,
        "iblSpecularMipScale", &RenderTuning::iblSpecularMipScale,
        "photoSpecularGain", &RenderTuning::photoSpecularGain,
        "pluginSkyDiffuseIntensity", &RenderTuning::pluginSkyDiffuseIntensity,
        "pluginSkySpecularIntensity", &RenderTuning::pluginSkySpecularIntensity);
    // 0以下は背景が真っ黒になるので既定値へ戻す(ReadInRange の下限は含むため、0は別に弾く)。
    tuning.pluginSkyAtmosphereScale =
        ReadInRange(root, "pluginSkyAtmosphereScale", defaults.pluginSkyAtmosphereScale, 0.0f, 100.0f);
    if (tuning.pluginSkyAtmosphereScale <= 0.0f) tuning.pluginSkyAtmosphereScale = defaults.pluginSkyAtmosphereScale;
    tuning.pluginSkyBodies = root.value("pluginSkyBodies", tuning.pluginSkyBodies);
    // 負・NaN・infは既定値へ戻す。
    const float defaultFlareIntensity = tuning.flareHdrIntensity;
    const float defaultWhiteoutLevel = tuning.whiteoutHdrLevel;
    tuning.flareHdrIntensity = root.value("flareHdrIntensity", defaultFlareIntensity);
    tuning.whiteoutHdrLevel = root.value("whiteoutHdrLevel", defaultWhiteoutLevel);
    if (!std::isfinite(tuning.flareHdrIntensity) || tuning.flareHdrIntensity < 0.0f)
        tuning.flareHdrIntensity = defaultFlareIntensity;
    if (!std::isfinite(tuning.whiteoutHdrLevel) || tuning.whiteoutHdrLevel < 0.0f)
        tuning.whiteoutHdrLevel = defaultWhiteoutLevel;
}

// ローカルライト(灯具がまわりの面を照らす光)を読む。範囲外は既定値へ戻す。
void ReadLocalLightTuning(const nlohmann::json& root, const RenderTuning& defaults, RenderTuning& tuning) {
    tuning.localLightEnabled = root.value("localLightEnabled", defaults.localLightEnabled);
    tuning.localLightHeadlightScale =
        ReadInRange(root, "localLightHeadlightScale", defaults.localLightHeadlightScale, 0.0f, 1000.0f);
    tuning.localLightIlluminanceAtRange =
        ReadInRange(root, "localLightIlluminanceAtRange", defaults.localLightIlluminanceAtRange, 0.0f, 100.0f);
    tuning.localLightHeadlightIntensity =
        ReadInRange(root, "localLightHeadlightIntensity", defaults.localLightHeadlightIntensity, 0.0f, 10000.0f);
    tuning.localLightHeadlightConeScale =
        ReadInRange(root, "localLightHeadlightConeScale", defaults.localLightHeadlightConeScale, 0.01f, 1.0f);
    tuning.localLightMaxRange = ReadInRange(root, "localLightMaxRange", defaults.localLightMaxRange, 0.1f, 1000.0f);
    tuning.localLightMinDistance =
        ReadInRange(root, "localLightMinDistance", defaults.localLightMinDistance, 0.01f, 100.0f);
    tuning.localLightDefaultConeDeg =
        ReadInRange(root, "localLightDefaultConeDeg", defaults.localLightDefaultConeDeg, 1.0f, 89.0f);
    tuning.localLightConeInnerRatio =
        ReadInRange(root, "localLightConeInnerRatio", defaults.localLightConeInnerRatio, 0.0f, 1.0f);
    tuning.localLightDistanceFadeRatio =
        ReadInRange(root, "localLightDistanceFadeRatio", defaults.localLightDistanceFadeRatio, 0.0, 1.0);
    tuning.localLightEmissiveEnabled = root.value("localLightEmissiveEnabled", defaults.localLightEmissiveEnabled);
    tuning.localLightEmissiveScale =
        ReadInRange(root, "localLightEmissiveScale", defaults.localLightEmissiveScale, 0.0f, 1000.0f);
    tuning.localLightEmissiveMaxRange =
        ReadInRange(root, "localLightEmissiveMaxRange", defaults.localLightEmissiveMaxRange, 0.1f, 1000.0f);
    tuning.localLightEmissiveOffset =
        ReadInRange(root, "localLightEmissiveOffset", defaults.localLightEmissiveOffset, 0.0f, 10.0f);
    tuning.localLightEmissiveHeadlightExclusion = ReadInRange(
        root, "localLightEmissiveHeadlightExclusion", defaults.localLightEmissiveHeadlightExclusion, 0.0f, 100.0f);
    tuning.localLightEmissiveCullDistance =
        ReadInRange(root, "localLightEmissiveCullDistance", defaults.localLightEmissiveCullDistance, 1.0f, 100000.0f);
    tuning.localLightEmissiveClusterSize =
        ReadInRange(root, "localLightEmissiveClusterSize", defaults.localLightEmissiveClusterSize, 0.01f, 1000.0f);
    tuning.localLightEmissiveWeightExponent = ReadInRange(
        root, "localLightEmissiveWeightExponent", defaults.localLightEmissiveWeightExponent, 0.0f, 16.0f);
    tuning.localLightEmissiveLitThreshold =
        ReadInRange(root, "localLightEmissiveLitThreshold", defaults.localLightEmissiveLitThreshold, 0.0f, 1.0f);
    tuning.localLightOcclusionEnabled = root.value("localLightOcclusionEnabled", defaults.localLightOcclusionEnabled);
    tuning.localLightOcclusionMaxDistance =
        ReadInRange(root, "localLightOcclusionMaxDistance", defaults.localLightOcclusionMaxDistance, 0.1f, 100.0f);
    tuning.localLightOcclusionMaxLights = static_cast<int>(ReadInRange(
        root, "localLightOcclusionMaxLights", static_cast<float>(defaults.localLightOcclusionMaxLights), 1.0f, 32.0f));
    tuning.localLightOcclusionSteps = static_cast<int>(ReadInRange(
        root, "localLightOcclusionSteps", static_cast<float>(defaults.localLightOcclusionSteps), 1.0f, 32.0f));
    tuning.localLightOcclusionThickness =
        ReadInRange(root, "localLightOcclusionThickness", defaults.localLightOcclusionThickness, 0.01f, 10.0f);
}

// ブルーム・TAA・体積フォグ・モーションブラー・被写界深度・自動ISO・AOを読む。
void ReadPostProcessTuning(const nlohmann::json& root, const RenderTuning& defaults, RenderTuning& tuning) {
    tuning.bloomThreshold = ReadInRange(root, "bloomThreshold", defaults.bloomThreshold, 0.0f, 100.0f);
    tuning.bloomStrength = ReadInRange(root, "bloomStrength", defaults.bloomStrength, 0.0f, 10.0f);
    tuning.bloomScatter = ReadInRange(root, "bloomScatter", defaults.bloomScatter, 0.0f, 1.0f);
    tuning.taaHistoryWeight = ReadInRange(root, "taaHistoryWeight", defaults.taaHistoryWeight, 0.0f, 0.99f);
    tuning.taaCutDistanceM = ReadInRange(root, "taaCutDistanceM", defaults.taaCutDistanceM, 0.1f, 100000.0f);
    tuning.taaSharpness = ReadInRange(root, "taaSharpness", defaults.taaSharpness, 0.0f, 2.0f);
    tuning.volumetricFogDistance =
        ReadInRange(root, "volumetricFogDistance", defaults.volumetricFogDistance, 10.0f, 2000.0f);
    tuning.volumetricFogGridPixelSize = static_cast<int>(ReadInRange(
        root, "volumetricFogGridPixelSize", static_cast<float>(defaults.volumetricFogGridPixelSize), 4.0f, 64.0f));
    tuning.volumetricFogSliceCount = static_cast<int>(ReadInRange(
        root, "volumetricFogSliceCount", static_cast<float>(defaults.volumetricFogSliceCount), 8.0f, 128.0f));
    tuning.volumetricFogAnisotropy =
        ReadInRange(root, "volumetricFogAnisotropy", defaults.volumetricFogAnisotropy, -0.9f, 0.9f);
    tuning.sunLightScale = ReadInRange(root, "sunLightScale", defaults.sunLightScale, 0.0f, 100.0f);
    tuning.volumetricFogSunIntensity =
        ReadInRange(root, "volumetricFogSunIntensity", defaults.volumetricFogSunIntensity, 0.0f, 100.0f);
    tuning.volumetricFogHistoryWeight =
        ReadInRange(root, "volumetricFogHistoryWeight", defaults.volumetricFogHistoryWeight, 0.0f, 0.98f);
    tuning.localLightFogMaxLights = static_cast<int>(ReadInRange(
        root, "localLightFogMaxLights", static_cast<float>(defaults.localLightFogMaxLights), 0.0f, 64.0f));
    tuning.motionBlurShutter = ReadInRange(root, "motionBlurShutter", defaults.motionBlurShutter, 0.0f, 2.0f);
    tuning.motionBlurMaxRadius = ReadInRange(root, "motionBlurMaxRadius", defaults.motionBlurMaxRadius, 0.001f, 0.1f);
    tuning.photoMotionBlurMaxRadius =
        ReadInRange(root, "photoMotionBlurMaxRadius", defaults.photoMotionBlurMaxRadius, 0.001f, 0.1f);
    tuning.motionBlurSamples = static_cast<int>(
        ReadInRange(root, "motionBlurSamples", static_cast<float>(defaults.motionBlurSamples), 4.0f, 32.0f));
    tuning.dofMaxRadius = ReadInRange(root, "dofMaxRadius", defaults.dofMaxRadius, 0.001f, 0.1f);
    tuning.dofSamples =
        static_cast<int>(ReadInRange(root, "dofSamples", static_cast<float>(defaults.dofSamples), 8.0f, 64.0f));
    tuning.photoAutoIsoTarget = ReadInRange(root, "photoAutoIsoTarget", defaults.photoAutoIsoTarget, 0.001f, 10.0f);
    tuning.photoAutoIsoSeconds = ReadInRange(root, "photoAutoIsoSeconds", defaults.photoAutoIsoSeconds, 0.0f, 10.0f);
    tuning.aoRadius = ReadInRange(root, "aoRadius", defaults.aoRadius, 0.05f, 20.0f);
    tuning.aoFalloffRange = ReadInRange(root, "aoFalloffRange", defaults.aoFalloffRange, 0.0f, 1.0f);
    tuning.aoFinalPower = ReadInRange(root, "aoFinalPower", defaults.aoFinalPower, 0.1f, 8.0f);
}

void ReadSurfaceTuning(const nlohmann::json& root, const RenderTuning& defaults, RenderTuning& tuning) {
    rs::core::ReadFields(root, tuning,
        "landscapeBrightness", &RenderTuning::landscapeBrightness,
        "landscapeSaturation", &RenderTuning::landscapeSaturation,
        "landscapeContrast", &RenderTuning::landscapeContrast,
        "landscapeTintR", &RenderTuning::landscapeTintR,
        "landscapeTintG", &RenderTuning::landscapeTintG,
        "landscapeTintB", &RenderTuning::landscapeTintB,
        "landscapeYawDeg", &RenderTuning::landscapeYawDeg,
        "envMapMetallic", &RenderTuning::envMapMetallic,
        "envMapRoughness", &RenderTuning::envMapRoughness);
    tuning.defaultRoughness = ReadInRange(root, "defaultRoughness", defaults.defaultRoughness, 0.0f, 1.0f);
    tuning.specularF0Scale = ReadInRange(root, "specularF0Scale", defaults.specularF0Scale, 0.0f, 1.0f);
    tuning.powerRoughnessScale = ReadInRange(root, "powerRoughnessScale", defaults.powerRoughnessScale, 0.0f, 2.0f);
    tuning.envSpecMetallic = ReadInRange(root, "envSpecMetallic", defaults.envSpecMetallic, 0.0f, 1.0f);
    tuning.envSpecRoughness = ReadInRange(root, "envSpecRoughness", defaults.envSpecRoughness, 0.0f, 1.0f);
    tuning.defaultMetallic = ReadInRange(root, "defaultMetallic", defaults.defaultMetallic, 0.0f, 1.0f);
    rs::core::ReadFields(root, tuning,
        "staticInstanceBatchResidencyCap", &RenderTuning::staticInstanceBatchResidencyCap,
        "camDistBandUpdateHz", &RenderTuning::camDistBandUpdateHz);
}

void ReadShadowTuning(const nlohmann::json& root, const RenderTuning& defaults, RenderTuning& tuning) {
    rs::core::ReadFields(root, tuning,
        "shadowDistanceNear", &RenderTuning::shadowDistanceNear,
        "shadowDistanceStandard", &RenderTuning::shadowDistanceStandard,
        "shadowDistanceFar", &RenderTuning::shadowDistanceFar,
        "shadowFadeFraction", &RenderTuning::shadowFadeFraction,
        "shadowSplitLambda", &RenderTuning::shadowSplitLambda,
        "shadowCascadeBlendFraction", &RenderTuning::shadowCascadeBlendFraction);
    tuning.shadowFarCascadeSunAngleDeg = ReadInRange(
        root, "shadowFarCascadeSunAngleDeg", defaults.shadowFarCascadeSunAngleDeg, 0.0f, 180.0f);
    rs::core::ReadFields(root, tuning,
        "shadowThinCascadeCount", &RenderTuning::shadowThinCascadeCount,
        "shadowStrength", &RenderTuning::shadowStrength,
        "shadowNormalOffsetTexels", &RenderTuning::shadowNormalOffsetTexels,
        "shadowBlurRadiusM", &RenderTuning::shadowBlurRadiusM,
        "shadowBlurRadiusNarrowM", &RenderTuning::shadowBlurRadiusNarrowM,
        "shadowPcssLightSize", &RenderTuning::shadowPcssLightSize,
        "shadowPcssMaxRadiusM", &RenderTuning::shadowPcssMaxRadiusM,
        "shadowPcssBlockerBiasM", &RenderTuning::shadowPcssBlockerBiasM,
        "shadowDepthBias", &RenderTuning::shadowDepthBias,
        "shadowSlopeScaledDepthBias", &RenderTuning::shadowSlopeScaledDepthBias,
        "shadowCullMode", &RenderTuning::shadowCullMode,
        "shadowCasterExtensionM", &RenderTuning::shadowCasterExtensionM,
        "shadowMinSunElevationDeg", &RenderTuning::shadowMinSunElevationDeg,
        "shadowSunElevationFadeDeg", &RenderTuning::shadowSunElevationFadeDeg);
}

// オブジェクトのJSONから各キーを読む。キーの型が違うと nlohmann::json::exception を投げる。
RenderTuning ReadTuning(const nlohmann::json& root) {
    RenderTuning tuning;
    const RenderTuning defaults;
    ReadCacheTuning(root, tuning);
    ReadLightingTuning(root, tuning);
    ReadAtmosphereTuning(root, defaults, tuning);
    ReadSkyTuning(root, defaults, tuning);
    ReadPostProcessTuning(root, defaults, tuning);
    ReadLocalLightTuning(root, defaults, tuning);
    ReadSurfaceTuning(root, defaults, tuning);
    ReadShadowTuning(root, defaults, tuning);
    return tuning;
}

// 調整値の版の入れ物。関数内staticにするのは、main より前の静的初期化(シェーダの定義値)からも
// Embedded() が呼ばれるため(静的初期化の順序に依存しない)。
rs::core::TuningSlot<RenderTuning>& EmbeddedSlot() {
    static rs::core::TuningSlot<RenderTuning> slot(RenderTuning::ParseJson(std::string_view(
        reinterpret_cast<const char*>(rs::embedded::kRenderTuningJson), rs::embedded::kRenderTuningJsonSize)));
    return slot;
}

} // namespace

std::optional<RenderTuning> RenderTuning::TryParseJson(std::string_view json) {
    return rs::core::TryReadConfigJson<RenderTuning>(json, "RenderTuning", ReadTuning);
}

RenderTuning RenderTuning::ParseJson(std::string_view json) {
    std::optional<RenderTuning> parsed = TryParseJson(json);
    if (parsed) return *parsed;
    spdlog::warn("[render_tuning] 既定値を使います");
    return RenderTuning{};
}

const RenderTuning& RenderTuning::Embedded() { return EmbeddedSlot().Current(); }

void RenderTuning::PublishReloaded(RenderTuning tuning) { EmbeddedSlot().Publish(std::move(tuning)); }

} // namespace rs::render
