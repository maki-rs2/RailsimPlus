#pragma once

#include <stop_token>
#include <vector>
#include "../../render/mesh/Mesh.h"
#include "../../world/scene/SceneEntity.h"

namespace rs::app {

// 各個体の姿勢を頂点へ焼き込むため、描画時に必要なパーツ行列は1つだけになる。
rs::render::Mesh BuildSceneryTemplateMesh(const std::vector<rs::world::SceneEntity>& entities,
                                         std::stop_token stopToken = {});
std::string SceneryTemplateMeshKey(const std::vector<rs::world::SceneEntity>& entities);

} // namespace rs::app
