#include "SceneryPlacementAction.h"

#include "../../editor/tool/Editor.h"
#include "../../plugins/load/PluginDefinitionLookup.h"
#include "../../plugins/schema/PluginSchema.h"
#include "../../plugins/layout/SceneryTemplateResolve.h"
#include "../../world/scene/SceneRegistry.h"
#include "ToastQueue.h"
#include "../locale/Localization.h"
#include <memory>

namespace rs::app {

bool SceneryPlacementAction::CanAnchor(const std::string& folderUtf8) {
    const rs::legacy_pi::ParsedDefinitionResult parsed = rs::legacy_plugin::LoadPluginDefinition(folderUtf8);
    return parsed.ok && parsed.def.header.type == rs::legacy_pi::PluginType::Station &&
           !parsed.def.platforms.empty();
}

void SceneryPlacementAction::Begin(const std::string& folderUtf8, const SceneryPlacementOptions& options) {
    End();
    editor_.placementAddMode = false;
    editor_.sectionSplitMode = false;
    editor_.wireEditMode = false;
    if (options.stationAnchor && CanAnchor(folderUtf8)) {
        editor_.stationAnchorFolder = folderUtf8;
        editor_.stationAnchorMode = true;
        return;
    }
    editor_.sceneryPlacementFolder = folderUtf8;
    editor_.sceneryPlacementContinuous = options.continuous;
    editor_.sceneryPlacementMode = true;
}

void SceneryPlacementAction::End() {
    editor_.stationAnchorMode = false;
    editor_.stationAnchorFolder.clear();
    editor_.sceneryPlacementMode = false;
    editor_.sceneryPlacementFolder.clear();
    editor_.sceneryTemplateKey.clear();
    editor_.sceneryTemplateEntities.clear();
    editor_.sceneryTemplateMissingCount = 0;
    editor_.sceneryTemplateYawDeg = 0.0;
    editor_.sceneryPlacementHeightOffset = 0.0f;
}

bool SceneryPlacementAction::IsPlacing(const std::string& folderUtf8) const {
    return (editor_.sceneryPlacementMode && editor_.sceneryPlacementFolder == folderUtf8) ||
           (editor_.stationAnchorMode && editor_.stationAnchorFolder == folderUtf8);
}

bool SceneryPlacementAction::Active() const {
    return editor_.sceneryPlacementMode || editor_.stationAnchorMode;
}

void SceneryPlacementAction::BeginTemplate(const std::string& key,
    const rs::legacy_layout::SceneryTemplateDef& def, const std::vector<std::string>& roots,
    const SceneryPlacementOptions& options) {
    Begin({}, options);
    editor_.sceneryTemplateKey = key;
    editor_.sceneryTemplateEntities = rs::legacy_layout::ResolveSceneryTemplate(def, roots);
    editor_.sceneryTemplateMissingCount = def.entries.size() - editor_.sceneryTemplateEntities.size();
}

bool SceneryPlacementAction::PlaceTemplate(rs::world::SceneRegistry& registry,
    const rs::core::Vec3& origin, ToastQueue* queue, const Localization& localization) {
    std::vector<rs::editor::SceneEntityCommand::Change> changes;
    std::vector<rs::world::Guid> ids;
    for (const rs::world::SceneEntity& source : editor_.sceneryTemplateEntities) {
        rs::world::SceneEntity entity = source;
        entity.guid = rs::world::GenerateGuid();
        entity.placement = rs::legacy_layout::PlaceSceneryTemplateEntity(
            source.placement, origin, editor_.sceneryTemplateYawDeg, editor_.graph);
        rs::editor::SceneEntityCommand::Change change;
        change.guid = entity.guid;
        change.after = entity;
        change.afterIndex = registry.Entities().size() + changes.size();
        changes.push_back(std::move(change));
        ids.push_back(entity.guid);
    }
    if (changes.empty()) {
        if (queue) queue->Post(ToastSeverity::Warning, localization.Text("scenery.template.plugins_missing"));
        return false;
    }
    if (!editor_.ExecuteCommand(std::make_unique<rs::editor::SceneEntityCommand>(std::move(changes)), &registry))
        return false;
    editor_.NotePlaced();
    editor_.SelectSceneEntities(ids);
    if (queue && editor_.sceneryTemplateMissingCount > 0)
        queue->Post(ToastSeverity::Warning, ExpandLocalizedText(localization.Text("scenery.template.plugins_skipped"),
                        {{"{count}", std::to_string(editor_.sceneryTemplateMissingCount)}}));
    return true;
}

} // namespace rs::app
