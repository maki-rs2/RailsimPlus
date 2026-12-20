#include "SwitchEditService.h"

#include <utility>

#include "SwitchList.h"
#include "../scene/SignalModelSet.h"
#include "../../world/scene/SceneRegistry.h"

namespace rs::app {

SwitchEditService::SwitchEditService(SwitchEditDependencies dependencies)
    : dependencies_(std::move(dependencies)) {}

void SwitchEditService::Set(const rs::world::Guid& target, SwitchLayer layer,
                            std::size_t index, std::int32_t value) const {
    if (target == kPreviewSwitchTarget) {
        if (layer != SwitchLayer::Saved || dependencies_.previewDefs == nullptr || dependencies_.previewValues == nullptr) return;
        const std::vector<rs::legacy_pi::SwitchDef>& defs = *dependencies_.previewDefs;
        if (index >= defs.size()) return;
        (*dependencies_.previewValues)[defs[index].name] = ClampSwitchValue(defs[index], value);
        return;
    }
    const rs::world::SceneEntity* signal = dependencies_.signalModels != nullptr
        ? dependencies_.signalModels->FindEntity(target) : nullptr;
    if (signal != nullptr) {
        if (layer == SwitchLayer::RunOverride) {
            if (dependencies_.registry == nullptr) return;
            const std::int32_t current = index < signal->switchOptions.size() ? signal->switchOptions[index] : 0;
            if (current == value) return;
            dependencies_.registry->RecordSwitchChange(target, signal->switchOptions);
            dependencies_.signalModels->SetRunOverride(target, index, value);
        } else if (dependencies_.writeSavedSignal && dependencies_.switchDefs) {
            const std::vector<rs::legacy_pi::SwitchDef>* defs = dependencies_.switchDefs(signal->folderUtf8);
            if (defs == nullptr || index >= defs->size()) return;
            dependencies_.writeSavedSignal(target, index, ClampSwitchValue((*defs)[index], value));
        }
        return;
    }
    if (dependencies_.registry == nullptr) return;
    rs::world::SceneRegistry& registry = *dependencies_.registry;
    const rs::world::SceneEntity* entity = registry.FindEntity(target);
    if (entity == nullptr) return;
    if (layer == SwitchLayer::RunOverride) {
        registry.SetRuntimeSwitchOption(target, index, value);
        return;
    }
    if (!dependencies_.switchDefs) return;
    const std::vector<rs::legacy_pi::SwitchDef>* defs = dependencies_.switchDefs(entity->folderUtf8);
    if (defs != nullptr && index < defs->size()) value = ClampSwitchValue((*defs)[index], value);
    registry.SetSwitchOption(target, index, value);
    PropagateGroupCommonSwitch(registry, dependencies_.switchDefs, target, index, value);
}

void SwitchEditService::ClearRunOverrides(const rs::world::Guid& target) const {
    if (dependencies_.registry != nullptr) dependencies_.registry->ClearRuntimeSwitchOptions(target);
}

} // namespace rs::app
