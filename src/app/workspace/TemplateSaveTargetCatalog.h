#pragma once

#include <array>
#include <span>
#include <optional>
#include <string_view>

#include "CatalogCheck.h"
#include "ContextMenuCatalog.h"
#include "EnumIndex.h"
#include "TemplateSavePresentation.h"
#include "WorkspaceShell.h"
#include "../plugin_session/TemplateSaver.h"

namespace rs::app::workspace {

// 保存の関数は、アプリの実行ファイルにだけ含まれる処理を呼ぶため、この表には持たず結線側(RmlUiTemplateSaveView.cpp)の表で持つ。
struct TemplateSaveTargetTraits {
    TemplateSaveTarget target;
    const char* key;
    std::span<const TemplateKind> kinds;
    const char* inputSelector;
    WorkMode mode;
    bool (*closeWhileEditing)(bool hasSelectedSceneEntity);
    bool sharesNameInput;
    std::optional<ContextMenuKind> contextMenu;
    std::optional<std::string_view> fixedTargetId;
};

// 同名の判定に使う保存先(既存名を引くフォルダ)の列。
inline constexpr std::array kLayingSaveKinds = {TemplateKind::RailwayPluginSet};
inline constexpr std::array kFormationSaveKinds = {TemplateKind::TrainGroupTemplate};
inline constexpr std::array kScenerySaveKinds = {TemplateKind::StationBuildTemplate, TemplateKind::StructBuildTemplate};

inline constexpr TemplateSaveTargetTraits kTemplateSaveTargets[] = {
    {TemplateSaveTarget::LayingSet, "laying", kLayingSaveKinds,
     ".laying-plugin-set.is-editing .formation-card-name-input", WorkMode::Rail, nullptr, false,
     ContextMenuKind::LayingSet, "layingSet"},
    {TemplateSaveTarget::Formation, "formation", kFormationSaveKinds,
     ".formation-card.is-template-saving .formation-card-name-input", WorkMode::Train, nullptr, true,
     ContextMenuKind::FormationCard, std::nullopt},
    {TemplateSaveTarget::Scenery, "scenery", kScenerySaveKinds,
     ".scenery-template-save.is-editing .formation-card-name-input",
     WorkMode::Scenery, [](bool selected) { return !selected; }, false, std::nullopt, ""},
};

static_assert(std::size(kTemplateSaveTargets) == kTemplateSaveTargetCount);
static_assert(IsCatalogInEnumOrder(kTemplateSaveTargets, &TemplateSaveTargetTraits::target));

constexpr const TemplateSaveTargetTraits& GetTemplateSaveTarget(TemplateSaveTarget target) {
    return kTemplateSaveTargets[EnumIndex(target)];
}

constexpr const TemplateSaveTargetTraits* FindTemplateSaveTarget(ContextMenuKind kind) {
    for (const TemplateSaveTargetTraits& row : kTemplateSaveTargets) {
        if (row.contextMenu == kind) return &row;
    }
    return nullptr;
}

inline std::vector<std::string> ListTemplateSaveNames(const std::string& root, TemplateSaveTarget target) {
    std::vector<std::string> names;
    for (const TemplateKind kind : GetTemplateSaveTarget(target).kinds) {
        const std::vector<std::string> group = ListTemplateNames(root, kind);
        names.insert(names.end(), group.begin(), group.end());
    }
    return names;
}

} // namespace rs::app::workspace
