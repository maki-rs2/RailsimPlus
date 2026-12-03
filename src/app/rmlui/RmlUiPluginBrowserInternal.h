#pragma once

#include <cstddef>
#include <optional>

#include <RmlUi/Core/Types.h>

#include "RmlUiDataEventArgs.h"
#include "../plugin_browser/PluginBrowserService.h"

namespace rs::app::rmlui {

// プラグインブラウザのビューを複数の.cppに分けたときに共有するバインド名と補助。
inline constexpr const char* kSceneryXKey = "sceneryX";
inline constexpr const char* kSceneryYKey = "sceneryY";
inline constexpr const char* kSceneryZKey = "sceneryZ";
inline constexpr const char* kSceneryYawKey = "sceneryYaw";
inline constexpr const char* kSceneryPitchKey = "sceneryPitch";
inline constexpr const char* kSceneryRollKey = "sceneryRoll";
// 一覧・カード・状態表示のバインド名。
inline constexpr const char* kSortByAuthorKey = "browserSortByAuthor";
inline constexpr const char* kSortDescendingKey = "browserSortDescending";
inline constexpr const char* kFilterOptionsKey = "browserFilterOptions";
inline constexpr const char* kFilterActiveKey = "browserFilterActive";
inline constexpr const char* kBrowserCardsKey = "browserCards";
inline constexpr const char* kTopSpaceKey = "browserTopSpace";
inline constexpr const char* kBottomSpaceKey = "browserBottomSpace";
inline constexpr const char* kStatusKey = "browserStatus";
inline constexpr const char* kScanningKey = "browserScanning";
inline constexpr const char* kDetailKey = "browserDetail";
inline constexpr const char* kCardWidthKey = "browserCardWidth";
inline constexpr const char* kThumbHeightKey = "browserThumbHeight";
inline constexpr const char* kNameFontSizeKey = "browserCardNameFontSize";
inline constexpr const char* kAuthorFontSizeKey = "browserCardAuthorFontSize";
inline constexpr const char* kHoverNameKey = "browserHoverName";
inline constexpr const char* kHoverDetailKey = "browserHoverDetail";
inline constexpr const char* kTabsKey = "browserTabs";
inline constexpr const char* kMixedValue = "common.mixed_values";

// イベント引数の先頭(カードのid)をカタログの添字として読む。範囲外はnullopt。
inline std::optional<plugin_browser::EntryId> ReadEntryId(const Rml::VariantList& arguments, const plugin_browser::PluginBrowserService& service) {
    const int id = FirstEventArgument<int>(arguments, -1);
    if (id < 0 || static_cast<std::size_t>(id) >= service.Catalog().Entries().size()) return std::nullopt;
    return static_cast<plugin_browser::EntryId>(id);
}

} // namespace rs::app::rmlui
