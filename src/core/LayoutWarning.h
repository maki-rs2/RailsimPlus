#pragma once

#include <string>

namespace rs::core {

struct LayoutWarning {
    std::string summary;
    std::string detail;
    bool visible = false;
    // プラグインのフォルダが見つからないことを表す警告。不足プラグインの一覧に出るので、警告の一覧には出さない。
    bool missingPluginFolder = false;
    bool operator==(const LayoutWarning&) const = default;
};

} // namespace rs::core
