#include "OverlayLineTuning.h"

#include "../../core/ConfigJson.h"

#include <algorithm>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "EmbeddedOverlayLineTuning.h"

namespace rs::app {

namespace {

OverlayLineTuning ParseEmbedded() {
    OverlayLineTuning tuning = rs::core::ReadEmbeddedConfig<OverlayLineTuning>(
        rs::embedded::kOverlayLineTuningJson, rs::embedded::kOverlayLineTuningJsonSize, "OverlayLineTuning",
        [](const nlohmann::json& root) {
            OverlayLineTuning tuning;
            rs::core::ReadFields(root, tuning,
                "stationExpandSeconds", &OverlayLineTuning::stationExpandSeconds,
                "diaCardWidthDp", &OverlayLineTuning::diaCardWidthDp,
                "diaCardHeightDp", &OverlayLineTuning::diaCardHeightDp,
                "stationHighlightAlpha", &OverlayLineTuning::stationHighlightAlpha,
                "minWidthPx", &OverlayLineTuning::minWidthPx,
                "selectedWidthPx", &OverlayLineTuning::selectedWidthPx,
                "nodeLineWidthPx", &OverlayLineTuning::nodeLineWidthPx,
                "guideLineWidthPx", &OverlayLineTuning::guideLineWidthPx,
                "sectionLineWidthPx", &OverlayLineTuning::sectionLineWidthPx,
                "nodeRadiusPx", &OverlayLineTuning::nodeRadiusPx,
                "nodeHoverRadiusPx", &OverlayLineTuning::nodeHoverRadiusPx,
                "selectRingRadiusPx", &OverlayLineTuning::selectRingRadiusPx,
                "markerRadiusPx", &OverlayLineTuning::markerRadiusPx,
                "dragTipRadiusPx", &OverlayLineTuning::dragTipRadiusPx,
                "dotRadiusPx", &OverlayLineTuning::dotRadiusPx,
                "dotHoverRadiusPx", &OverlayLineTuning::dotHoverRadiusPx,
                "snapCursorRadiusPx", &OverlayLineTuning::snapCursorRadiusPx,
                "heightFootRadiusPx", &OverlayLineTuning::heightFootRadiusPx,
                "signalChevronSpacingM", &OverlayLineTuning::signalChevronSpacingM,
                "signalRangeUnderlayExtraPx", &OverlayLineTuning::signalRangeUnderlayExtraPx,
                "signalMarkerHalfWidthM", &OverlayLineTuning::signalMarkerHalfWidthM,
                "signalArrowLengthM", &OverlayLineTuning::signalArrowLengthM,
                "signalArrowHeadM", &OverlayLineTuning::signalArrowHeadM,
                "wirePointPickRadiusPx", &OverlayLineTuning::wirePointPickRadiusPx,
                "wireSpanPickRadiusPx", &OverlayLineTuning::wireSpanPickRadiusPx,
                "dragStartDistancePx", &OverlayLineTuning::dragStartDistancePx,
                "trainPlacementLineWidthPx", &OverlayLineTuning::trainPlacementLineWidthPx,
                "trainPlacementHeadBarHalfWidthM", &OverlayLineTuning::trainPlacementHeadBarHalfWidthM,
                "trainPlacementLiftM", &OverlayLineTuning::trainPlacementLiftM);
            return tuning;
        });
    tuning.minWidthPx = std::max(tuning.minWidthPx, 0.0f);
    tuning.selectedWidthPx = std::max(tuning.selectedWidthPx, tuning.minWidthPx);
    tuning.nodeLineWidthPx = std::max(tuning.nodeLineWidthPx, 0.0f);
    tuning.guideLineWidthPx = std::max(tuning.guideLineWidthPx, 0.0f);
    tuning.sectionLineWidthPx = std::max(tuning.sectionLineWidthPx, 0.0f);
    tuning.nodeRadiusPx = std::max(tuning.nodeRadiusPx, 0.0f);
    tuning.nodeHoverRadiusPx = std::max(tuning.nodeHoverRadiusPx, 0.0f);
    tuning.selectRingRadiusPx = std::max(tuning.selectRingRadiusPx, 0.0f);
    tuning.markerRadiusPx = std::max(tuning.markerRadiusPx, 0.0f);
    tuning.dragTipRadiusPx = std::max(tuning.dragTipRadiusPx, 0.0f);
    tuning.dotRadiusPx = std::max(tuning.dotRadiusPx, 0.0f);
    tuning.dotHoverRadiusPx = std::max(tuning.dotHoverRadiusPx, 0.0f);
    tuning.snapCursorRadiusPx = std::max(tuning.snapCursorRadiusPx, 0.0f);
    tuning.heightFootRadiusPx = std::max(tuning.heightFootRadiusPx, 0.0f);
    return tuning;
}

} // namespace

const OverlayLineTuning& OverlayLineTuning::Embedded() {
    static const OverlayLineTuning kTuning = ParseEmbedded();
    return kTuning;
}

} // namespace rs::app
