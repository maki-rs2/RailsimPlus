//
// SceneryTemplateMeshBuild.cpp
//
#include "SceneryTemplateMesh.h"

#include "ParsedPluginCache.h"
#include "StaticMeshVariantBake.h"
#include "../../plugins/load/ModelMeshHelpers.h"
#include "../../world/alignment/TrackGraph.h"
#include "../../world/scene/SceneEntitySerialize.h"
#include "../../world/scene/ScenePlacement.h"
#include "../plugin_session/PluginSession.h"
#include "StaticInstanceKey.h"
#include "TrainPreviewModel.h"

namespace rs::app {

std::string SceneryTemplateMeshKey(const std::vector<rs::world::SceneEntity>& entities) {
    std::string key = MakePluginMeshKey("scenery_template");
    for (const rs::world::SceneEntity& entity : entities) key += rs::world::SceneEntityToJson(entity).dump();
    return key;
}

rs::render::Mesh BuildSceneryTemplateMesh(const std::vector<rs::world::SceneEntity>& entities,
                                         std::stop_token stopToken) {
    std::vector<rs::render::Mesh> meshes;
    std::vector<rs::core::Mat4> worlds;
    const rs::world::TrackGraph graph;
    // 画像キーに含む定義の更新を反映し、同じ合成内の個体だけで解析結果を共用する。
    ParsedPluginCache parsed;
    PluginSession session;
    for (const rs::world::SceneEntity& entity : entities) {
        if (stopToken.stop_requested()) return {};
        parsed.LoadInto(session, entity.folderUtf8);
        if (!session.plugin.ok) continue;
        rs::render::Mesh mesh = BuildPreviewMesh(session, entity.switchOptions);
        if (mesh.Empty()) continue;
        meshes.push_back(std::move(mesh));
        worlds.push_back(rs::world::ResolveWorldMatrix(entity.placement, graph));
    }
    std::vector<const rs::render::Mesh*> sources;
    for (const rs::render::Mesh& mesh : meshes) sources.push_back(&mesh);
    rs::render::Mesh merged = MergeMeshesByPart(sources);
    rs::legacy_plugin::BakeStaticPartWorlds(merged, worlds);
    return merged;
}

} // namespace rs::app
