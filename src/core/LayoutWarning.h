#pragma once

#include <string>
#include <string_view>

namespace rs::core {

struct LayoutWarning {
    std::string summary;
    std::string detail;
    bool visible = false;
    // プラグインのフォルダが見つからないことを表す警告。不足プラグインの一覧に出るので、警告の一覧には出さない。
    bool missingPluginFolder = false;
    bool operator==(const LayoutWarning&) const = default;
};

// 警告の詳細で対象を指す印。画面に出すときに、文言ファイルの "layout.subject.<subject>" を
// 今の言語で引き、その中の {value} を value に置き換える(LayoutWarningDetailText)。
// value は利用者が付けた名前のこともあるので、印の区切りの '|'・'}' と '\' は '\' を前に付けて残す。
inline std::string LayoutWarningSubject(std::string_view subject, std::string_view value) {
    std::string marker = "{layout.subject." + std::string(subject) + "|";
    for (const char c : value) {
        if (c == '\\' || c == '|' || c == '}') marker += '\\';
        marker += c;
    }
    return marker + "}";
}

} // namespace rs::core
