//
// EmissiveSource.h - 自己発光の面の光源の元(位置・向き・明るさ)のデータ
//
// 作り方は EmissiveSourceResolve.h。静的バッチの焼き込みの結果が持つので、データだけを別のヘッダに置く。
//
#pragma once

#include <cstdint>
#include <vector>

#include "../../core/Math.h"

namespace rs::app {

// 光源の元1件。座標は partWorld が返す行列の行き先(スロットはワールド、静的バッチは個体の座標)。
struct EmissiveSource {
    std::uint32_t clusterIndex = 0;  // まとまりの添字(フレームをまたいで同じ光源を見分けるキーに使う)
    rs::core::Vec3 position;
    rs::core::Vec3 normal;           // 正規化済み
    rs::core::Vec3 halfU;            // まとまりを置き換える長方形の半辺(EmissiveCluster::halfU を同じ行列で移したもの)
    rs::core::Vec3 halfV;
    float radiance[3] = {0.0f, 0.0f, 0.0f};  // 今の Emissive × 材質のアルファ × テクスチャの色 × 発光の割合 × 面積
};

// 静的バッチの組1つ分の光源の元(個体の座標)。radius は個体の原点から光源の元の長方形の端までの距離の最大で、
// 毎フレーム、カメラから遠い個体を変換の前に飛ばすのに使う。
struct EmissiveSourceSet {
    std::vector<EmissiveSource> sources;
    float radius = 0.0f;
};

} // namespace rs::app
