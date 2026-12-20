#include "EditorGeometryTuning.h"

#include "../../core/ConfigJson.h"

#include <nlohmann/json.hpp>

#include "EmbeddedEditorGeometryTuning.h"

namespace rs::world {

namespace {

EditorGeometryTuning ParseEmbedded() {
    return rs::core::ReadEmbeddedConfig<EditorGeometryTuning>(
        rs::embedded::kEditorGeometryTuningJson, rs::embedded::kEditorGeometryTuningJsonSize, "EditorGeometryTuning",
        [](const nlohmann::json& root) {
            EditorGeometryTuning tuning;
            rs::core::ReadFields(root, tuning,
                "edgePickHalfWidthM", &EditorGeometryTuning::edgePickHalfWidthM,
                "edgePickMinRadiusPx", &EditorGeometryTuning::edgePickMinRadiusPx,
                "minArcRadiusMeters", &EditorGeometryTuning::minArcRadiusMeters,
                "maxTurnAngleRadians", &EditorGeometryTuning::maxTurnAngleRadians,
                "minAcceptableLengthMeters", &EditorGeometryTuning::minAcceptableLengthMeters,
                "minTransitionRadiusMeters", &EditorGeometryTuning::minTransitionRadiusMeters,
                "tangentResidualToleranceMeters", &EditorGeometryTuning::tangentResidualToleranceMeters,
                "autoCantTransitionRatioMeters", &EditorGeometryTuning::autoCantTransitionRatioMeters,
                "parallelOccupiedDistanceM", &EditorGeometryTuning::parallelOccupiedDistanceM,
                "parallelMaxAlongM", &EditorGeometryTuning::parallelMaxAlongM,
                "relaxedEndPositionToleranceM", &EditorGeometryTuning::relaxedEndPositionToleranceM,
                "relaxedEndDirectionToleranceDeg", &EditorGeometryTuning::relaxedEndDirectionToleranceDeg,
                "importedFilletFitToleranceM", &EditorGeometryTuning::importedFilletFitToleranceM,
                "importedCoplanarityToleranceDot", &EditorGeometryTuning::importedCoplanarityToleranceDot);
            return tuning;
        });
}

} // namespace

const EditorGeometryTuning& EditorGeometryTuning::Embedded() {
    static const EditorGeometryTuning kTuning = ParseEmbedded();
    return kTuning;
}

} // namespace rs::world
