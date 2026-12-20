#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

#include "../mesh/Mesh.h"
#include "MeshConstants.h"

namespace rs::render {

struct MeshDrawGroup {
    uint32_t instanceListOffset = 0;
    uint32_t instanceCount = 0;
    std::span<const SubMesh> submeshes;
};

// 列全体を登録時だけ比較し、フレーム中は番号で同じ描画をまとめる。
class SubmeshSequenceRegistry {
public:
    size_t Register(std::span<const SubMesh> submeshes) {
        for (size_t i = 0; i < sequences_.size(); ++i)
            if (std::equal(submeshes.begin(), submeshes.end(), sequences_[i].begin(), sequences_[i].end())) return i;
        sequences_.emplace_back(submeshes.begin(), submeshes.end());
        return sequences_.size() - 1;
    }
    std::span<const SubMesh> At(size_t index) const { return sequences_.at(index); }
private:
    std::vector<std::vector<SubMesh>> sequences_;
};

// 空の指定は全個体・アップロード時のサブメッシュを一覧なしで描く。
template <typename Record>
void ForEachMeshDrawGroup(std::span<const MeshDrawGroup> groups, uint32_t instanceCount,
                          std::span<const SubMesh> submeshes, MeshConstants& constants,
                          Record&& record) {
    const MeshDrawGroup implicit{0, instanceCount, submeshes};
    constants.useInstanceList = groups.empty() ? 0u : 1u;
    if (groups.empty()) groups = std::span(&implicit, 1);
    for (const MeshDrawGroup& group : groups) {
        if (group.instanceCount == 0) continue;
        constants.instanceListOffset = group.instanceListOffset;
        record(group.submeshes, group.instanceCount);
    }
}

// 描くまとまりの中に pred に当たるサブメッシュがあるか。まとまりの指定が無ければアップロード時の列を見る。
// 当たらないパスは、ルートシグネチャやバッファを結び付ける前に抜ける。
template <typename Pred>
bool AnyDrawnSubmesh(std::span<const MeshDrawGroup> groups, std::span<const SubMesh> uploaded, Pred pred) {
    if (groups.empty()) return std::any_of(uploaded.begin(), uploaded.end(), pred);
    for (const MeshDrawGroup& group : groups)
        if (group.instanceCount != 0 && std::any_of(group.submeshes.begin(), group.submeshes.end(), pred))
            return true;
    return false;
}

} // namespace rs::render
