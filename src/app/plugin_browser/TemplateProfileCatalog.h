#pragma once

#include "BrowserProfileCatalog.h"
#include "../plugin_session/TemplateSaver.h"

namespace rs::app::plugin_browser {

enum class TemplateImageKind { Train, Rail, Scenery };

enum class TemplateCardAction { DragToFormation, LoadLayingSet, PlaceTemplate };

struct TemplateProfileTraits {
    BrowserProfile profile;
    TemplateKind kind;
    BrowserKind browserKind;
    TemplateImageKind imageKind;
    const char* folder;
    const char* countSuffix; // 件数を含む文の翻訳キー
    TemplateCardAction cardAction;
    bool draggable;
    const char* failureToast; // 読込失敗の翻訳キー
};

inline constexpr TemplateProfileTraits kTemplateProfiles[] = {
    {BrowserProfile::Rail, TemplateKind::RailwayPluginSet, BrowserKind::Rail, TemplateImageKind::Rail,
     "RailwayPluginSet", "template.count.items", TemplateCardAction::LoadLayingSet, true,
     "template.action.invalid_format"},
    {BrowserProfile::Scenery, TemplateKind::StationBuildTemplate, BrowserKind::Station, TemplateImageKind::Scenery,
     "StationBuildTemplate", "template.count.items", TemplateCardAction::PlaceTemplate, false, "template.action.unreadable"},
    {BrowserProfile::Scenery, TemplateKind::StructBuildTemplate, BrowserKind::Struct, TemplateImageKind::Scenery,
     "StructBuildTemplate", "template.count.items", TemplateCardAction::PlaceTemplate, false, "template.action.unreadable"},
    {BrowserProfile::Train, TemplateKind::TrainGroupTemplate, BrowserKind::Train, TemplateImageKind::Train,
     "TrainGroupTemplate", "template.count.vehicles", TemplateCardAction::DragToFormation, true, "template.action.unreadable"},
};

constexpr const TemplateProfileTraits* GetTemplateProfile(BrowserKind kind) {
    for (const TemplateProfileTraits& row : kTemplateProfiles) {
        if (row.browserKind == kind) return &row;
    }
    return nullptr;
}

static_assert([] {
    for (std::size_t i = 1; i < std::size(kTemplateProfiles); ++i) {
        if (kTemplateProfiles[i - 1].browserKind >= kTemplateProfiles[i].browserKind) return false;
    }
    return std::size(kTemplateProfiles) == magic_enum::enum_count<TemplateKind>();
}(), "テンプレートの種別は重複せず列挙順で、全保存種別を含む");

} // namespace rs::app::plugin_browser
