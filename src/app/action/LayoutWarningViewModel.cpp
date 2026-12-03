#include "LayoutWarningViewModel.h"

#include <algorithm>
#include <format>
#include <unordered_map>

#include "../locale/Localization.h"

namespace rs::app {

std::string LayoutWarningSummaryText(std::string_view summary, const Localization& localization) {
    return localization.Text(summary);
}

std::string LayoutWarningDetailText(std::string_view detail, const Localization& localization) {
    constexpr std::string_view kMarker = "{layout.subject.";
    std::string text;
    std::size_t cursor = 0;
    while (cursor < detail.size()) {
        const std::size_t open = detail.find(kMarker, cursor);
        const std::size_t bar = open == std::string_view::npos ? open : detail.find('|', open);
        if (bar == std::string_view::npos || detail.find('}', open) < bar) {
            text.append(detail.substr(cursor));
            break;
        }
        // 値は '\' を前に付けた文字をそのまま読み、前に '\' の無い '}' で終える(LayoutWarningSubject)。
        std::string value;
        std::size_t close = bar + 1;
        for (; close < detail.size() && detail[close] != '}'; ++close) {
            if (detail[close] == '\\' && close + 1 < detail.size()) ++close;
            value += detail[close];
        }
        if (close >= detail.size()) {
            text.append(detail.substr(cursor));
            break;
        }
        text.append(detail.substr(cursor, open - cursor));
        const std::string_view key = detail.substr(open + 1, bar - open - 1);
        text += ExpandLocalizedText(localization.Text(key), {{"{value}", value}});
        cursor = close + 1;
    }
    return text;
}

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
        const std::string summary = LayoutWarningSummaryText(group.summary, localization);
        if (index < individualToastLimit) {
            toasts.push_back({std::vformat(localization.Text("layout.warning.toast"),
                                          std::make_format_args(summary, count)), false});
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
        const std::string summary = LayoutWarningSummaryText(group.summary, localization);
        rows.push_back({std::vformat(localization.Text("layout.warning.group"),
                                   std::make_format_args(summary, count)), true});
        for (const std::string& detail : group.details) {
            if (!detail.empty()) rows.push_back({LayoutWarningDetailText(detail, localization), false});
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
