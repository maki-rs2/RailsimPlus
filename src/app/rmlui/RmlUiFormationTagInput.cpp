#include "RmlUiFormationTagInput.h"

#include <array>
#include <climits>
#include <utility>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataStructHandle.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/ObserverPtr.h>
#include <RmlUi/Core/Traits.h>

#include "RmlUiDataEventArgs.h"
#include "RmlUiFormationListInternal.h"
#include "RmlUiUpdateVariable.h"

namespace rs::app::rmlui {
namespace {
constexpr const char* kChoicesKey = "formationTagChoices";
constexpr const char* kPopupKey = "formationTagPopupVisible";
constexpr const char* kHighlightKey = "formationTagHighlight";
constexpr const char* kSelectedKey = "formationTagSelected";
constexpr const char* kRowSelector = ".tag-row.is-editing";
constexpr const char* kInputSelector = "input.tag-token-input";
} // namespace

struct RmlUiFormationTagInput::State : Rml::EventListener {
    explicit State(FormationListModel& list) : model_(list) {}
    ~State() override { DetachRow(); }

    FormationListModel& model_;
    CreateTag createTag_;
    AssignTag assignTag_;
    Rml::DataModelHandle handle_;
    Rml::ElementDocument* document_ = nullptr;
    Rml::ObserverPtr<Rml::Element> row_;
    std::vector<FormationTagChoice> choices_;
    std::string text_;
    int highlighted_ = 0;
    int selected_ = -1;
    bool popupVisible_ = false;
    bool popupDismissed_ = false;
    bool pendingFocus_ = false;

    Rml::ElementFormControlInput* Input() const {
        return row_ ? rmlui_dynamic_cast<Rml::ElementFormControlInput*>(row_->QuerySelector(kInputSelector)) : nullptr;
    }

    void DetachRow() {
        if (!row_) return;
        row_->RemoveEventListener(Rml::EventId::Keydown, this, true);
        row_->RemoveEventListener(Rml::EventId::Textinput, this, true);
        row_ = {};
    }

    void AttachRow(Rml::Element* row) {
        if (row_.get() == row) return;
        DetachRow();
        row_ = row->GetObserverPtr();
        // 入力欄自身のキー処理より先に、トークン入力の専用キーを受け取る。
        row_->AddEventListener(Rml::EventId::Keydown, this, true);
        row_->AddEventListener(Rml::EventId::Textinput, this, true);
    }

    void End() {
        if (Rml::ElementFormControlInput* input = Input()) { input->SetValue(""); input->Blur(); }
        DetachRow();
        pendingFocus_ = false;
        text_.clear();
        popupDismissed_ = false;
        UpdateVariable(handle_, kTagPickerIdKey, model_.tagPickerId, Rml::String());
        UpdateVariable(handle_, kSelectedKey, selected_, -1);
        UpdateVariable(handle_, kPopupKey, popupVisible_, false);
    }

    void Rebuild() {
        const Rml::Vector<FormationCardModel>::const_iterator card =
            std::ranges::find(model_.cards, model_.tagPickerId, &FormationCardModel::id);
        if (card == model_.cards.end()) { End(); return; }
        UpdateVariable(handle_, kChoicesKey, choices_, BuildFormationTagChoices(card->tags, card->freeTags, text_));
        UpdateVariable(handle_, kHighlightKey, highlighted_, std::clamp(highlighted_, 0, std::max(0, static_cast<int>(choices_.size()) - 1)));
        UpdateVariable(handle_, kPopupKey, popupVisible_, !popupDismissed_ && !choices_.empty());
        if (selected_ >= 0 && std::ranges::none_of(card->tags, [&](const FormationTagModel& tag) { return tag.id == selected_; }))
            UpdateVariable(handle_, kSelectedKey, selected_, -1);
    }

    void FocusPending() {
        if (!pendingFocus_ || document_ == nullptr) return;
        Rml::Element* const nextRow = document_->QuerySelector(kRowSelector);
        if (nextRow == nullptr || nextRow->GetAttribute<Rml::String>("data-tag-card", "") != model_.tagPickerId) return;
        Rml::ElementFormControlInput* const input =
            rmlui_dynamic_cast<Rml::ElementFormControlInput*>(nextRow->QuerySelector(kInputSelector));
        if (input == nullptr || !input->IsVisible(true)) return;
        AttachRow(nextRow);
        input->SetValue(text_);
        input->Focus();
        input->SetSelectionRange(INT_MAX, INT_MAX);
        pendingFocus_ = false;
    }

    void Open(Rml::Event& event, const std::string& cardId, int) {
        if (model_.tagPickerId != cardId) {
            End();
            UpdateVariable(handle_, kTagPickerIdKey, model_.tagPickerId, cardId);
        }
        document_ = event.GetCurrentElement()->GetOwnerDocument();
        for (Rml::Element* element = event.GetCurrentElement(); element != nullptr; element = element->GetParentNode()) {
            if (!element->IsClassSet("tag-row")) continue;
            AttachRow(element);
            break;
        }
        // 入口のボタンが隠れてもフォーカスが欄の外へ落ちないよう、入力欄が現れるまでは欄を選ぶ。
        Rml::ElementFormControlInput* const input = Input();
        if (row_ && (input == nullptr || !input->IsVisible(true))) row_->Focus();
        UpdateVariable(handle_, kSelectedKey, selected_, -1);
        pendingFocus_ = true;
        Rebuild();
    }

    void Select(Rml::Event& event, const std::string& cardId, int tagId) {
        Open(event, cardId, 0);
        UpdateVariable(handle_, kSelectedKey, selected_, tagId);
    }

    void Unassign(const std::string& cardId, int tagId) {
        if (assignTag_ && tagId >= 0) assignTag_(cardId, tagId, false);
        UpdateVariable(handle_, kSelectedKey, selected_, -1);
    }

    void Remove(Rml::Event&, const std::string& cardId, int tagId) {
        Unassign(cardId, tagId);
        if (model_.tagPickerId == cardId) pendingFocus_ = true;
    }

    void Change(Rml::Event& event, const std::string&, int) {
        if (event.GetParameter<bool>("linebreak", false)) return;
        text_ = event.GetParameter<Rml::String>("value", "");
        popupDismissed_ = false;
        UpdateVariable(handle_, kSelectedKey, selected_, -1);
        UpdateVariable(handle_, kHighlightKey, highlighted_, 0);
        Rebuild();
    }

    void Hover(Rml::Event&, const std::string&, int index) {
        UpdateVariable(handle_, kHighlightKey, highlighted_, index);
    }

    void Confirm(int) {
        if (!popupVisible_ || highlighted_ < 0 || highlighted_ >= static_cast<int>(choices_.size()) || !assignTag_ || !createTag_) return;
        const FormationTagChoice choice = choices_[static_cast<std::size_t>(highlighted_)];
        const int tagId = choice.create ? createTag_(choice.label) : choice.id;
        if (tagId >= 0) assignTag_(model_.tagPickerId, tagId, true);
        text_.clear();
        popupDismissed_ = false;
        UpdateVariable(handle_, kSelectedKey, selected_, -1);
        UpdateVariable(handle_, kHighlightKey, highlighted_, 0);
        if (Rml::ElementFormControlInput* input = Input()) { input->SetValue(""); input->Focus(); }
        pendingFocus_ = true;
    }

    void Choose(Rml::Event& event, const std::string& cardId, int index) {
        if (event.GetParameter<int>("button", 0) != 0) return;
        Hover(event, cardId, index);
        Confirm(0);
    }

    void Move(int direction) {
        if (!popupVisible_) return;
        UpdateVariable(handle_, kHighlightKey, highlighted_,
                       std::clamp(highlighted_ + direction, 0, static_cast<int>(choices_.size()) - 1));
    }

    void Escape(int) {
        if (!popupVisible_) { End(); return; }
        popupDismissed_ = true;
        UpdateVariable(handle_, kPopupKey, popupVisible_, false);
    }

    void Delete(int backward) {
        if (selected_ >= 0) {
            Unassign(model_.tagPickerId, selected_);
            return;
        }
        const Rml::Vector<FormationCardModel>::const_iterator card =
            std::ranges::find(model_.cards, model_.tagPickerId, &FormationCardModel::id);
        if (backward != 0 && card != model_.cards.end() && !card->tags.empty())
            UpdateVariable(handle_, kSelectedKey, selected_, card->tags.back().id);
    }

    void ProcessEvent(Rml::Event& event) override {
        Rml::ElementFormControlInput* const input = Input();
        if (input == nullptr || event.GetTargetElement() != input) return;
        if (event.GetId() == Rml::EventId::Textinput) {
            UpdateVariable(handle_, kSelectedKey, selected_, -1);
            return;
        }
        struct KeyAction { Rml::Input::KeyIdentifier key; void (State::*apply)(int); int argument; };
        static constexpr std::array kKeys = {
            KeyAction{Rml::Input::KI_UP, &State::Move, -1},
            KeyAction{Rml::Input::KI_DOWN, &State::Move, 1},
            KeyAction{Rml::Input::KI_RETURN, &State::Confirm, 0},
            KeyAction{Rml::Input::KI_ESCAPE, &State::Escape, 0},
            KeyAction{Rml::Input::KI_BACK, &State::Delete, 1},
            KeyAction{Rml::Input::KI_DELETE, &State::Delete, 0},
        };
        const int key = event.GetParameter<int>("key_identifier", 0);
        const auto action = std::ranges::find_if(kKeys, [&](const KeyAction& entry) { return entry.key == key; });
        if (action == kKeys.end()) return;
        // 文字の削除は入力欄に任せ、空欄またはチップ選択中だけトークン操作にする。
        if (action->apply == &State::Delete && selected_ < 0 && !input->GetValue().empty()) return;
        (this->*action->apply)(action->argument);
        event.StopPropagation();
    }
};

RmlUiFormationTagInput::RmlUiFormationTagInput(FormationListModel& model) : state_(std::make_unique<State>(model)) {}
RmlUiFormationTagInput::~RmlUiFormationTagInput() = default;

void RmlUiFormationTagInput::RegisterModel(Rml::DataModelConstructor& constructor, CreateTag createTag, AssignTag assignTag) {
    state_->createTag_ = std::move(createTag);
    state_->assignTag_ = std::move(assignTag);
    if (Rml::StructHandle<FormationTagChoice> choice = constructor.RegisterStruct<FormationTagChoice>()) {
        choice.RegisterMember("id", &FormationTagChoice::id);
        choice.RegisterMember("label", &FormationTagChoice::label);
        choice.RegisterMember("create", &FormationTagChoice::create);
    }
    constructor.RegisterArray<std::vector<FormationTagChoice>>();
    constructor.Bind(kChoicesKey, &state_->choices_);
    constructor.Bind(kPopupKey, &state_->popupVisible_);
    constructor.Bind(kHighlightKey, &state_->highlighted_);
    constructor.Bind(kSelectedKey, &state_->selected_);
    constructor.BindEventCallback("formation_tag", [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& args) {
        struct EventAction { const char* name; void (State::*apply)(Rml::Event&, const std::string&, int); };
        static constexpr std::array kEvents = {
            EventAction{"open", &State::Open}, EventAction{"select", &State::Select},
            EventAction{"remove", &State::Remove}, EventAction{"change", &State::Change},
            EventAction{"hover", &State::Hover}, EventAction{"choose", &State::Choose},
        };
        event.StopPropagation();
        const std::string name = FirstEventArgument<Rml::String>(args, "");
        const auto action = std::ranges::find_if(kEvents, [&](const EventAction& entry) { return name == entry.name; });
        if (action != kEvents.end())
            (state_.get()->*action->apply)(event, EventArgumentAt<Rml::String>(args, 1, ""), EventArgumentAt<int>(args, 2, -1));
    });
    state_->handle_ = constructor.GetModelHandle();
}

void RmlUiFormationTagInput::Refresh(bool visible) {
    if (state_->model_.tagPickerId.empty()) return;
    if (!visible) { state_->End(); return; }
    state_->Rebuild();
    if (state_->model_.tagPickerId.empty()) return;
    Rml::Element* const focus = state_->document_->GetContext()->GetFocusElement();
    if (!state_->row_ || state_->row_->GetAttribute<Rml::String>("data-tag-card", "") != state_->model_.tagPickerId) {
        state_->pendingFocus_ = true;
    } else if (focus == nullptr || !state_->row_->Contains(focus) || !state_->row_->IsVisible(true)) {
        // 候補のmousedownとチップ内の操作を終えてから、欄の外へのフォーカス移動を判定する。
        state_->End();
        return;
    }
    state_->FocusPending();
}

} // namespace rs::app::rmlui
