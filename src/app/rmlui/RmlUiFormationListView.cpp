#include "RmlUiFormationListView.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataStructHandle.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/ID.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Traits.h>
#include <RmlUi/Core/Types.h>

#include "RmlUiConfirmDialog.h"
#include "RmlUiContextMenu.h"
#include "RmlUiDataEventArgs.h"
#include "RmlUiFormationImages.h"
#include "RmlUiFormationListInternal.h"
#include "RmlUiFormationTagInput.h"
#include "RmlUiUpdateVariable.h"
#include "RmlUiTemplateSaveView.h"
#include "../../world/alignment/GuidJson.h"
#include "../action/FormationAction.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../ui/FormationPanel.h"

namespace rs::app::rmlui {

namespace {

// 編成一覧の外枠と、名前の編集中の入力欄を見つけるためのセレクタ(workspace.rmlのクラス名)。
constexpr const char* kSectionClass = "formation-section";
constexpr const char* kEditingInputSelector = ".formation-card.is-editing .formation-card-name-input";

Rml::Vector<FormationCardModel> ToCardModels(const FormationViewModel& viewModel, RmlUiFormationImages& images,
                                              int focusedCarIndex) {
    Rml::Vector<FormationCardModel> cards;
    cards.reserve(viewModel.defs.size());
    for (std::size_t defIndex = 0; defIndex < viewModel.defs.size(); ++defIndex) {
        const FormationRowViewModel& def = viewModel.defs[defIndex];
        FormationCardModel card;
        card.index = static_cast<int>(defIndex);
        card.id = rs::world::GuidToHex(def.guid);
        card.name = def.name;
        card.carCount = static_cast<int>(def.carCount);
        card.selected = def.selected;
        card.placed = def.placed;
        for (const TrainTagViewModel& tag : def.tags) card.tags.push_back({tag.id, tag.label});
        for (const TrainTagViewModel& tag : viewModel.tags) {
            const bool assigned = std::ranges::any_of(def.tags, [&](const TrainTagViewModel& own) { return own.id == tag.id; });
            if (!assigned) card.freeTags.push_back({tag.id, tag.label});
        }
        // 車両の一覧を使うのは選択中の編成のパネルだけ。ほかのカードにも入れると、隠れた車両の分まで要素が作られる。
        if (def.selected) card.cars.reserve(def.cars.size());
        for (std::size_t carIndex = 0; def.selected && carIndex < def.cars.size(); ++carIndex) {
            const FormationCarViewModel& car = def.cars[carIndex];
            // 反転した車両は反対側の側面から撮った画像。
            const plugin_browser::ThumbnailView view =
                car.reversed ? plugin_browser::ThumbnailView::SideOpposite : plugin_browser::ThumbnailView::Side;
            card.cars.push_back({car.displayName, car.reversed, def.selected && static_cast<int>(carIndex) == focusedCarIndex,
                                 images.Want(car.folderUtf8, view)});
        }
        if (!def.cars.empty()) {
            const FormationCarViewModel& head = def.cars.front();
            card.icon = images.WantHeadIcon(head.folderUtf8, head.reversed);
        }
        cards.push_back(std::move(card));
    }
    return cards;
}

} // namespace

RmlUiFormationListView::RmlUiFormationListView()
    : model_(std::make_unique<FormationListModel>()), tags_(std::make_unique<RmlUiFormationTagInput>(*model_)) {}
RmlUiFormationListView::~RmlUiFormationListView() = default;

void RmlUiFormationListView::Attach(const FormationRefs& refs, plugin_browser::PluginBrowserService& browser,
                                    ToastQueue& queue) {
    refs_ = std::make_unique<FormationRefs>(refs);
    cars_.Attach(refs, browser, queue);
}


void RmlUiFormationListView::RegisterPopups(RmlUiContextMenu& menu, RmlUiConfirmDialog& dialog,
                                           RmlUiTemplateSaveView& templateSave) {
    menu.RegisterProvider(workspace::ContextMenuKind::FormationCard, this);
    confirmDialog_ = &dialog;
    templateSave_ = &templateSave;
}

bool RmlUiFormationListView::HandleArrowKey(int direction, Rml::Element* hover) {
    if (!refs_) return false;
    bool inSection = false;
    for (Rml::Element* element = hover; element != nullptr && !inSection; element = element->GetParentNode()) {
        inSection = element->IsClassSet(kSectionClass);
    }
    if (!inSection) return false;

    const FormationViewModel viewModel = FormationAction(*refs_).ViewModel();
    const int count = static_cast<int>(viewModel.defs.size());
    if (count == 0) return false;
    int selected = -1;
    for (int defIndex = 0; defIndex < count; ++defIndex) {
        if (viewModel.defs[static_cast<std::size_t>(defIndex)].selected) selected = defIndex;
    }
    // 選択が無いときは、下なら先頭、上なら末尾から始める。
    int next = selected < 0 ? (direction > 0 ? 0 : count - 1) : selected + direction;
    if (next >= 0 && next < count) FormationAction(*refs_).SelectFormation(static_cast<std::size_t>(next));
    return true;
}

bool RmlUiFormationListView::TargetExists(workspace::ContextMenuKind, const std::string& targetId) const {
    if (!refs_) return false;
    const std::optional<rs::world::Guid> guid = ParseCardId(targetId);
    return guid.has_value() && FormationAction(*refs_).FindFormationIndex(*guid).has_value();
}

bool RmlUiFormationListView::IsItemEnabled(workspace::ContextMenuKind, std::string_view,
                                           const std::string&) const {
    return true;
}

void RmlUiFormationListView::OnItemChosen(workspace::ContextMenuKind kind, std::string_view itemId,
                                          const std::string& targetId) {
    if (!refs_) return;
    if (itemId == "addToTemplate" && templateSave_ != nullptr) {
        EndEditing();
        templateSave_->OnItemChosen(kind, itemId, targetId);
        return;
    }
    if (itemId == "remove") {
        RequestRemove(targetId);
        return;
    }
    if (itemId != "duplicate") return;
    const std::optional<rs::world::Guid> guid = ParseCardId(targetId);
    if (!guid.has_value()) return;
    FormationAction action(*refs_);
    const std::optional<std::size_t> defIndex = action.FindFormationIndex(*guid);
    if (defIndex.has_value()) action.DuplicateFormation(*defIndex);
}

void RmlUiFormationListView::RequestRemove(const std::string& cardId) {
    if (!refs_ || confirmDialog_ == nullptr) return;
    const std::optional<rs::world::Guid> guid = ParseCardId(cardId);
    if (!guid.has_value()) return;
    FormationAction action(*refs_);
    const std::optional<std::size_t> defIndex = action.FindFormationIndex(*guid);
    if (!defIndex.has_value()) return;

    std::string message = "「" + action.ViewModel().defs[*defIndex].name + "」を削除しますか?";
    const std::size_t placedCount = action.PlacedTrainCount(*guid);
    if (placedCount > 0) {
        message += "\n配置済みの列車(" + std::to_string(placedCount) + "編成)のタグが空になります。";
    }
    // 確認の間に編成の並びが変わっても取り違えないよう、guidで覚えて確定時に添字を引き直す。
    const rs::world::Guid target = *guid;
    confirmDialog_->Open(message, "削除", true, [this, target]() {
        if (!refs_) return;
        FormationAction confirmedAction(*refs_);
        const std::optional<std::size_t> index = confirmedAction.FindFormationIndex(target);
        if (index.has_value()) confirmedAction.RemoveFormation(*index);
    });
}

void RmlUiFormationListView::OnBeginRename(Rml::Event& event, const std::string& cardId) {
    if (templateSave_ != nullptr && templateSave_->IsUsingNameInput(workspace::ContextMenuKind::FormationCard)) return;
    if (!refs_) return;
    const std::optional<rs::world::Guid> guid = ParseCardId(cardId);
    if (!guid.has_value()) return;
    const std::optional<std::size_t> defIndex = FormationAction(*refs_).FindFormationIndex(*guid);
    Rml::Element* const nameElement = event.GetCurrentElement();
    if (!defIndex.has_value() || nameElement == nullptr) return;

    // 入力欄はこの更新ではまだ見えない。編集中のカードを示す変数だけ今立てて、フォーカスは次のRefreshで移す。
    document_ = nameElement->GetOwnerDocument();
    editingInitialName_ = FormationAction(*refs_).ViewModel().defs[*defIndex].name;
    pendingFocus_ = true;
    model_->editingId = cardId;
    modelHandle_.DirtyVariable(kEditingIdKey);
}

void RmlUiFormationListView::FocusEditingInput() {
    if (document_ == nullptr) return;
    Rml::Element* const element = document_->QuerySelector(kEditingInputSelector);
    Rml::ElementFormControlInput* const input = rmlui_dynamic_cast<Rml::ElementFormControlInput*>(element);
    if (input == nullptr) return; // まだ見えていない。次のRefreshで再び試す
    pendingFocus_ = false;
    input->SetValue(editingInitialName_);
    input->Focus();
    input->Select();
}

void RmlUiFormationListView::OnCommitName(Rml::Event& event) {
    if (templateSave_ != nullptr && templateSave_->IsUsingNameInput(workspace::ContextMenuKind::FormationCard)) {
        templateSave_->OnEdit(event);
        return;
    }
    if (!refs_ || model_->editingId.empty()) return;
    Rml::ElementFormControl* const control = rmlui_dynamic_cast<Rml::ElementFormControl*>(event.GetCurrentElement());
    if (control == nullptr) return;
    // 入力途中(changeでlinebreakなし)は何もしない。Enter(linebreak)とblurで確定する。
    const bool isBlur = event.GetId() == Rml::EventId::Blur;
    if (!isBlur && !event.GetParameter<bool>("linebreak", false)) return;

    // blurはクリックによる選択の移動より先に届くので、編集を始めたカードのguidから添字を引く。
    const std::string name = control->GetValue();
    const std::optional<rs::world::Guid> guid = ParseCardId(model_->editingId);
    if (guid.has_value() && !name.empty()) {
        FormationAction action(*refs_);
        const std::optional<std::size_t> defIndex = action.FindFormationIndex(*guid);
        // 空文字は元の名前のままにする。
        if (defIndex.has_value()) action.RenameFormation(*defIndex, name);
    }
    EndEditing();
}

void RmlUiFormationListView::OnKeyName(Rml::Event& event) {
    if (templateSave_ != nullptr && templateSave_->IsUsingNameInput(workspace::ContextMenuKind::FormationCard)) {
        templateSave_->OnEdit(event);
        return;
    }
    if (event.GetParameter<int>("key_identifier", 0) != static_cast<int>(Rml::Input::KI_ESCAPE)) return;
    EndEditing();
    event.StopPropagation();
}

void RmlUiFormationListView::EndEditing() {
    pendingFocus_ = false;
    model_->editingId.clear();
    modelHandle_.DirtyVariable(kEditingIdKey);
}

void RmlUiFormationListView::Refresh(bool sectionVisible, bool panelVisible, RmlUiFormationImages& images) {
    if (!refs_ || !modelHandle_) return;
    UpdateVariable(modelHandle_, kSectionVisibleKey, model_->sectionVisible, sectionVisible);
    UpdateVariable(modelHandle_, kPanelVisibleKey, model_->panelVisible, panelVisible);
    // 名前の入力欄は左タブの中にあるので、タブが見えない間は編集をやめる。
    if (!sectionVisible) {
        pendingFocus_ = false;
        UpdateVariable(modelHandle_, kEditingIdKey, model_->editingId, Rml::String());
    }
    if (!panelVisible) { tags_->Refresh(false); return; }

    const FormationViewModel viewModel = FormationAction(*refs_).ViewModel();
    // 編集中のカードが消えたら(削除など)、編集をやめる。
    const std::optional<rs::world::Guid> editingGuid = ParseCardId(model_->editingId);
    if (!model_->editingId.empty() &&
        (!editingGuid.has_value() || !FormationAction(*refs_).FindFormationIndex(*editingGuid).has_value())) {
        EndEditing();
    }
    if (pendingFocus_) FocusEditingInput();
    const Rml::Vector<FormationCardModel> cards = ToCardModels(viewModel, images, cars_.FocusedCarIndex());
    UpdateVariable(modelHandle_, kFormationCardsKey, model_->cards, cards);
    tags_->Refresh(sectionVisible);
    UpdateVariable(modelHandle_, kPlacementReversedHeadKey, model_->placementReversedHead,
                   viewModel.placementReversedHead);
}

} // namespace rs::app::rmlui
