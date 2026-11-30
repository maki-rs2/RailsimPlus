#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../platform/text/AsciiCase.h"
#include "RmlUiNumberParse.h"

namespace Rml { class DataModelConstructor; }

namespace rs::app::rmlui {

struct FormationListModel;

struct FormationTagChoice {
    int id = -1;
    std::string label;
    bool create = false;
    bool operator==(const FormationTagChoice&) const = default;
};

// 表示順はタグの定義順を保ち、作成行だけ末尾へ置く。
template <typename Tags>
std::vector<FormationTagChoice> BuildFormationTagChoices(const Tags& assigned, const Tags& free,
                                                        const std::string& text) {
    const std::string name(TrimSpaces(text));
    const std::string query = rs::platform_text::ToAsciiLower(name);
    const auto sameName = [&](const auto& tag) { return rs::platform_text::EqualsIgnoreAsciiCase(tag.label, name); };
    std::vector<FormationTagChoice> choices;
    for (const auto& tag : free) {
        if (rs::platform_text::ToAsciiLower(tag.label).find(query) != std::string::npos)
            choices.push_back({tag.id, tag.label, false});
    }
    if (!name.empty() && !std::ranges::any_of(assigned, sameName) && !std::ranges::any_of(free, sameName))
        choices.push_back({-1, name, true});
    return choices;
}

// 編成カード1枚のトークン入力。書き込みは既存の編成Actionへ渡す。
class RmlUiFormationTagInput {
public:
    using CreateTag = std::function<int(const std::string&)>;
    using AssignTag = std::function<void(const std::string&, int, bool)>;
    explicit RmlUiFormationTagInput(FormationListModel& model);
    ~RmlUiFormationTagInput();
    void RegisterModel(Rml::DataModelConstructor& constructor, CreateTag createTag, AssignTag assignTag);
    void Refresh(bool visible);

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace rs::app::rmlui
