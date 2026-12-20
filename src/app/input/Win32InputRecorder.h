//
// Win32InputRecorder.h - Win32のウィンドウメッセージから入力の状態を記録し、InputSourceへ流すデバイス境界
//
// 入力の読み取りでWin32メッセージに触れてよいのはこのクラスだけ。MainWindowのWndProcが、
// RmlUiに消費されなかったメッセージをOnMessageへ渡し、フレームループが毎フレーム1回Pumpを呼ぶ。
//
#pragma once

#include <array>
#include <cstddef>

#include <windows.h>

#include "InputTypes.h"
#include "RawMouseDelta.h"

namespace rs::app::input {

class InputSource;

class Win32InputRecorder {
public:
    // RmlUiが消費しなかったメッセージをすべて渡す。メッセージ自体は消費しない(呼び出し側は処理を続ける)。
    void OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    // 毎フレーム1回、前のPumpから記録した状態をsourceへ流す。
    void Pump(InputSource& source, double dtSeconds);
    bool RegisterRelativeMouse(HWND hwnd);
    void SetRelativeMouseActive(bool active);
    bool RelativeMouseActive() const { return relativeMouseActive_; }
    PointerDelta LastRawMouseDelta() const { return lastRawMouseDelta_; }
    void ResetRawMouseBaseline() { rawMouseDeltaTracker_.Reset(); }

private:
    static constexpr std::size_t kKeyCount = static_cast<std::size_t>(InputKey::Count);
    static constexpr std::size_t kButtonCount = static_cast<std::size_t>(PointerButton::Count);

    void OnButton(HWND hwnd, PointerButton button, bool down);
    void ReleaseAll();
    bool AnyButtonDown() const;

    HWND hwnd_ = nullptr;
    std::array<bool, kKeyCount> keyDown_{};
    // 前のPumpから押されたか。押して離すまでが1フレームに収まっても、そのフレームは押下として流す
    // (押下のエッジを落とさないため)。
    std::array<bool, kKeyCount> keyPressedSincePump_{};
    std::array<bool, kButtonCount> buttonDown_{};
    std::array<bool, kButtonCount> buttonPressedSincePump_{};
    float pointerX_ = 0.0f;
    float pointerY_ = 0.0f;
    // ポインタがクライアント領域の中にあるか(WM_MOUSELEAVEの通知を頼んでいる間だけ真)。
    bool pointerInside_ = false;
    float wheelSteps_ = 0.0f;
    bool relativeMouseActive_ = false;
    RawMouseDeltaTracker rawMouseDeltaTracker_;
    PointerDelta lastRawMouseDelta_{};
    PointerDelta relativeDelta_{};
    double relativeTravel_ = 0.0;
};

} // namespace rs::app::input
