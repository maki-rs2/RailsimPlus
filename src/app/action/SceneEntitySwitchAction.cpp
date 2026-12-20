#include "SceneEntitySwitchAction.h"

#include <utility>

#include "SwitchEditService.h"
#include "SceneSignalAspectSource.h"
#include "SceneSignalSidecarSource.h"
#include "SignalBlockAction.h"
#include "../../editor/tool/Editor.h"
#include "../../world/scene/SceneEntity.h"
#include "../../world/scene/SceneRegistry.h"
#include "../scene/SceneRenderer.h"

namespace rs::app {

SceneEntitySwitchAction::SceneEntitySwitchAction(rs::world::Guid targetEntityId,
                                                 rs::world::SceneRegistry& sceneRegistry,
                                                 SceneRenderer& sceneRenderer,
                                                 rs::editor::Editor* editor)
    : targetEntityId_(std::move(targetEntityId)),
      sceneRegistry_(sceneRegistry),
      sceneRenderer_(sceneRenderer),
      editor_(editor) {}

bool SceneEntitySwitchAction::TargetExists(const rs::world::Guid& entityId,
                                           const rs::world::SceneRegistry& sceneRegistry,
                                           const SceneRenderer& sceneRenderer) {
    return sceneRegistry.FindEntity(entityId) != nullptr ||
           sceneRenderer.SignalModels().FindEntity(entityId) != nullptr;
}

std::optional<rs::world::Guid> SceneEntitySwitchAction::TargetSignalGuid() const {
    if (editor_ == nullptr || rs::world::GuidIsNil(targetEntityId_)) return std::nullopt;
    return sceneRenderer_.SignalModels().FindSignalGuid(targetEntityId_);
}

void SceneEntitySwitchAction::SetSwitch(std::size_t index, std::int32_t value) {
    if (rs::world::GuidIsNil(targetEntityId_)) return;
    SwitchEditDependencies dependencies;
    dependencies.registry = &sceneRegistry_;
    dependencies.signalModels = &sceneRenderer_.SignalModels();
    dependencies.switchDefs = [this](const std::string& folder) {
        return sceneRenderer_.TryGetSwitchDefs(folder);
    };
    if (editor_ != nullptr) {
        dependencies.writeSavedSignal = [this](const rs::world::Guid& signal, std::size_t slot, std::int32_t savedValue) {
            SceneSignalSidecarSource sidecarSource(sceneRenderer_);
            SceneSignalAspectSource aspectSource(sceneRenderer_);
            SignalBlockAction(*editor_, sidecarSource, aspectSource).SetSpeedSignalSwitch(signal, slot, savedValue);
        };
    }
    SwitchEditService(std::move(dependencies)).Set(targetEntityId_, SwitchLayer::Saved, index, value);
}

SceneEntitySwitchViewModel SceneEntitySwitchAction::ViewModel() const {
    SceneEntitySwitchViewModel viewModel;
    if (rs::world::GuidIsNil(targetEntityId_)) {
        return viewModel;
    }
    const std::optional<rs::world::Guid> signalGuid = TargetSignalGuid();
    if (signalGuid.has_value()) {
        const rs::world::SceneEntity* signalEntity = sceneRenderer_.SignalModels().FindEntity(targetEntityId_);
        viewModel.visible = true;
        viewModel.entityId = targetEntityId_;
        viewModel.folderUtf8 = signalEntity->folderUtf8;
        SceneSignalSidecarSource sidecarSource(sceneRenderer_);
        SceneSignalAspectSource aspectSource(sceneRenderer_);
        viewModel.rows = SignalBlockAction(*editor_, sidecarSource, aspectSource).SwitchRowsOfSignal(*signalGuid);
        return viewModel;
    }
    const rs::world::SceneEntity* entity = sceneRegistry_.FindEntity(targetEntityId_);
    if (entity == nullptr) {
        return viewModel;
    }
    viewModel.visible = true;
    viewModel.entityId = entity->guid;
    viewModel.folderUtf8 = entity->folderUtf8;
    const std::vector<rs::legacy_pi::SwitchDef>* switches =
        sceneRenderer_.TryGetSwitchDefs(viewModel.folderUtf8);
    if (switches == nullptr) {
        return viewModel;
    }
    viewModel.rows = BuildSwitchRows(
        *switches, [entity](std::size_t index, const rs::legacy_pi::SwitchDef&) -> std::int32_t {
            return index < entity->switchOptions.size() ? entity->switchOptions[index] : 0;
        });
    return viewModel;
}

} // namespace rs::app
