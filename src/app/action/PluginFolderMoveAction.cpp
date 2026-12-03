#include "PluginFolderMoveAction.h"

#include "NotImplementedNotice.h"

namespace rs::app::plugin_folder_move_action {
void MoveToFolder(ToastQueue& queue, std::string_view, std::string_view) {
    NotifyNotImplemented(queue, "plugin_folder_move");
}
} // namespace rs::app::plugin_folder_move_action
