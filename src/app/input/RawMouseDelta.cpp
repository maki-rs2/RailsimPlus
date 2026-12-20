#include "RawMouseDelta.h"

namespace rs::app::input {
namespace {
// 生のマウス入力の絶対座標は0〜65535で正規化されている。
constexpr double kAbsoluteCoordinateMax = 65535.0;
}

PointerDelta RawMouseDeltaTracker::Track(const RawMouseSample& sample, const RawMouseDesktopSize& desktop) {
    if (!sample.absolute) return {static_cast<double>(sample.x), static_cast<double>(sample.y)};

    const double widthPx = sample.virtualDesktop ? desktop.virtualWidthPx : desktop.primaryWidthPx;
    const double heightPx = sample.virtualDesktop ? desktop.virtualHeightPx : desktop.primaryHeightPx;
    const PointerDelta position{static_cast<double>(sample.x) * widthPx / kAbsoluteCoordinateMax,
                                static_cast<double>(sample.y) * heightPx / kAbsoluteCoordinateMax};
    PointerDelta delta{};
    if (hasBaseline_ && device_ == sample.device) {
        delta = {position.x - position_.x, position.y - position_.y};
    }
    hasBaseline_ = true;
    device_ = sample.device;
    position_ = position;
    return delta;
}

void RawMouseDeltaTracker::Reset() {
    hasBaseline_ = false;
}

} // namespace rs::app::input
