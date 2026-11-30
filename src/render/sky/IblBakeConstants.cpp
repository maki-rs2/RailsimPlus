#include "IblBakeConstants.h"

#include "../RenderPrecision.h"
#include "../resource/RenderTuning.h"
#include "AtmosphereMath.h"

namespace rs::render::ibl_bake {

EnvBakeConstants MakeSkyBakeConstants(const rs::core::Vec3& sun, const RenderTuning& tuning,
                                      const rs::core::Vec3& directionToMoon, float moonRatio, bool photoExposure) {
    EnvBakeConstants constants;
    constants.sunToSun[0] = sun.x;
    constants.sunToSun[1] = sun.y;
    constants.sunToSun[2] = sun.z;
    constants.radianceScale = tuning.skyRadianceScale;
    constants.moonRatio = moonRatio;
    constants.moonToMoon[0] = directionToMoon.x;
    constants.moonToMoon[1] = directionToMoon.y;
    constants.moonToMoon[2] = directionToMoon.z;
    constants.adaptStart = tuning.nightAdaptationStart;
    constants.adaptExponent = tuning.nightAdaptationExponent;
    constants.adaptMaxGain = tuning.nightAdaptationMaxGain;
    constants.adaptDayStart = tuning.dayAdaptationStart;
    constants.adaptDayExponent = tuning.dayAdaptationExponent;
    constants.cloudExposureCompensation = static_cast<float>(tuning.cloudExposureCompensation);
    constants.photoExposure = photoExposure ? 1u : 0u;
    constants.adaptBoost = ToGpuFloat(
        atmosphere::NightAdaptationBoost(atmosphere::DirectionElevationDeg(sun), tuning.nightAdaptationBoost));
    return constants;
}

} // namespace rs::render::ibl_bake
