#pragma once

#include "SceneryTemplateSchema.h"
#include "../../world/scene/SceneEntity.h"

namespace rs::world { struct TrackGraph; }

namespace rs::legacy_layout {

std::string ResolveSceneryTemplateFolder(SceneryTemplateKind kind, const std::string& plugin,
                                        const std::vector<std::string>& roots);
std::vector<rs::world::SceneEntity> ResolveSceneryTemplate(const SceneryTemplateDef& def,
                                                         const std::vector<std::string>& roots);
rs::world::FreePlacement PlaceSceneryTemplateEntity(const rs::world::ScenePlacement& relative,
    const rs::core::Vec3& origin, double yawDeg, const rs::world::TrackGraph& graph);

} // namespace rs::legacy_layout
