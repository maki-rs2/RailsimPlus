#include "EmissiveSourceResolve.h"

#include <algorithm>

namespace rs::app {

std::array<float, 3> LitEmissive(const rs::render::Material& material) {
    const float alpha = std::clamp(material.diffuse[3], 0.0f, 1.0f);
    return {material.emissive[0] * alpha, material.emissive[1] * alpha, material.emissive[2] * alpha};
}

std::vector<std::array<float, 3>> ResolveSessionEmissive(const SessionMaterialState& state) {
    const rs::render::Mesh& mesh = state.plugin->assemblyMesh;
    std::vector<std::array<float, 3>> emissive(mesh.materials.size());
    for (std::size_t i = 0; i < mesh.materials.size(); ++i) emissive[i] = LitEmissive(mesh.materials[i]);
    const std::vector<rs::legacy_plugin::PartMaterialRuntime>& runtimes = *state.materialRuntimes;
    for (const rs::legacy_plugin::LoadedPlugin::PartPlacement& placement : state.plugin->assemblyPlacements) {
        if (placement.partDefIndex < 0 || static_cast<std::size_t>(placement.partDefIndex) >= runtimes.size()) continue;
        const rs::legacy_plugin::PartMaterialRuntime& material = runtimes[static_cast<std::size_t>(placement.partDefIndex)];
        if (material.Empty()) continue;
        for (const rs::legacy_plugin::MaterialApplyResult& result :
             material.ApplyCached(state.resolve, state.switchGeneration, state.dayAlpha)) {
            if (result.materialId < 0) continue;
            const std::size_t index = placement.matBase + static_cast<std::size_t>(result.materialId);
            if (index >= emissive.size()) continue;
            emissive[index] = LitEmissive(result.color);
        }
    }
    return emissive;
}

EmissiveSource MakeClusterEmissiveSource(const rs::render::EmissiveCluster& cluster, std::uint32_t clusterIndex,
                                         const std::array<float, 3>& emissive, const rs::core::Mat4& world) {
    EmissiveSource local;
    local.clusterIndex = clusterIndex;
    local.position = rs::core::Vec3(cluster.center[0], cluster.center[1], cluster.center[2]);
    local.normal = rs::core::Vec3(cluster.normal[0], cluster.normal[1], cluster.normal[2]);
    local.halfU = rs::core::Vec3(cluster.halfU[0], cluster.halfU[1], cluster.halfU[2]);
    local.halfV = rs::core::Vec3(cluster.halfV[0], cluster.halfV[1], cluster.halfV[2]);
    EmissiveSource source = TransformEmissiveSource(local, world);
    const float scale = cluster.litFraction * cluster.area;
    for (int c = 0; c < 3; ++c) source.radiance[c] = emissive[c] * cluster.color[c] * scale;
    return source;
}

EmissiveSource TransformEmissiveSource(const EmissiveSource& source, const rs::core::Mat4& world) {
    const float point[4] = {source.position.x, source.position.y, source.position.z, 1.0f};
    const float direction[4] = {source.normal.x, source.normal.y, source.normal.z, 0.0f};
    const float halfU[4] = {source.halfU.x, source.halfU.y, source.halfU.z, 0.0f};
    const float halfV[4] = {source.halfV.x, source.halfV.y, source.halfV.z, 0.0f};
    float p[4], n[4], u[4], v[4];
    rs::core::TransformPoint4(world, point, p);
    rs::core::TransformPoint4(world, direction, n);
    rs::core::TransformPoint4(world, halfU, u);
    rs::core::TransformPoint4(world, halfV, v);
    EmissiveSource out = source;
    out.position = rs::core::Vec3(p[0], p[1], p[2]);
    out.normal = rs::core::Vec3(n[0], n[1], n[2]).Normalized();
    out.halfU = rs::core::Vec3(u[0], u[1], u[2]);
    out.halfV = rs::core::Vec3(v[0], v[1], v[2]);
    return out;
}

void AppendEmissiveLight(const EmissiveSource& source, const std::vector<rs::core::Vec3>& headlightPositions,
                         std::uint64_t key, const rs::render::LocalLightTuning& tuning,
                         std::vector<rs::render::LocalLight>& out) {
    const float exclusionSq = tuning.emissiveHeadlightExclusion * tuning.emissiveHeadlightExclusion;
    const bool nearHeadlight = std::any_of(headlightPositions.begin(), headlightPositions.end(),
                                           [&](const rs::core::Vec3& headlight) {
                                               const rs::core::Vec3 d = source.position - headlight;
                                               return rs::core::Vec3::Dot(d, d) <= exclusionSq;
                                           });
    if (nearHeadlight) return;
    const rs::render::LocalLight light = rs::render::MakeEmissiveLocalLight(
        key, source.position, source.normal, source.halfU, source.halfV, source.radiance, tuning);
    if (light.range > 0.0f) out.push_back(light);
}

} // namespace rs::app
