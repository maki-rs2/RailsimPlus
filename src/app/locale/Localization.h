//
// Localization.h - 埋め込みカタログからUI文言を解決するローカライズ基盤。
//
#pragma once

#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rs::app {

// 翻訳文の名前付き引数を置き換える。引数名は波括弧を含む形で渡す。
std::string ExpandLocalizedText(std::string text,
                              std::initializer_list<std::pair<std::string_view, std::string_view>> arguments);

enum class Language { Japanese, English };

// 言語の短いコード("ja"・"en")。設定ファイルの保存形式と一致する。
inline const char* LanguageCode(Language language) {
    switch (language) {
    case Language::Japanese: return "ja";
    case Language::English: return "en";
    }
    return "en";
}

class Localization {
public:
    static Localization FromJson(std::string_view json, std::vector<std::string>& outDiagnostics);

    void SetLanguage(Language language);
    Language CurrentLanguage() const;
    std::string Text(std::string_view key) const;

private:
    std::map<std::string, std::map<Language, std::string>> catalog_;
    Language currentLanguage_ = Language::English;
};

} // namespace rs::app
