#pragma once
#include <cstdint>

namespace rs::app::workspace {
// 左上と幅・高さは同じ画面座標のpxで受け渡す。
struct CameraFinderRect {
    double left_ = 0.0;
    double top_ = 0.0;
    double width_ = 0.0;
    double height_ = 0.0;
    bool operator==(const CameraFinderRect&) const = default;
};

enum class CameraFinderFailure { None, Unavailable, EmptyFinder, InvalidScreen, InvalidCrop, EmptyCrop, ZeroWidth, ZeroHeight };
struct CameraPhotoRequest {
    CameraFinderRect finder;
    CameraFinderRect original;
    double screenWidth = 0.0, screenHeight = 0.0;
    CameraFinderFailure failure = CameraFinderFailure::None;
};
CameraPhotoRequest PrepareCameraPhotoCapture(bool active, const CameraFinderRect& finder,
                                             double screenWidth, double screenHeight);

// 撮影情報の数字の行の上端。枠の下端(finderBottom)と操作説明の上端(hintTop)の真ん中に行の中心を合わせる。
// 間が行の高さより狭いときは、枠に重ならない位置(枠の下端)に置く。座標は同じ画面座標のpx。
double CenterCameraReadoutTop(double finderBottom, double hintTop, double readoutHeight);
CameraFinderRect FitCameraFinder(const CameraFinderRect& available, double outputWidth, double outputHeight);
CameraFinderRect NormalizeCameraFinder(const CameraFinderRect& finder, double screenWidth, double screenHeight);
struct CameraPhotoCrop {
    std::uint32_t left = 0, top = 0, width = 0, height = 0;
    bool operator==(const CameraPhotoCrop&) const = default;
};
CameraPhotoCrop CalculateCameraPhotoCrop(const CameraFinderRect& normalized, std::uint32_t width, std::uint32_t height,
                                         CameraFinderFailure* failure = nullptr);
}
