#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "../../plugins/schema/SwitchDef.h"
#include "../../plugins/schema/SystemSwitchAxes.h"

namespace rs::app::plugin_browser {

struct ThumbnailSwitchState {
    std::vector<int32_t> options;
    std::uint64_t hash = 0;
};

// 宣言順を保ってシステムスイッチを既定値へ戻す。省略値と明示した0は同じ画像を共有する。
inline ThumbnailSwitchState MakeThumbnailSwitchState(const std::vector<rs::legacy_pi::SwitchDef>& definitions,
                                                      const std::vector<int32_t>& options) {
    ThumbnailSwitchState state;
    state.options.resize(std::min(definitions.size(), options.size()), 0);
    for (std::size_t i = 0; i < state.options.size(); ++i) {
        if (rs::legacy_pi::FindSystemSwitchAxis(definitions[i].name) == nullptr) state.options[i] = options[i];
    }
    while (!state.options.empty() && state.options.back() == 0) state.options.pop_back();
    if (state.options.empty()) return state;

    std::string values;
    for (const int32_t value : state.options) {
        values += std::to_string(value);
        values += ',';
    }
    // 0は既定値のキーに予約する。
    state.hash = std::max(std::uint64_t{1}, static_cast<std::uint64_t>(std::hash<std::string>()(values)));
    return state;
}

} // namespace rs::app::plugin_browser
