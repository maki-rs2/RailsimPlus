#pragma once

#include <vector>

#include "../../core/Math.h"
#include "../../plugins/load/PluginRenderDefinition.h"
#include "../../render/pipeline/MeshPipeline.h"

namespace rs::render { class TrainInstanceBatch; }

namespace rs::app {

// 定義単位のバッチで描くときの共通処理(車両と静的な情景が使う)。

// 行の描くサブメッシュの列を作る。
bool BuildTrainRowSubmeshes(const rs::legacy_plugin::PluginRenderDefinition& definition,
                            const rs::legacy_plugin::PluginRenderRow& row,
                            const rs::render::TrainInstanceBatch& batch,
                            std::vector<rs::render::SubMesh>& output);
// ワールド行列から描画用のパーツ行列を作る(法線の行列は平行移動を落とした同じ行列)。
rs::render::PartXform MakeCarPartTransform(const rs::core::Mat4& world);

} // namespace rs::app
