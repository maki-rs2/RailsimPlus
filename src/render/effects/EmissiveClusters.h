//
// EmissiveClusters.h - 自己発光の材質の面を、まわりを照らす光源にするための「まとまり」に分ける純関数
//
// 同じ部品・同じ材質で頂点を共有する三角形をつなぎ、広すぎるまとまりは格子で割る。まとまりごとに、
// 部品の座標での中心・面の向き・面積・面に沿った長方形と、テクスチャの色(明るい画素ほど重い平均)を控える。
// 実行時の明るさ(今の Emissive)は使う側が掛ける。画像の読込は呼び出し側の関数に任せる(GPU には依存しない)。
//
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../mesh/Mesh.h"

namespace rs::render {

struct EmissiveClusterTuning {
    float maxClusterSize = 2.0f;   // まとまりの広さの上限[m]。超えたらこの大きさの格子で割る
    float weightExponent = 2.0f;   // テクスチャの色を平均するときの、明るさの重みの指数
    float litThreshold = 0.1f;     // これより明るい画素を「発光している」とみなす(リニアの明るさ)
};

// まとまり1件。座標は組立メッシュの部品(partIndex)の座標。
struct EmissiveCluster {
    std::uint32_t partIndex = 0;      // 組立メッシュの頂点の partIndex(組立の配置の並び)
    std::uint32_t materialIndex = 0;  // 組立メッシュの材質の番号
    float center[3] = {0.0f, 0.0f, 0.0f};
    float normal[3] = {0.0f, 1.0f, 0.0f};
    float area = 0.0f;                // 面の向きへ射影した面積[m²](曲がった面は、広げた面積より小さい)
    // まとまりを置き換える長方形の半辺(中心から辺までのベクトル)。面の中で頂点がいちばん広がる向きを halfU にとり、
    // 長方形の面積(4 × |halfU| × |halfV|)が area に合うように縮める。cross(halfU, halfV) は normal の向き。
    float halfU[3] = {0.0f, 0.0f, 0.0f};
    float halfV[3] = {0.0f, 0.0f, 0.0f};
    float color[3] = {1.0f, 1.0f, 1.0f};  // テクスチャの色(リニア。明るさで重み付けした平均)
    float litFraction = 1.0f;         // 面積のうち発光している画素の割合
};

// RGBA8 の画像。pixels は呼び出しの間だけ生きていればよい。
struct EmissiveImageView {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    const std::uint8_t* rgba = nullptr;
};

// テクスチャのパスから画像を引く。読めなければ nullopt(テクスチャ無しと同じく白として扱う)。
using EmissiveImageLookup = std::function<std::optional<EmissiveImageView>(const std::string& path)>;

// mesh のうち candidateMaterials が真の材質の面だけを持つ小さいメッシュ(別のスレッドへ渡す写し)。
// 頂点は面が使うものだけで、材質の並びと番号は変えない。まとまりを作った結果は、元のメッシュと同じになる。
Mesh ExtractEmissiveMesh(const Mesh& mesh, const std::vector<bool>& candidateMaterials);

// candidateMaterials[i] が真の材質(実行時に発光しうる材質)の面だけを対象にする。
// 長さが材質数より短ければ、足りない分は対象外。色が真っ黒のまとまりは返さない。
std::vector<EmissiveCluster> BuildEmissiveClusters(const Mesh& mesh, const std::vector<bool>& candidateMaterials,
                                                   const EmissiveImageLookup& lookupImage,
                                                   const EmissiveClusterTuning& tuning);

} // namespace rs::render
