//
// MainWindowDragCursor.cpp - カメラのドラッグ中にカーソルを隠して中心へ固定する処理
//
#include "MainWindow.h"
#include <windowsx.h>

namespace rs::app {

void MainWindow::KeepDragCursorAtCenter() {
    RECT client{};
    GetClientRect(hwnd_, &client);
    POINT center{(client.left + client.right) / 2, (client.top + client.bottom) / 2};
    if (!dragCursorLocked_) {
        if (!GetCursorPos(&dragCursorRestore_)) return;
        dragCursorLocked_ = true;
        SetCursor(nullptr);
    }
    // カメラは今の位置との差で動かし終えているので、基準を中心へ置いてからカーソルを戻す。
    camera_->SetDragPosition(center.x, center.y);
    ClientToScreen(hwnd_, &center);
    SetCursorPos(center.x, center.y);
}

POINT MainWindow::DragCursorClientPos(LPARAM lp) const {
    POINT cursor{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    // カーソルを中央へ戻した後も、戻す前の座標の通知が遅れて届くことがある。その座標で差を取ると
    // 「古い位置−中央」が一度に入って視点が飛ぶので、固定中は今のカーソル位置を読み直す。
    if (dragCursorLocked_ && GetCursorPos(&cursor)) ScreenToClient(hwnd_, &cursor);
    return cursor;
}

void MainWindow::ReleaseDragCursor() {
    if (!dragCursorLocked_) return;
    dragCursorLocked_ = false;
    SetCursorPos(dragCursorRestore_.x, dragCursorRestore_.y);
    SetCursor(LoadCursor(nullptr, IDC_ARROW));
}

} // namespace rs::app
