#pragma once

#include <cstddef>
#include <vector>

namespace rs::render { struct Mesh; }
namespace rs::legacy_plugin {

struct LoadedPlugin;

struct CandidateBufferRange {
    size_t first = 0;
    size_t count = 0;
};

// (パーツ × 候補)の1行。並びはパーツ定義の添字の順で、同じパーツの中は候補 -1, 0, 1, ... の順。
// 範囲は、全候補を並べた1本の結合バッファの中の位置を表す。
struct CandidateLayoutRow {
    int partDefIndex = -1;
    int variantIndex = -1; // -1=基本モデル(ChangeModel を持たないパーツは -1 の1行だけ)、i>=0=changeModels[i]
    CandidateBufferRange vertices, indices, materials, submeshes;
    float aabbMin[3] = {}; // 候補のスケールを焼いたあとの箱
    float aabbMax[3] = {};
    bool ok = false; // false=空指定または読込失敗で、選ばれるとパーツを消す候補(範囲は空)
};

// メッシュは複製せず、全候補を連結したときの範囲だけを定義のコピー間で共有する。
struct CandidateLayout {
    std::vector<CandidateLayoutRow> rows;
    size_t vertexCount = 0;
    size_t indexCount = 0;
    size_t materialCount = 0;
    size_t submeshCount = 0;

    size_t BufferBytes() const;
};

CandidateLayout BuildCandidateLayout(const LoadedPlugin& plugin);
// 配置表の全候補を結合したメッシュ。BuildPluginRenderDefinition が作って、定義(PluginRenderDefinition::mesh)に持たせる。
rs::render::Mesh BuildCandidateMesh(const LoadedPlugin& plugin, const CandidateLayout& layout);

} // namespace rs::legacy_plugin
