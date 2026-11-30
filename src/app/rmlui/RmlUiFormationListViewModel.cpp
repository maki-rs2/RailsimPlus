#include "RmlUiFormationListView.h"

#include <cstddef>
#include <optional>
#include <string>

#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataStructHandle.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Traits.h>
#include <RmlUi/Core/Types.h>

#include "RmlUiDataEventArgs.h"
#include "RmlUiFormationListInternal.h"
#include "RmlUiFormationTagInput.h"
#include "../action/FormationAction.h"
#include "../ui/FormationPanel.h"

namespace rs::app::rmlui {

namespace {

void RegisterModelTypes(Rml::DataModelConstructor& constructor) {
    if (Rml::StructHandle<FormationCarModel> handle = constructor.RegisterStruct<FormationCarModel>()) {
        handle.RegisterMember("label", &FormationCarModel::label);
        handle.RegisterMember("reversed", &FormationCarModel::reversed);
        handle.RegisterMember("focused", &FormationCarModel::focused);
        handle.RegisterMember("image", &FormationCarModel::image);
    }
    constructor.RegisterArray<Rml::Vector<FormationCarModel>>();
    if (Rml::StructHandle<FormationTagModel> handle = constructor.RegisterStruct<FormationTagModel>()) {
        handle.RegisterMember("id", &FormationTagModel::id);
        handle.RegisterMember("label", &FormationTagModel::label);
    }
    constructor.RegisterArray<Rml::Vector<FormationTagModel>>();
    if (Rml::StructHandle<FormationCardModel> handle = constructor.RegisterStruct<FormationCardModel>()) {
        handle.RegisterMember("index", &FormationCardModel::index);
        handle.RegisterMember("id", &FormationCardModel::id);
        handle.RegisterMember("name", &FormationCardModel::name);
        handle.RegisterMember("carCount", &FormationCardModel::carCount);
        handle.RegisterMember("selected", &FormationCardModel::selected);
        handle.RegisterMember("placed", &FormationCardModel::placed);
        handle.RegisterMember("icon", &FormationCardModel::icon);
        handle.RegisterMember("cars", &FormationCardModel::cars);
        handle.RegisterMember("tags", &FormationCardModel::tags);
        handle.RegisterMember("freeTags", &FormationCardModel::freeTags);
    }
    constructor.RegisterArray<Rml::Vector<FormationCardModel>>();
}

} // namespace

void RmlUiFormationListView::RegisterModel(Rml::DataModelConstructor& constructor) {
    RegisterModelTypes(constructor);
    constructor.Bind(kSectionVisibleKey, &model_->sectionVisible);
    constructor.Bind(kPanelVisibleKey, &model_->panelVisible);
    constructor.Bind(kFormationCardsKey, &model_->cards);
    constructor.Bind(kPlacementReversedHeadKey, &model_->placementReversedHead);
    constructor.Bind(kEditingIdKey, &model_->editingId);
    constructor.Bind(kTagPickerIdKey, &model_->tagPickerId);

    constructor.BindEventCallback(
        "select_formation", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList& arguments) {
            if (!refs_) return;
            const int index = EventArgumentAt<int>(arguments, 0, -1);
            if (index >= 0) FormationAction(*refs_).SelectFormation(static_cast<std::size_t>(index));
        });
    constructor.BindEventCallback(
        "add_formation", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
            if (refs_) FormationAction(*refs_).AddFormation();
        });
    constructor.BindEventCallback(
        "toggle_placement_reversed", [this](Rml::DataModelHandle, Rml::Event&, const Rml::VariantList&) {
            if (refs_) FormationAction(*refs_).SetPlacementReversedHead(!refs_->uiState.reversedHead);
        });

    constructor.BindEventCallback(
        "remove_formation_card", [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& arguments) {
            // カード全体のクリック(選択)へ伝えない。
            event.StopPropagation();
            RequestRemove(FirstEventArgument<Rml::String>(arguments, Rml::String()));
        });
    constructor.BindEventCallback(
        "begin_rename_formation", [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& arguments) {
            OnBeginRename(event, FirstEventArgument<Rml::String>(arguments, Rml::String()));
        });
    constructor.BindEventCallback(
        "commit_formation_name",
        [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) { OnCommitName(event); });
    constructor.BindEventCallback(
        "key_formation_name",
        [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) { OnKeyName(event); });
    constructor.BindEventCallback(
        "stop_card_click", [](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) {
            // 名前の入力欄の中のクリックでカードの選択を動かさない。
            event.StopPropagation();
        });

    tags_->RegisterModel(constructor,
        [this](const std::string& label) { return refs_ ? FormationAction(*refs_).AddTrainTag(label) : -1; },
        [this](const std::string& cardId, int tagId, bool assigned) {
            const std::optional<rs::world::Guid> guid = ParseCardId(cardId);
            if (refs_ && guid.has_value()) FormationAction(*refs_).SetFormationTagAssigned(*guid, tagId, assigned);
        });
    cars_.RegisterModel(constructor);
    modelHandle_ = constructor.GetModelHandle();
}

} // namespace rs::app::rmlui
