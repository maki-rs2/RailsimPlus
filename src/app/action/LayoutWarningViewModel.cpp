#include "LayoutWarningViewModel.h"

#include <algorithm>
#include <format>
#include <unordered_map>

#include "../locale/Localization.h"

namespace rs::app {

bool IsListedLayoutWarning(const rs::core::LayoutWarning& warning, bool visible) {
    return !warning.missingPluginFolder && warning.visible == visible;
}

std::size_t CountLayoutWarnings(const std::vector<rs::core::LayoutWarning>& warnings, bool visible) {
    return static_cast<std::size_t>(std::count_if(warnings.begin(), warnings.end(),
        [visible](const rs::core::LayoutWarning& warning) { return IsListedLayoutWarning(warning, visible); }));
}

std::vector<LayoutWarningGroup> GroupLayoutWarnings(const std::vector<rs::core::LayoutWarning>& warnings,
                                                   bool visible) {
    std::vector<LayoutWarningGroup> groups;
    std::unordered_map<std::string, std::size_t> indices;
    for (const rs::core::LayoutWarning& warning : warnings) {
        if (!IsListedLayoutWarning(warning, visible)) continue;
        const auto [entry, inserted] = indices.try_emplace(warning.summary, groups.size());
        if (inserted) groups.push_back({warning.summary, {}});
        groups[entry->second].details.push_back(warning.detail);
    }
    std::stable_sort(groups.begin(), groups.end(), [](const LayoutWarningGroup& a, const LayoutWarningGroup& b) {
        return a.details.size() > b.details.size();
    });
    return groups;
}

std::vector<LayoutWarningToast> BuildLayoutWarningToasts(const std::vector<rs::core::LayoutWarning>& warnings,
                                                        std::size_t missingPluginCount,
                                                        const Localization& localization) {
    const std::vector<LayoutWarningGroup> groups = GroupLayoutWarnings(warnings, true);
    // 全部で4件まで。不足プラグインの通知が1枠使い、残りの枠の最後を「ほか」にまとめる。
    constexpr std::size_t kToastLimit = 4;
    std::vector<LayoutWarningToast> toasts;
    if (missingPluginCount > 0) {
        toasts.push_back({std::vformat(localization.Text("layout.warning.missing_toast"),
                                      std::make_format_args(missingPluginCount)), true});
    }
    const std::size_t individualToastLimit = kToastLimit - 1 - toasts.size();
    std::size_t otherCount = 0;
    for (std::size_t index = 0; index < groups.size(); ++index) {
        const LayoutWarningGroup& group = groups[index];
        const std::size_t count = group.details.size();
        if (index < individualToastLimit) {
            toasts.push_back({std::vformat(localization.Text("layout.warning.toast"),
                                          std::make_format_args(group.summary, count)), false});
        } else {
            otherCount += count;
        }
    }
    if (otherCount > 0) {
        toasts.push_back({std::vformat(localization.Text("layout.warning.others"), std::make_format_args(otherCount)),
                          false});
    }
    return toasts;
}

std::vector<LayoutWarningRow> BuildLayoutWarningRows(const std::vector<rs::core::LayoutWarning>& warnings,
                                                    bool visible, const Localization& localization) {
    std::vector<LayoutWarningRow> rows;
    for (const LayoutWarningGroup& group : GroupLayoutWarnings(warnings, visible)) {
        const std::size_t count = group.details.size();
        rows.push_back({std::vformat(localization.Text("layout.warning.group"),
                                   std::make_format_args(group.summary, count)), true});
        for (const std::string& detail : group.details) {
            if (!detail.empty()) rows.push_back({detail, false});
        }
    }
    return rows;
}

std::string LayoutWarningClipboardText(const std::vector<LayoutWarningRow>& rows) {
    std::string text;
    for (const LayoutWarningRow& row : rows) {
        if (row.heading && !text.empty()) text += '\n';
        text += row.heading ? row.text : "  " + row.text;
        text += '\n';
    }
    return text;
}

} // namespace rs::app
