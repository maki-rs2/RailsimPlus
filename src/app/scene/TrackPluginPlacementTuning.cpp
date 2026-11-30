#include "TrackPluginPlacementTuning.h"

#include "../../core/ConfigJson.h"

#include <nlohmann/json.hpp>

#include "EmbeddedTrackPluginPlacement.h"

namespace rs::app {
namespace {

TrackPluginPlacementTuning ParseEmbedded() {
    return rs::core::ReadEmbeddedConfig<TrackPluginPlacementTuning>(
        rs::embedded::kTrackPluginPlacementJson, rs::embedded::kTrackPluginPlacementJsonSize, "TrackPluginPlacementTuning",
        [](const nlohmann::json& root) {
            TrackPluginPlacementTuning tuning;
            rs::core::ReadFields(root, tuning,
                "walkStepM", &TrackPluginPlacementTuning::walkStepM,
                "yev", &TrackPluginPlacementTuning::yev,
                "deflectionScale", &TrackPluginPlacementTuning::deflectionScale,
                "defaultMaxIntervalM", &TrackPluginPlacementTuning::defaultMaxIntervalM,
                "defaultMaxDeflectionM", &TrackPluginPlacementTuning::defaultMaxDeflectionM,
                "defaultPierIntervalM", &TrackPluginPlacementTuning::defaultPierIntervalM);
            return tuning;
        });
}

} // namespace

const TrackPluginPlacementTuning& TrackPluginPlacementTuning::Embedded() {
    static const TrackPluginPlacementTuning kTuning = ParseEmbedded();
    return kTuning;
}

} // namespace rs::app
