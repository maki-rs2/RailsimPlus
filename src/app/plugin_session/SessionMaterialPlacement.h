//
// SessionMaterialPlacement.h - 材質の配置と、定義と行から作ったメッシュへ材質を書く経路
//
// PluginRuntimeApplier.h から切り出した型。スロットの控え(SceneSlotPool)が持つので、
// 重い PluginRuntimeApplier.h を読み込まずに済むようにする。
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "../../plugins/load/runtime/MaterialRuntime.h"

namespace rs::legacy_plugin {
class PartMaterialRuntime;
}

namespace rs::app {

struct SessionMaterialPlacement {
    int partDefIndex = -1;
    uint32_t matBase = 0;
    const rs::legacy_plugin::PartMaterialRuntime* material = nullptr;
    // この配置が持つ材質の数(パーツの、選ばれた候補の材質数)。材質の番号がこれ以上の結果は、
    // 隣の配置の材質へはみ出すので書かない。
    uint32_t materialCount = 0;

    // 配置の中の材質の番号 materialId を、書き込み先(結合メッシュ全体で totalMaterialCount 個)の番号へ直す。
    // 範囲外なら false。
    bool Resolve(int materialId, size_t totalMaterialCount, uint32_t& index) const {
        if (materialId < 0 || static_cast<uint32_t>(materialId) >= materialCount) return false;
        index = matBase + static_cast<uint32_t>(materialId);
        return index < totalMaterialCount;
    }
};

// 共有ランタイムの材質の結果を、個体ごとにスイッチの世代を鍵にして控える。ランタイム側の控え(ApplyCached)は
// 個体をまたいで共有されるので使えない。配置が変わったとき(メッシュを上げ直したとき)は呼び出し側が捨てる。
struct RowMaterialResultCache {
    uint64_t generation = ~uint64_t(0);
    // 配置と同じ並びの、配置ごとの結果。
    std::vector<std::vector<rs::legacy_plugin::MaterialApplyResult>> perPlacement;
    void Reset() { generation = ~uint64_t(0); perPlacement.clear(); }
};

// 定義と行から作ったスロットのメッシュへ材質を書くときの経路。評価はバッチと同じ(定義側の配置。結合メッシュの番号)で、
// 書き込み先の番号だけを、上げたメッシュの番号へ写す。写し先の無い番号は書かない。
struct RowMaterialRoute {
    std::span<const SessionMaterialPlacement> placements;
    // 結合メッシュの材質の番号 → 上げたメッシュの材質の番号(rs::legacy_plugin::BuildRowMesh の出力)。
    std::span<const uint32_t> materialMap;
    // 評価の結果の控え。無ければ毎回評価する。
    RowMaterialResultCache* resultCache = nullptr;
};

} // namespace rs::app
