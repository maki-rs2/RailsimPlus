#include "CameraScreenAction.h"
#include <optional>
#include <string>
#include <vector>

#include "NotImplementedNotice.h"
#include "../camera/PhotoCamera.h"
#include "../workspace/CameraScreenPresentation.h"

namespace rs::app::camera_screen_action {
void TakePhoto(workspace::CameraScreenPresentation& screen) { screen.RequestPhoto(); }
bool FocusAtDepth(workspace::CameraScreenPresentation& screen, double depthM) {
    const std::size_t index = static_cast<std::size_t>(workspace::CameraScreenParameter::FocusDistance);
    if (index >= screen.fields_.size()) return false;
    // 段に丸めず、押した所の深度そのものに合わせる。
    return SetFocusDistanceM(screen.fields_[index], depthM);
}
void GoToBookmark(ToastQueue& queue, int) { NotifyNotImplemented(queue, "ブックマークへの移動"); }
void AddBookmark(ToastQueue& queue) { NotifyNotImplemented(queue, "カメラブックマークの追加"); }
void RenameBookmark(ToastQueue& queue, int, std::string_view) { NotifyNotImplemented(queue, "カメラブックマーク名の変更"); }
void DeleteBookmark(ToastQueue& queue, int) { NotifyNotImplemented(queue, "カメラブックマークの削除"); }
}
