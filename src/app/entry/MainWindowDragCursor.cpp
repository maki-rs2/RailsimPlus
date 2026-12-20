//
// MainWindowDragCursor.cpp - カメラのマウス入力とドラッグ中のカーソル固定
//
#include "MainWindow.h"
#include <windowsx.h>

namespace rs::app {

void MainWindow::LockDragCursor() {
    if (dragCursorLocked_) return;
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return;
    const RECT area{cursor.x, cursor.y, cursor.x + 1, cursor.y + 1};
    if (!ClipCursor(&area)) return;
    SetCursor(nullptr);
    inputRecorder_.ResetRawMouseBaseline();
    dragCursorLocked_ = true;
}

void MainWindow::ReleaseDragCursor() {
    if (!dragCursorLocked_) return;
    dragCursorLocked_ = false;
    ClipCursor(nullptr);
    SetCursor(LoadCursor(nullptr, IDC_ARROW));
}

void MainWindow::ApplyRawPointerDelta() {
    if (!dragCursorLocked_ || (cabinCamera_ != nullptr && cabinCamera_->active) || !camera_->PointerDragging()) return;
    const input::KeyModifiers modifiers{(GetKeyState(VK_CONTROL) & 0x8000) != 0,
                                         (GetKeyState(VK_SHIFT) & 0x8000) != 0,
                                         (GetKeyState(VK_MENU) & 0x8000) != 0};
    const input::PointerDelta delta = inputRecorder_.LastRawMouseDelta();
    camera_->ApplyPointerDragDelta(delta.x, delta.y,
                                  input::MatchesPointerBinding(input::PointerAction::CameraDash, modifiers));
}

LRESULT MainWindow::HandlePointerMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    using input::PointerAction;
    using input::PointerButton;
    const bool uiCapturesPointer = inputSource_ != nullptr && !inputSource_->AllowsPointer(input::InputContext::View);
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: {
        if (IsLayingPointerActive()) return 0;
        const PointerButton button = msg == WM_LBUTTONDOWN ? PointerButton::Left :
                                     msg == WM_RBUTTONDOWN ? PointerButton::Right : PointerButton::Middle;
        const input::KeyModifiers modifiers{(GetKeyState(VK_CONTROL) & 0x8000) != 0,
                                             (GetKeyState(VK_SHIFT) & 0x8000) != 0,
                                             (GetKeyState(VK_MENU) & 0x8000) != 0};
        if (uiCapturesPointer) return 0;
        const bool cabinActive = cabinCamera_ != nullptr && cabinCamera_->active;
        if (button == input::GetPointerBinding(PointerAction::CameraRotate).button &&
            input::MatchesPointerBinding(PointerAction::CameraRotate, modifiers)) {
            if (cabinActive) cabinCamera_->OnRightDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            else camera_->OnRightDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
            SetCapture(hwnd);
        }
        if (button == input::GetPointerBinding(PointerAction::CameraHeight).button) {
            const bool heightHeld = input::MatchesPointerBinding(PointerAction::CameraHeight, modifiers);
            const bool started = cabinActive
                ? cabinCamera_->OnLeftDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), heightHeld)
                : camera_->OnLeftDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), heightHeld);
            if (started) SetCapture(hwnd);
        }
        // 中ドラッグの基準点の移動は俯瞰カメラだけ。垂直にするキーは高さ調節と同じ。
        if (!cabinActive && button == input::GetPointerBinding(PointerAction::CameraPan).button) {
            const bool verticalHeld = input::MatchesPointerBinding(PointerAction::CameraHeight, modifiers);
            if (camera_->OnMiddleDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp), verticalHeld)) SetCapture(hwnd);
        }
        if (!cabinActive && camera_->PointerDragging()) LockDragCursor();
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
        const PointerButton button = msg == WM_LBUTTONUP ? PointerButton::Left :
                                     msg == WM_RBUTTONUP ? PointerButton::Right : PointerButton::Middle;
        if (button == input::GetPointerBinding(PointerAction::CameraRotate).button) {
            camera_->OnRightUp();
            if (cabinCamera_ != nullptr) cabinCamera_->OnRightUp();
        }
        if (button == input::GetPointerBinding(PointerAction::CameraHeight).button) {
            if (cabinCamera_ != nullptr && cabinCamera_->active) cabinCamera_->OnLeftUp();
            else camera_->OnLeftUp();
        }
        if (button == input::GetPointerBinding(PointerAction::CameraPan).button) camera_->OnMiddleUp();
        // ほかのボタンでドラッグが続いている間は捕捉を外さない(外すと、画面外で離した通知が届かない)。
        if ((wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON)) == 0 && GetCapture() == hwnd) ReleaseCapture();
        if (!camera_->PointerDragging()) ReleaseDragCursor();
        return 0;
    }
    case WM_MOUSEMOVE:
        if (IsLayingPointerActive()) return 0;
        if (cabinCamera_ != nullptr && cabinCamera_->active) {
            cabinCamera_->OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        } else if (!dragCursorLocked_) {
            const input::KeyModifiers modifiers{(wp & MK_CONTROL) != 0, (wp & MK_SHIFT) != 0, false};
            camera_->OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp),
                                 input::MatchesPointerBinding(PointerAction::CameraDash, modifiers));
            if (camera_->PointerDragging()) LockDragCursor();
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (!uiCapturesPointer) {
            const float wheelSteps = float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA;
            const input::KeyModifiers modifiers{(GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) != 0,
                                                 (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) != 0, false};
            const bool shiftDown = input::MatchesPointerBinding(PointerAction::CameraFov, modifiers);
            const bool ctrlDown = input::MatchesPointerBinding(PointerAction::EditorHeight, modifiers);
            if (ctrlDown && ctrlWheelHandler_ && ctrlWheelHandler_(wheelSteps)) {
                // 高さ調整が受け取った(カメラのズームへは回さない)。
            } else if (shiftDown && fovWheelHandler_ && fovWheelHandler_(wheelSteps)) {
                // ファインダー中は、焦点距離の欄が受け取った。
            } else {
                camera_->OnWheel(wheelSteps, shiftDown);
            }
        }
        return 0;
    }
    return 0;
}

} // namespace rs::app
