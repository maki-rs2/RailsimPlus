//
// TrackLightSources.cpp - TrackLightSources.h の実装
//
#include "TrackLightSources.h"

#include <array>
#include <utility>

#include "../../plugins/load/PluginLoader.h"
#include "../../plugins/load/runtime/HeadlightWorldTracker.h"
#include "EmissiveSourceResolve.h"

namespace rs::app {

void AppendPlacedLights(const ModelLights& lights, const rs::core::Mat4& world,
                        const rs::render::LocalLightTuning& tuning, TrackLightList& list) {
    std::vector<rs::core::Vec3> headlightPositions;
    if (lights.headlights) {
        for (const StaticHeadlight& light : *lights.headlights) {
            const HeadlightRuntimeState pose = ComputeHeadlightWorldPose(light.attachment, light.partWorld, world);
            headlightPositions.push_back(pose.worldPos);
            list.lamps.push_back({light.attachment, pose.worldPos, pose.worldDir});
        }
    }
    if (!lights.emissive) return;
    for (const EmissiveSource& source : lights.emissive->sources) {
        AppendEmissiveLight(TransformEmissiveSource(source, world), headlightPositions,
                            list.keyBase + list.emissive.size(), tuning, list.emissive);
    }
}

std::shared_ptr<const EmissiveSourceSet> ModelEmissiveCache::Get(const std::string& modelPathUtf8,
                                                                 const rs::render::Mesh& mesh, float scale) {
    std::vector<bool> candidates(mesh.materials.size(), false);
    std::vector<std::array<float, 3>> emissive(mesh.materials.size());
    bool any = false;
    for (std::size_t i = 0; i < mesh.materials.size(); ++i) {
        const float* raw = mesh.materials[i].emissive;
        emissive[i] = LitEmissive(mesh.materials[i]);
        candidates[i] = raw[0] > 0.0f || raw[1] > 0.0f || raw[2] > 0.0f;
        any = any || candidates[i];
    }
    if (!any) return nullptr;

    const std::string key = modelPathUtf8 + "|" + std::to_string(scale);
    const auto found = sets_.find(key);
    if (found != sets_.end()) return found->second;

    // まとまりの面積と広さの上限は置いたあとの大きさで決まるので、拡大した頂点から作る。
    rs::render::Mesh scaled = mesh;
    for (rs::render::MeshVertex& vertex : scaled.vertices) {
        for (float& coordinate : vertex.pos) coordinate *= scale;
    }
    const rs::core::Mat4 identity = rs::core::Mat4::Identity();
    EmissiveSourceSet set;
    AppendEmissiveSources(rs::legacy_plugin::BuildMeshEmissiveClusters(scaled, candidates), emissive,
                          [&identity](std::size_t, const rs::render::EmissiveCluster&) { return &identity; },
                          set.sources);
    std::shared_ptr<const EmissiveSourceSet> result;
    if (!set.sources.empty()) result = std::make_shared<const EmissiveSourceSet>(std::move(set));
    sets_.emplace(key, result);
    return result;
}

void ModelEmissiveCache::RefreshGeneration(std::uint64_t generation) {
    if (generation_ == generation) return;
    sets_.clear();
    generation_ = generation;
}

} // namespace rs::app
