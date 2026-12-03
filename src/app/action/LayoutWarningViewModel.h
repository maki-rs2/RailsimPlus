#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "../../core/LayoutWarning.h"

namespace rs::app {

class Localization;

// 未登録の文字列はそのまま返すため、古い警告の本文も表示できる。
std::string LayoutWarningSummaryText(std::string_view summary, const Localization& localization);
// 警告の詳細の中の対象の印(rs::core::LayoutWarningSubject)を、今の言語の文言に置き換える。
std::string LayoutWarningDetailText(std::string_view detail, const Localization& localization);

struct LayoutWarningGroup {
    std::string summary;
    std::vector<std::string> details;
};

struct LayoutWarningRow {
    std::string text;
    bool heading = false;
    bool operator==(const LayoutWarningRow&) const = default;
};

// トースト1件。missingPluginsは不足プラグインの通知。
struct LayoutWarningToast {
    std::string text;
    bool missingPlugins = false;
    bool operator==(const LayoutWarningToast&) const = default;
};

// 警告の一覧に出す警告か(不足プラグインの一覧に出るものは除く)。
bool IsListedLayoutWarning(const rs::core::LayoutWarning& warning, bool visible);
std::size_t CountLayoutWarnings(const std::vector<rs::core::LayoutWarning>& warnings, bool visible);

// 同数のグループは最初に現れた順を保つ。
std::vector<LayoutWarningGroup> GroupLayoutWarnings(const std::vector<rs::core::LayoutWarning>& warnings,
                                                   bool visible);
// missingPluginCountは不足プラグインの一覧の行数。1件以上なら先頭に1件出す。全部で最大4件。
std::vector<LayoutWarningToast> BuildLayoutWarningToasts(const std::vector<rs::core::LayoutWarning>& warnings,
                                                        std::size_t missingPluginCount,
                                                        const Localization& localization);
std::vector<LayoutWarningRow> BuildLayoutWarningRows(const std::vector<rs::core::LayoutWarning>& warnings,
                                                    bool visible, const Localization& localization);
std::string LayoutWarningClipboardText(const std::vector<LayoutWarningRow>& rows);

} // namespace rs::app
