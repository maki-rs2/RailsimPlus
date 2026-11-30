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
    const char* countSuffix;
    TemplateCardAction cardAction;
    bool draggable;
    const char* failureToast;
};

inline constexpr TemplateProfileTraits kTemplateProfiles[] = {
    {BrowserProfile::Rail, TemplateKind::RailwayPluginSet, BrowserKind::Rail, TemplateImageKind::Rail,
     "RailwayPluginSet", "個", TemplateCardAction::LoadLayingSet, true,
     "テンプレートとして読めませんでした(ファイルの形式を確認してください)"},
    {BrowserProfile::Scenery, TemplateKind::StationBuildTemplate, BrowserKind::Station, TemplateImageKind::Scenery,
     "StationBuildTemplate", "個", TemplateCardAction::PlaceTemplate, false, "テンプレートを読み込めませんでした"},
    {BrowserProfile::Scenery, TemplateKind::StructBuildTemplate, BrowserKind::Struct, TemplateImageKind::Scenery,
     "StructBuildTemplate", "個", TemplateCardAction::PlaceTemplate, false, "テンプレートを読み込めませんでした"},
    {BrowserProfile::Train, TemplateKind::TrainGroupTemplate, BrowserKind::Train, TemplateImageKind::Train,
     "TrainGroupTemplate", "両", TemplateCardAction::DragToFormation, true, "テンプレートを読み込めませんでした"},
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
