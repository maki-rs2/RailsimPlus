#include "SceneryTemplateResolve.h"

#include "Rs2Import.h"
#include "../load/PluginDefinitionLookup.h"
#include <cmath>
#include <numbers>

namespace rs::legacy_layout {

std::string ResolveSceneryTemplateFolder(SceneryTemplateKind kind, const std::string& plugin,
                                        const std::vector<std::string>& roots) {
    return ResolveTrackPluginFolder(roots, kind == SceneryTemplateKind::Station ? "Station" : "Struct", plugin);
}

std::vector<rs::world::SceneEntity> ResolveSceneryTemplate(const SceneryTemplateDef& def,
                                                         const std::vector<std::string>& roots) {
    std::vector<rs::world::SceneEntity> entities;
    for (const SceneryTemplateEntry& entry : def.entries) {
        const std::string folder = ResolveSceneryTemplateFolder(def.kind, entry.plugin, roots);
        if (folder.empty()) continue;
        const rs::legacy_pi::ParsedDefinitionResult parsed = rs::legacy_plugin::LoadPluginDefinition(folder);
        const rs::legacy_pi::PluginType expected = def.kind == SceneryTemplateKind::Station
            ? rs::legacy_pi::PluginType::Station : rs::legacy_pi::PluginType::Struct;
        if (!parsed.ok || parsed.def.header.type != expected) continue;
        rs::world::SceneEntity entity;
        entity.category = rs::world::SceneEntityCategory::Scenery;
        entity.folderUtf8 = folder;
        entity.placement = rs::world::DecomposeFreePlacement(entry.pos, entry.dir, entry.up);
        entity.switchOptions = entry.switchOptions;
        entities.push_back(std::move(entity));
    }
    return entities;
}

rs::world::FreePlacement PlaceSceneryTemplateEntity(const rs::world::ScenePlacement& relative,
    const rs::core::Vec3& origin, double yawDeg, const rs::world::TrackGraph& graph) {
    const double radians = yawDeg * std::numbers::pi / 180.0;
    const double sine = std::sin(radians);
    const double cosine = std::cos(radians);
    const rs::core::Mat4 world = rs::world::ResolveWorldMatrix(relative, graph);
    const auto rotate = [sine, cosine](double x, double y, double z) {
        return rs::core::Vec3(static_cast<float>(x * cosine + z * sine), static_cast<float>(y),
                              static_cast<float>(z * cosine - x * sine));
    };
    const rs::core::Vec3 position = rotate(world.m[12], world.m[13], world.m[14]) + origin;
    return rs::world::DecomposeFreePlacement(position, rotate(world.m[8], world.m[9], world.m[10]),
                                            rotate(world.m[4], world.m[5], world.m[6]));
}

} // namespace rs::legacy_layout
