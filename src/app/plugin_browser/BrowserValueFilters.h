#pragma once

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "BrowserKindCatalog.h"
#include "../../plugins/load/PluginCatalogFacts.h"

namespace rs::app::plugin_browser {

struct PluginCatalogEntry;

enum class BrowserFilterAxis { Gauge, Spanning, Supported, Stoppable, Sound, Cabin, Used, Pbr, Sidecar };

struct BrowserFilterValue {
    BrowserFilterAxis axis;
    int value;
    bool operator==(const BrowserFilterValue&) const = default;
};

struct BrowserFilterAxisTraits {
    BrowserFilterAxis axis;
    const char* key;
    const char* label;
    const char* unit;
    std::uint32_t kinds;
    int rs::legacy_plugin::PluginCatalogFacts::*number;
    bool rs::legacy_plugin::PluginCatalogFacts::*flag;
    const char* yes;
    const char* no;
};

constexpr std::uint32_t KindBit(BrowserKind kind) { return 1u << static_cast<unsigned>(kind); }
inline constexpr std::uint32_t kAllFilterKinds = (1u << kBrowserKindCount) - 1;
inline constexpr BrowserFilterAxisTraits kBrowserFilterAxes[] = {
    {BrowserFilterAxis::Gauge, "gauge", "browser.filter.gauge", "mm",
     KindBit(BrowserKind::Rail) | KindBit(BrowserKind::Tie) | KindBit(BrowserKind::Girder),
     &rs::legacy_plugin::PluginCatalogFacts::gaugeMm, nullptr, nullptr, nullptr},
    {BrowserFilterAxis::Spanning, "spanning", "browser.filter.spanning", "browser.filter.tracks",
     KindBit(BrowserKind::Girder) | KindBit(BrowserKind::Pier),
     &rs::legacy_plugin::PluginCatalogFacts::spanningTracks, nullptr, nullptr, nullptr},
    {BrowserFilterAxis::Supported, "supported", "browser.filter.supported", "browser.filter.tracks", KindBit(BrowserKind::Pole),
     &rs::legacy_plugin::PluginCatalogFacts::supportedTracks, nullptr, nullptr, nullptr},
    {BrowserFilterAxis::Stoppable, "stoppable", "browser.filter.stoppable", "", KindBit(BrowserKind::Station),
     nullptr, &rs::legacy_plugin::PluginCatalogFacts::stoppable, "browser.filter.yes", "browser.filter.no"},
    {BrowserFilterAxis::Sound, "sound", "browser.filter.sound", "", kAllFilterKinds,
     nullptr, &rs::legacy_plugin::PluginCatalogFacts::sound, "browser.filter.yes", "browser.filter.no"},
    {BrowserFilterAxis::Cabin, "cabin", "browser.filter.cabin", "", KindBit(BrowserKind::Train),
     nullptr, &rs::legacy_plugin::PluginCatalogFacts::cabin, "browser.filter.front_car", "browser.filter.middle_car"},
    {BrowserFilterAxis::Used, "used", "browser.filter.used", "", kAllFilterKinds,
     nullptr, nullptr, "browser.filter.in_use", "browser.filter.unused"},
    {BrowserFilterAxis::Pbr, "pbr", "browser.filter.pbr", "", kAllFilterKinds,
     nullptr, &rs::legacy_plugin::PluginCatalogFacts::pbr, "browser.filter.yes", "browser.filter.no"},
    {BrowserFilterAxis::Sidecar, "sidecar", "browser.filter.sidecar", "", kAllFilterKinds & ~KindBit(BrowserKind::Signal),
     nullptr, &rs::legacy_plugin::PluginCatalogFacts::sidecar, "browser.filter.yes", "browser.filter.no"},
};

inline const BrowserFilterAxisTraits& GetFilterAxis(BrowserFilterAxis axis) {
    return kBrowserFilterAxes[static_cast<std::size_t>(axis)];
}

inline std::string FilterValueKey(BrowserFilterValue filter) {
    return std::string(GetFilterAxis(filter.axis).key) + ":" + std::to_string(filter.value);
}

inline std::optional<BrowserFilterValue> ParseFilterValue(std::string_view key) {
    const std::size_t separator = key.find(':');
    if (separator == std::string_view::npos) return std::nullopt;
    for (const BrowserFilterAxisTraits& axis : kBrowserFilterAxes) {
        if (key.substr(0, separator) != axis.key) continue;
        int value = 0;
        const std::string_view text = key.substr(separator + 1);
        const std::from_chars_result parsed = std::from_chars(text.data(), text.data() + text.size(), value);
        if (parsed.ec == std::errc() && parsed.ptr == text.data() + text.size() &&
            (axis.number != nullptr ? value > 0 : value == 0 || value == 1)) return BrowserFilterValue{axis.axis, value};
    }
    return std::nullopt;
}

inline bool FilterAxisAvailable(const BrowserFilterAxisTraits& axis, std::uint32_t kinds) {
    return (axis.kinds & kinds) != 0;
}

int FilterAxisValue(const BrowserFilterAxisTraits& axis, const PluginCatalogEntry& entry, bool used);

bool MeetsValueFilters(const std::vector<BrowserFilterValue>& filters, const PluginCatalogEntry& entry,
                       bool used, std::uint32_t kinds);

} // namespace rs::app::plugin_browser
