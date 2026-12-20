//
// EmissiveSourceResolve.h - 自己発光の面のまとまりを、位置・向き・明るさ(まわりを照らす光源の元)にする
//
// まとまり(LoadedPlugin::emissiveClusters・PluginRenderDefinition::emissiveClusters)は、元にしたメッシュの部品の座標で持つ。
// 部品の行列と今の材質の Emissive を掛けて、光源の元にする。編成・情景のスロットは毎フレーム、静的バッチは焼き込みのときに
// (組ごとに)同じ関数を通す。
//
#pragma once

#include <array>
#include <cstdint>
#include <cstddef>
#include <span>
#include <vector>

#include "../../core/Math.h"
#include "../../render/effects/EmissiveClusters.h"
#include "../../render/effects/LocalLight.h"
#include "EmissiveSource.h"
#include "../../plugins/load/PluginLoader.h"
#include "../../plugins/load/PluginRenderDefinition.h"
#include "../../plugins/load/runtime/MaterialRuntime.h"

namespace rs::app {

// 今の材質を求める入力(PluginSession の同じ名前の値)。セッションの型に依存しないよう、値だけを受け取る。
struct SessionMaterialState {
    const rs::legacy_plugin::LoadedPlugin* plugin = nullptr;
    const std::vector<rs::legacy_plugin::PartMaterialRuntime>* materialRuntimes = nullptr;
    const rs::legacy_pi::ActiveTriggers* activeTriggers = nullptr;
    std::uint64_t switchGeneration = 0;
    float dayAlpha = 1.0f;
};

// 材質が今出している発光(Emissive × Diffuse のアルファ)。描画の発光はアルファの分だけ薄くなり、
// 透明にした面は光らない(ChangeAlpha で灯りを消す指定がある)。
std::array<float, 3> LitEmissive(const rs::render::Material& material);

// 材質ごとの今の LitEmissive(assemblyMesh の番号)。読込時の値に、ChangeMaterial・ChangeAlpha の今の結果を重ねる
// (描画と同じ材質の評価 PartMaterialRuntime::Apply を通す)。
std::vector<std::array<float, 3>> ResolveSessionEmissive(const SessionMaterialState& state);

// まとまり1件(clusters の clusterIndex 番目)を、部品の行列 world と材質の発光で光源の元にする。
EmissiveSource MakeClusterEmissiveSource(const rs::render::EmissiveCluster& cluster, std::uint32_t clusterIndex,
                                         const std::array<float, 3>& emissive, const rs::core::Mat4& world);

// clusterWorld(まとまりの番号, まとまり) は、そのまとまりの部品(組立の配置の番号 cluster.partIndex)の行列を返す。
// nullptr ならそのまとまりは出さない(部品が無いときと、呼び出し側が先に外したまとまり)。
// Emissive が0の材質のまとまりは、clusterWorld を呼ぶ前に外す。
template <typename ClusterWorld>
void AppendEmissiveSources(const std::vector<rs::render::EmissiveCluster>& clusters,
                           const std::vector<std::array<float, 3>>& emissiveOfMaterial, ClusterWorld&& clusterWorld,
                           std::vector<EmissiveSource>& out) {
    for (std::size_t i = 0; i < clusters.size(); ++i) {
        const rs::render::EmissiveCluster& cluster = clusters[i];
        if (cluster.materialIndex >= emissiveOfMaterial.size()) continue;
        const std::array<float, 3>& emissive = emissiveOfMaterial[cluster.materialIndex];
        if (emissive[0] <= 0.0f && emissive[1] <= 0.0f && emissive[2] <= 0.0f) continue;
        const rs::core::Mat4* world = clusterWorld(i, cluster);
        if (world == nullptr) continue;
        out.push_back(MakeClusterEmissiveSource(cluster, static_cast<std::uint32_t>(i), emissive, *world));
    }
}

// 行が選んだ候補の材質ごとの LitEmissive(定義の結合メッシュの材質の番号。選ばれていない候補の材質は0)。
std::vector<std::array<float, 3>> RowEmissiveOfMaterials(const rs::legacy_plugin::PluginRenderDefinition& definition,
                                                         const rs::legacy_plugin::PluginRenderRow& row);

// 定義の発光面のまとまり(definition.emissiveClusters の中身)のうち、行が選んだ候補のものを、パーツ定義の添字の並びの
// 行列 defPartWorlds で光源の元にして out へ足す。まとまりの番号(EmissiveSource::clusterIndex)は clusters の添字。
// nearClusters が nullptr でなければ、0のまとまりは出さない(まとまりごとの先の選り分け)。
void AppendRowEmissiveSources(const rs::legacy_plugin::PluginRenderDefinition& definition,
                              const rs::legacy_plugin::PluginRenderRow& row,
                              const std::vector<rs::render::EmissiveCluster>& clusters,
                              std::span<const rs::core::Mat4> defPartWorlds,
                              const std::vector<std::uint8_t>* nearClusters, std::vector<EmissiveSource>& out);

// 2つの光源の元の列が、並びとまとまりの番号に依らず同じか(位置・向き・半辺・明るさが1ビットまで一致)。
// 定義のまとまりと組立メッシュのまとまりは、番号の振り方と並びが違う。
bool SameEmissiveSources(std::vector<EmissiveSource> a, std::vector<EmissiveSource> b);

// 光源の元を world の行き先の座標へ移す(world は拡大を持たない前提)。
EmissiveSource TransformEmissiveSource(const EmissiveSource& source, const rs::core::Mat4& world);

// 光源の元(ワールド座標)を照らす光にして out へ足す。同じ持ち主の灯具のすぐ近くのものと、届く距離が0のものは足さない。
void AppendEmissiveLight(const EmissiveSource& source, const std::vector<rs::core::Vec3>& headlightPositions,
                         std::uint64_t key, const rs::render::LocalLightTuning& tuning,
                         std::vector<rs::render::LocalLight>& out);

} // namespace rs::app
