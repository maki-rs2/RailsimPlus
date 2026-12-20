//
// RawMouseDelta.h - 生のマウス入力(相対・絶対の両方)から、1件ごとの移動量を出す
//
// 絶対座標で届く入力(リモートデスクトップやペンタブのマウス模擬など)は、前回の位置との差を移動量にする。
// Win32のメッセージには触れず、読み取りはWin32InputRecorderが行う。
//
#pragma once

#include <cstdint>

#include "InputTypes.h"

namespace rs::app::input {

struct RawMouseSample {
    std::uintptr_t device = 0;
    bool absolute = false;
    bool virtualDesktop = false;
    std::int32_t x = 0;
    std::int32_t y = 0;
};

struct RawMouseDesktopSize {
    double primaryWidthPx = 0.0;
    double primaryHeightPx = 0.0;
    double virtualWidthPx = 0.0;
    double virtualHeightPx = 0.0;
};

class RawMouseDeltaTracker {
public:
    PointerDelta Track(const RawMouseSample& sample, const RawMouseDesktopSize& desktop);
    void Reset();

private:
    bool hasBaseline_ = false;
    std::uintptr_t device_ = 0;
    PointerDelta position_{};
};

} // namespace rs::app::input
