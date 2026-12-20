#include "CameraTuning.h"

#include "../../core/ConfigJson.h"

#include <nlohmann/json.hpp>

#include "EmbeddedCameraTuning.h"

namespace rs::app {

namespace {

CameraTuning ParseEmbedded() {
    return rs::core::ReadEmbeddedConfig<CameraTuning>(
        rs::embedded::kCameraTuningJson, rs::embedded::kCameraTuningJsonSize, "CameraTuning",
        [](const nlohmann::json& root) {
            CameraTuning tuning;
            rs::core::ReadFields(root, tuning,
                "rotationRate", &CameraTuning::rotationRate,
                "zoomRate", &CameraTuning::zoomRate,
                "moveRate", &CameraTuning::moveRate,
                "fovRate", &CameraTuning::fovRate,
                "flyToMinSeconds", &CameraTuning::flyToMinSeconds,
                "flyToMaxSeconds", &CameraTuning::flyToMaxSeconds,
                "flyToMetersPerSecond", &CameraTuning::flyToMetersPerSecond,
                "rollRadiansPerSecond", &CameraTuning::rollRadiansPerSecond,
                "orbitKeyRadiansPerSecond", &CameraTuning::orbitKeyRadiansPerSecond,
                "flyMouseSensitivity", &CameraTuning::flyMouseSensitivity,
                "flyPitchLimitRadians", &CameraTuning::flyPitchLimitRadians,
                "viewHeightSensitivity", &CameraTuning::viewHeightSensitivity,
                "viewDragPerPixel", &CameraTuning::viewDragPerPixel,
                "viewDragFastMultiplier", &CameraTuning::viewDragFastMultiplier,
                "viewDistMoveMinMeters", &CameraTuning::viewDistMoveMinMeters,
                "viewDashMultiplier", &CameraTuning::viewDashMultiplier,
                "viewZoomStepIn", &CameraTuning::viewZoomStepIn,
                "viewZoomStepOut", &CameraTuning::viewZoomStepOut,
                "viewDistanceMinMeters", &CameraTuning::viewDistanceMinMeters,
                "viewDistanceMaxMeters", &CameraTuning::viewDistanceMaxMeters,
                "fovYWheelStepRadians", &CameraTuning::fovYWheelStepRadians,
                "focusDistanceWheelRatio", &CameraTuning::focusDistanceWheelRatio,
                "fovYMinRadians", &CameraTuning::fovYMinRadians,
                "fovYMaxRadians", &CameraTuning::fovYMaxRadians,
                "cabinMoveMetersPerSecond", &CameraTuning::cabinMoveMetersPerSecond,
                "cabinDirMouseSensitivity", &CameraTuning::cabinDirMouseSensitivity);
            return tuning;
        });
}

} // namespace

const CameraTuning& CameraTuning::Embedded() {
    static const CameraTuning kTuning = ParseEmbedded();
    return kTuning;
}

} // namespace rs::app
