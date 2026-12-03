#include "BrowserTuning.h"

#include "../../core/ConfigJson.h"
#include "EmbeddedBrowserTuning.h"

namespace rs::app::plugin_browser {

const BrowserTuning& BrowserTuning::Embedded() {
    static const BrowserTuning kTuning = rs::core::ReadEmbeddedConfig<BrowserTuning>(
        rs::embedded::kBrowserTuningJson, rs::embedded::kBrowserTuningJsonSize, "BrowserTuning",
        [](const nlohmann::json& root) {
            BrowserTuning tuning;
            rs::core::ReadFields(root, tuning,
                "listRowHeightDp", &BrowserTuning::listRowHeightDp,
                "listIconSizeDp", &BrowserTuning::listIconSizeDp,
                "listIndentDp", &BrowserTuning::listIndentDp,
                "railThumbnailLengthM", &BrowserTuning::railThumbnailLengthM,
                "girderThumbnailLengthM", &BrowserTuning::girderThumbnailLengthM,
                "lineThumbnailLengthM", &BrowserTuning::lineThumbnailLengthM,
                "viewerTrackLengthM", &BrowserTuning::viewerTrackLengthM,
                "viewerCameraFocusScale", &BrowserTuning::viewerCameraFocusScale,
                "thumbnailFovYDeg", &BrowserTuning::thumbnailFovYDeg,
                "thumbnailBoxFitMargin", &BrowserTuning::thumbnailBoxFitMargin,
                "thumbnailMinBoundingRadiusM", &BrowserTuning::thumbnailMinBoundingRadiusM,
                "thumbnailFarClipRadiusMultiplier", &BrowserTuning::thumbnailFarClipRadiusMultiplier,
                "thumbnailEndFaceSectionScale", &BrowserTuning::thumbnailEndFaceSectionScale,
                "thumbnailSampleSpacingM", &BrowserTuning::thumbnailSampleSpacingM,
                "trainPhotoShortLengthM", &BrowserTuning::trainPhotoShortLengthM,
                "trainPhotoLongLengthM", &BrowserTuning::trainPhotoLongLengthM,
                "trainPhotoLongAzimuthDeg", &BrowserTuning::trainPhotoLongAzimuthDeg,
                "trainPhotoFrontHeightRatio", &BrowserTuning::trainPhotoFrontHeightRatio,
                "trainPhotoSideMargin", &BrowserTuning::trainPhotoSideMargin,
                "trainPhotoFrontCenterY", &BrowserTuning::trainPhotoFrontCenterY,
                "trainPhotoMaxDistanceM", &BrowserTuning::trainPhotoMaxDistanceM);
            return tuning;
        });
    return kTuning;
}

} // namespace rs::app::plugin_browser
