#include "PluginBrowserCardSizeAction.h"

namespace rs::app {

bool PluginBrowserCardSizeAction::Set(plugin_browser::BrowserCardSize size) {
    if (userSettings_.browserCardSize == size) return false;
    userSettings_.browserCardSize = size;
    SaveUserSettingsOrWarn(userSettings_, "ユーザー設定の保存に失敗しました(プラグインブラウザのカードサイズの変更後)");
    return true;
}

} // namespace rs::app
