#include "TemplateSavePresentation.h"
#include "../locale/Localization.h"

#include <algorithm>
#include <utility>

#include "../../platform/text/AsciiCase.h"

namespace rs::app::workspace {

namespace {
// Windowsのファイルシステムは大文字小文字を区別しない。名前の判定もそれに合わせる。
bool SameTemplateName(const std::string& a, const std::string& b) {
    return rs::platform_text::ToAsciiLower(a) == rs::platform_text::ToAsciiLower(b);
}
} // namespace

void TemplateSavePresentation::Begin(TemplateSaveTarget target, const std::string& targetId, TemplateSaveSource source) {
    editing_ = Editing{target, targetId, std::move(source.initialName_), std::move(source.existingNames_)};
}

bool TemplateSavePresentation::IsEditing() const {
    return editing_.has_value() && !editing_->overwritePending_;
}

bool TemplateSavePresentation::IsEditing(TemplateSaveTarget target, const std::string& targetId) const {
    return IsEditing() && editing_->target_ == target && editing_->targetId_ == targetId;
}

std::optional<TemplateSaveTarget> TemplateSavePresentation::Target() const {
    return editing_ ? std::optional<TemplateSaveTarget>(editing_->target_) : std::nullopt;
}

std::string TemplateSavePresentation::TargetId() const {
    return editing_ ? editing_->targetId_ : std::string();
}

std::string TemplateSavePresentation::Draft() const {
    return editing_ ? editing_->draft_ : std::string();
}

void TemplateSavePresentation::SetDraft(std::string draft) {
    if (IsEditing()) editing_->draft_ = std::move(draft);
}

bool TemplateSavePresentation::IsOverwritePending() const {
    return editing_.has_value() && editing_->overwritePending_;
}

std::string TemplateSavePresentation::OverwriteMessage(const Localization& localization) const {
    return IsOverwritePending() ? ExpandLocalizedText(localization.Text("template.confirm.overwrite"), {{"{name}", editing_->draft_}}) : std::string();
}

std::optional<TemplateSaveRequest> TemplateSavePresentation::Commit() {
    if (!IsEditing() || editing_->draft_.empty()) return std::nullopt;
    if (std::ranges::any_of(editing_->existingNames_, [this](const std::string& name) {
            return SameTemplateName(name, editing_->draft_);
        })) {
        editing_->overwritePending_ = true;
        return std::nullopt;
    }
    const TemplateSaveRequest result{editing_->target_, editing_->targetId_, editing_->draft_};
    Cancel();
    return result;
}

std::optional<TemplateSaveRequest> TemplateSavePresentation::ConfirmOverwrite() {
    if (!IsOverwritePending()) return std::nullopt;
    const TemplateSaveRequest result{editing_->target_, editing_->targetId_, editing_->draft_};
    Cancel();
    return result;
}

bool TemplateSavePresentation::Cancel() {
    const bool hadTransient = editing_.has_value();
    editing_.reset();
    return hadTransient;
}
} // namespace rs::app::workspace
