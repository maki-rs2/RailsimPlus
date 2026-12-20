//
// StaticDefinitionRows.h - 静的な情景を定義単位のバッチで描くときの、行ごとの描画資源
//
// 定義の結合メッシュには全候補が入っているので、焼いたバリアントごとに「材質の上書き(行)」と
// 「描くサブメッシュの列」を作る。画像はバッチを作るときに全部は上げず、使う行が参照するものだけを張る。
//
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "../../render/instancing/TrainInstanceBatch.h"
#include "StaticMeshVariantSet.h"

namespace rs::app {

// 行1つぶんの描画資源。バッチを作り直すと画像の枠の番号が変わるので、作ったバッチの世代を控える。
struct StaticRowResources {
    uint64_t generation = 0; // 0 は未作成
    bool ok = false;
    std::vector<rs::render::InstanceMatOverride> values; // 動的材質ごと(dynamicMaterialIndices の並び)
    size_t submeshSequence = 0;
    size_t failedTextures = 0; // 枠が足りずに画像なしで描く材質の数
};

// 行 draw.row の描くサブメッシュが参照する材質について、fn(材質番号, 行の材質)を呼ぶ。材質番号ごとに1回。
template <typename Row, typename Fn>
void ForEachDrawnRowMaterial(const rs::legacy_plugin::PluginRenderDefinition& definition, Row& row, Fn&& fn) {
    std::vector<size_t> visited;
    for (const rs::render::SubMesh& source : definition.mesh.submeshes) {
        const size_t index = source.materialIndex;
        const auto part = std::find_if(row.parts.begin(), row.parts.end(), [index](const auto& item) {
            return index >= item.materialFirst && index - item.materialFirst < item.materials.size();
        });
        if (part == row.parts.end() || std::find(visited.begin(), visited.end(), index) != visited.end()) continue;
        visited.push_back(index);
        fn(static_cast<uint32_t>(index), part->materials[index - part->materialFirst]);
    }
}

// 行が使う画像のうち、まだバッチに無いものを張り、行の材質の上書きと描くサブメッシュの列を作る。
// device・upload は画像を上げる一時バッチ。枠が足りない材質は、画像なしにして描く。
bool BuildStaticRowResources(ID3D12Device* device, DirectX::ResourceUploadBatch& upload,
                             rs::render::TrainInstanceBatch& batch,
                             const rs::legacy_plugin::PluginRenderDefinition& definition,
                             const StaticVariantDraw& draw, StaticRowResources& out);

// 行が描く材質の画像のパス(base・normal・orm)を out へ足す(まとめて先読みするため)。
void CollectStaticRowTexturePaths(const rs::legacy_plugin::PluginRenderDefinition& definition,
                                  const StaticVariantDraw& draw, std::vector<std::string>& out);

} // namespace rs::app
