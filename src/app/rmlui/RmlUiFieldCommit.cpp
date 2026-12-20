#include "RmlUiFieldCommit.h"

#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Input.h>

#include "RmlUiNumberParse.h"

namespace rs::app::rmlui {

namespace {
// 対象の欄に付ける属性。
constexpr const char* kCommitAttribute = "data-edit-commit";
constexpr const char* kNumberAttribute = "data-edit-number";
// フォーカスを受けたときの値(Esc で戻す先)と、Esc で外した印。
constexpr const char* kOriginalAttribute = "data-edit-original";
constexpr const char* kCancelAttribute = "data-edit-cancelled";

constexpr Rml::EventId kFieldEvents[] = {
    Rml::EventId::Focus, Rml::EventId::Blur, Rml::EventId::Keydown,
    Rml::EventId::Textinput, Rml::EventId::Mousedown,
};

bool IsReadableNumber(const Rml::String& kind, const Rml::String& text) {
    struct NumberParser {
        const char* kind;
        bool (*parse)(const Rml::String& text);
    };
    const auto parseReal = [](const Rml::String& value) {
        double number = 0.0;
        return ParseDoubleText(value, number);
    };
    const NumberParser kParsers[] = {
        {"", parseReal}, {"float", parseReal},
        {"int", [](const Rml::String& value) { int number = 0; return ParseIntText(value, number); }},
    };
    for (const NumberParser& parser : kParsers) {
        if (kind == parser.kind) return parser.parse(text);
    }
    return false;
}

void RestoreValue(Rml::ElementFormControl& control, const Rml::String& value) {
    control.SetValue(value);
    control.SetAttribute(kCancelAttribute, "");
    if (!control.HasAttribute(kNumberAttribute)) return;
    // SetValueはchangeを出さないため、下書きのデータ結線にも戻した値を通知する。
    Rml::Dictionary parameters;
    parameters["value"] = value;
    parameters["linebreak"] = false;
    control.DispatchEvent(Rml::EventId::Change, parameters);
}
} // namespace

RmlUiFieldCommit::RmlUiFieldCommit(Rml::ElementDocument& document)
    : document_(document), inputRoot_(*document.GetContext()->GetRootElement()) {
    for (const Rml::EventId id : kFieldEvents) document_.AddEventListener(id, this, true);
    // 文書の外で離しても、待っている全選択を完了させる。
    inputRoot_.AddEventListener(Rml::EventId::Mouseup, this, true);
}

RmlUiFieldCommit::~RmlUiFieldCommit() {
    for (const Rml::EventId id : kFieldEvents) document_.RemoveEventListener(id, this, true);
    inputRoot_.RemoveEventListener(Rml::EventId::Mouseup, this, true);
}

void RmlUiFieldCommit::Update() {
    if (!pendingSelection_ || waitingForMouseUp_) return;
    Rml::ElementFormControlInput* const input = rmlui_dynamic_cast<Rml::ElementFormControlInput*>(pendingSelection_.get());
    pendingSelection_ = nullptr;
    if (input == nullptr || document_.GetContext()->GetFocusElement() != input) return;
    int start = 0, end = 0;
    input->GetSelection(&start, &end, nullptr);
    // 最初のドラッグで作った選択はそのまま残す。
    if (start == end) input->Select();
}

void RmlUiFieldCommit::ProcessEvent(Rml::Event& event) {
    const Rml::EventId id = event.GetId();
    if (id == Rml::EventId::Mouseup) {
        if (event.GetParameter<int>("button", -1) == 0) waitingForMouseUp_ = false;
        return;
    }
    if (id == Rml::EventId::Keydown || id == Rml::EventId::Textinput) pendingSelection_ = nullptr;
    Rml::Element* const element = event.GetTargetElement();
    if (element == nullptr) return;
    const bool numeric = element->HasAttribute(kNumberAttribute);
    if (!numeric && !element->HasAttribute(kCommitAttribute)) return;
    Rml::ElementFormControl* const control = rmlui_dynamic_cast<Rml::ElementFormControl*>(element);
    if (control == nullptr) return;
    if (id == Rml::EventId::Focus) {
        element->SetAttribute(kOriginalAttribute, control->GetValue());
        element->RemoveAttribute(kCancelAttribute);
        pendingSelection_ = numeric ? element->GetObserverPtr() : nullptr;
        waitingForMouseUp_ = false;
        receivedMouseDown_ = false;
        return;
    }
    if (id == Rml::EventId::Mousedown) {
        if (pendingSelection_.get() == element && event.GetParameter<int>("button", -1) == 0) {
            if (receivedMouseDown_) pendingSelection_ = nullptr;
            else { waitingForMouseUp_ = true; receivedMouseDown_ = true; }
        }
        return;
    }
    if (id == Rml::EventId::Blur) {
        if (pendingSelection_.get() == element) pendingSelection_ = nullptr;
        const Rml::String original = element->GetAttribute<Rml::String>(kOriginalAttribute, control->GetValue());
        if (numeric && control->GetValue() != original &&
            !IsReadableNumber(element->GetAttribute<Rml::String>(kNumberAttribute, ""), control->GetValue())) {
            RestoreValue(*control, original);
        }
        return;
    }
    if (id != Rml::EventId::Keydown) return;
    const bool commitOnEnter = element->HasAttribute(kCommitAttribute);
    const Rml::Input::KeyIdentifier key = static_cast<Rml::Input::KeyIdentifier>(event.GetParameter<int>("key_identifier", 0));
    if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER) {
        // 数値の検査は既存のEnter確定より先に通し、独自の確定イベントはそのまま届ける。
        element->Blur();
        if (commitOnEnter) event.StopPropagation();
    } else if (key == Rml::Input::KI_ESCAPE && commitOnEnter) {
        RestoreValue(*control, element->GetAttribute<Rml::String>(kOriginalAttribute, control->GetValue()));
        element->Blur();
        event.StopPropagation();
    }
}

bool ConsumeFieldCancel(Rml::Element* element) {
    if (element == nullptr || !element->HasAttribute(kCancelAttribute)) return false;
    element->RemoveAttribute(kCancelAttribute);
    return true;
}

} // namespace rs::app::rmlui
