#include "HelpAction.h"

#include "NotImplementedNotice.h"

namespace rs::app::help_action {
void OpenTutorial(ToastQueue& queue) { NotifyNotImplemented(queue, "tutorial_open"); }
void OpenHelp(ToastQueue& queue) { NotifyNotImplemented(queue, "help_open"); }
} // namespace rs::app::help_action
