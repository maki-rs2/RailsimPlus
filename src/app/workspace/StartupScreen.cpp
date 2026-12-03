#include "StartupScreen.h"

#include <array>
#include <string>
#include <string_view>
#include <utility>

#include <magic_enum/magic_enum.hpp>

#include "../../platform/text/AsciiCase.h"

namespace rs::app::workspace {

namespace {
// 作業モード以外の画面の名前。作業モードはWorkModeの列挙名をそのまま使う。
constexpr std::array<std::pair<std::string_view, Screen>, 3> kScreenNames{{
    {"spectate", Screen::Spectate},
    {"environment", Screen::Environment},
    {"camera", Screen::Camera},
}};

std::string Lower(std::string_view text) {
    return rs::platform_text::ToAsciiLower(std::string(text));
}
} // namespace

std::optional<StartupScreen> ParseStartupScreen(std::string_view name) {
    if (name.empty()) return std::nullopt;
    const std::string lower = Lower(name);
    for (const auto& [text, screen] : kScreenNames) {
        if (text == lower) return StartupScreen{screen, WorkMode::Rail};
    }
    if (const std::optional<WorkMode> mode = magic_enum::enum_cast<WorkMode>(name, magic_enum::case_insensitive)) {
        return StartupScreen{Screen::Work, *mode};
    }
    return std::nullopt;
}

std::string StartupScreenNameList() {
    std::string list;
    const auto append = [&list](std::string_view text) {
        if (!list.empty()) list += ", ";
        list += text;
    };
    for (const auto& entry : kScreenNames) append(entry.first);
    for (const std::string_view name : magic_enum::enum_names<WorkMode>()) {
        append(Lower(name));
    }
    return list;
}

} // namespace rs::app::workspace
