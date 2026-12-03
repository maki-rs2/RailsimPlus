#include "PluginBrowserCardSizeAction.h"

namespace rs::app {

bool PluginBrowserCardSizeAction::SetListView(bool enabled) {
    if (userSettings_.browserListView == enabled) return false;
    userSettings_.browserListView = enabled;
    SaveUserSettingsOrWarn(userSettings_, "Failed to save user settings: context=SetListView");
    return true;
}

bool PluginBrowserCardSizeAction::Set(plugin_browser::BrowserCardSize size) {
    if (userSettings_.browserCardSize == size) return false;
    userSettings_.browserCardSize = size;
    SaveUserSettingsOrWarn(userSettings_, "Failed to save user settings: context=Set");
    return true;
}

} // namespace rs::app
