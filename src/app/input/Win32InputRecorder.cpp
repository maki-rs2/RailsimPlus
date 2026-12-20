#include "Win32InputRecorder.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <iterator>

#include <windowsx.h>

#include "InputSource.h"

namespace rs::app::input {
namespace {

// InputKeyの並びと1対1で対応させる(添字で引くため順序を崩さないこと)。
constexpr int kVirtualKeys[] = {'W',       'A',      'S',      'D',     'Z',      'Y',     'R',
                                VK_DELETE, VK_ESCAPE, VK_UP,   VK_DOWN, VK_SPACE, VK_F12,
                                VK_LEFT,   VK_RIGHT,
                                VK_F1,     VK_F2,    VK_F3,    VK_F4,   VK_F5,
                                'Q',       'E',      VK_F11, 'X', VK_RETURN, VK_BACK};
static_assert(std::size(kVirtualKeys) == static_cast<std::size_t>(InputKey::Count),
              "kVirtualKeysはInputKeyの全要素と対応していること");

// ウィンドウの外にポインタがあり、位置が分からないときの値。
constexpr float kPointerUnknown = -FLT_MAX;

int KeyIndex(WPARAM virtualKey) {
    const int* const found = std::find(std::begin(kVirtualKeys), std::end(kVirtualKeys), static_cast<int>(virtualKey));
    return found != std::end(kVirtualKeys) ? static_cast<int>(found - std::begin(kVirtualKeys)) : -1;
}

bool KeyHeld(int virtualKey) { return (GetKeyState(virtualKey) & 0x8000) != 0; }

// 前面にあるのがこのウィンドウ(またはその子)か。
bool AppFocused(HWND hwnd) {
    const HWND foreground = GetForegroundWindow();
    return hwnd != nullptr && (foreground == hwnd || IsChild(foreground, hwnd));
}

} // namespace

bool Win32InputRecorder::RegisterRelativeMouse(HWND hwnd) {
    hwnd_ = hwnd;
    // Generic Desktop / Mouse。通常のボタン・ホイールのメッセージも引き続き使う。
    const RAWINPUTDEVICE mouse{0x01, 0x02, 0, hwnd};
    return RegisterRawInputDevices(&mouse, 1, sizeof(mouse)) != FALSE;
}

void Win32InputRecorder::SetRelativeMouseActive(bool active) {
    if (relativeMouseActive_ == active) return;
    relativeMouseActive_ = active;
    RECT client{};
    GetClientRect(hwnd_, &client);
    POINT origin{client.left, client.top};
    ClientToScreen(hwnd_, &origin);
    RECT screen{origin.x, origin.y, origin.x + client.right, origin.y + client.bottom};
    if (active) {
        ResetRawMouseBaseline();
        ClipCursor(&screen);
        SetCursor(nullptr);
    } else {
        ClipCursor(nullptr);
        SetCursorPos((screen.left + screen.right) / 2, (screen.top + screen.bottom) / 2);
        SetCursor(LoadCursor(nullptr, IDC_ARROW));
    }
    relativeDelta_ = {};
    relativeTravel_ = 0.0;
}

void Win32InputRecorder::OnMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    hwnd_ = hwnd;
    lastRawMouseDelta_ = {};
    switch (msg) {
    case WM_INPUT: {
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) ==
            static_cast<UINT>(-1)) break;
        if (raw.header.dwType != RIM_TYPEMOUSE) break;
        const RawMouseSample sample{reinterpret_cast<std::uintptr_t>(raw.header.hDevice),
                                    (raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) != 0,
                                    (raw.data.mouse.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0,
                                    raw.data.mouse.lLastX, raw.data.mouse.lLastY};
        const RawMouseDesktopSize desktop{static_cast<double>(GetSystemMetrics(SM_CXSCREEN)),
                                           static_cast<double>(GetSystemMetrics(SM_CYSCREEN)),
                                           static_cast<double>(GetSystemMetrics(SM_CXVIRTUALSCREEN)),
                                           static_cast<double>(GetSystemMetrics(SM_CYVIRTUALSCREEN))};
        lastRawMouseDelta_ = rawMouseDeltaTracker_.Track(sample, desktop);
        if (relativeMouseActive_) {
            relativeDelta_.x += lastRawMouseDelta_.x;
            relativeDelta_.y += lastRawMouseDelta_.y;
            relativeTravel_ += std::hypot(lastRawMouseDelta_.x, lastRawMouseDelta_.y);
        }
        break;
    }
    case WM_MOUSEMOVE:
        if (!pointerInside_) {
            TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0};
            pointerInside_ = TrackMouseEvent(&track) != FALSE;
        }
        pointerX_ = static_cast<float>(GET_X_LPARAM(lp));
        pointerY_ = static_cast<float>(GET_Y_LPARAM(lp));
        break;
    case WM_MOUSELEAVE:
        pointerInside_ = false;
        pointerX_ = kPointerUnknown;
        pointerY_ = kPointerUnknown;
        break;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: OnButton(hwnd, PointerButton::Left, true); break;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: OnButton(hwnd, PointerButton::Right, true); break;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: OnButton(hwnd, PointerButton::Middle, true); break;
    case WM_LBUTTONUP: OnButton(hwnd, PointerButton::Left, false); break;
    case WM_RBUTTONUP: OnButton(hwnd, PointerButton::Right, false); break;
    case WM_MBUTTONUP: OnButton(hwnd, PointerButton::Middle, false); break;
    case WM_MOUSEWHEEL:
        wheelSteps_ += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / static_cast<float>(WHEEL_DELTA);
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP: {
        // Altを押している間のキーはWM_SYS*で届くので、通常のキーと同じに扱う。
        const int index = KeyIndex(wp);
        if (index < 0) break;
        const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        keyDown_[index] = down;
        if (down) keyPressedSincePump_[index] = true;
        break;
    }
    case WM_CAPTURECHANGED:
        // ほかのウィンドウへ捕捉が移ると離した通知が届かないので、ボタンは離した扱いにする
        // (押したままの扱いが残ると、次に押したときに捕捉し直さない)。
        if (reinterpret_cast<HWND>(lp) != hwnd) buttonDown_.fill(false);
        break;
    case WM_KILLFOCUS:
        // 離したメッセージが届かないので、押していたものはすべて離した扱いにする。
        ReleaseAll();
        break;
    default:
        break;
    }
}

void Win32InputRecorder::OnButton(HWND hwnd, PointerButton button, bool down) {
    const std::size_t index = static_cast<std::size_t>(button);
    if (down) {
        // ウィンドウの外で離してもWM_*BUTTONUPが届くように、最初のボタンでマウスを捕まえる。
        if (!AnyButtonDown() && GetCapture() == nullptr) SetCapture(hwnd);
        buttonDown_[index] = true;
        buttonPressedSincePump_[index] = true;
        return;
    }
    buttonDown_[index] = false;
    if (!AnyButtonDown() && GetCapture() == hwnd) ReleaseCapture();
}

void Win32InputRecorder::ReleaseAll() {
    ResetRawMouseBaseline();
    keyDown_.fill(false);
    keyPressedSincePump_.fill(false);
    buttonDown_.fill(false);
    buttonPressedSincePump_.fill(false);
    relativeDelta_ = {};
    relativeTravel_ = 0.0;
}

bool Win32InputRecorder::AnyButtonDown() const {
    return std::any_of(buttonDown_.begin(), buttonDown_.end(), [](bool down) { return down; });
}

void Win32InputRecorder::Pump(InputSource& source, double dtSeconds) {
    const bool focused = AppFocused(hwnd_);
    // ポインタが外へ出ても、前面にいる間はカーソルの位置を追う(ウィンドウの端をまたぐドラッグのため)。
    if (!pointerInside_ && focused) {
        POINT cursor{};
        if (GetCursorPos(&cursor) && ScreenToClient(hwnd_, &cursor)) {
            pointerX_ = static_cast<float>(cursor.x);
            pointerY_ = static_cast<float>(cursor.y);
        }
    }

    source.BeginFrame(dtSeconds);
    source.PushPointerMove(pointerX_, pointerY_);
    // クリック・ダブルクリック・ドラッグのエッジ判定はInputSource側が持つ。ここは押下状態を流すだけにする。
    for (std::size_t index = 0; index < kButtonCount; ++index) {
        if (buttonDown_[index] || buttonPressedSincePump_[index])
            source.PushPointerButton(static_cast<PointerButton>(index), true);
    }
    source.PushPointerDelta(relativeDelta_.x, relativeDelta_.y, relativeTravel_);
    for (std::size_t index = 0; index < kButtonCount; ++index) {
        if (!buttonDown_[index] && !buttonPressedSincePump_[index])
            source.PushPointerButton(static_cast<PointerButton>(index), false);
    }
    for (std::size_t index = 0; index < kKeyCount; ++index) {
        source.PushKey(static_cast<InputKey>(index), keyDown_[index] || keyPressedSincePump_[index]);
    }
    source.PushWheel(wheelSteps_);
    source.SetModifiers(focused ? KeyModifiers{KeyHeld(VK_CONTROL), KeyHeld(VK_SHIFT), KeyHeld(VK_MENU)}
                                : KeyModifiers{});
    // UIの捕捉はRmlUi側の判定を呼び出し側が入れる。
    source.SetUiCapture(false, false);

    keyPressedSincePump_.fill(false);
    buttonPressedSincePump_.fill(false);
    wheelSteps_ = 0.0f;
    relativeDelta_ = {};
    relativeTravel_ = 0.0;
}

} // namespace rs::app::input
