//
// ViewportSceneryInstances.h - 個別配置物(Scenery)の静的インスタンスバッチの収集と配置の登録
//
// RebuildDiscretePlacementInstances(ViewportPlacementInstances.cpp)から呼ばれる。
// _CAMDISTまたは共有状態(_NIGHT/_SEASON/_SHADOW/_ENVMAP)を参照する配置(バリアントが複数)はバリアント別の
// バッチキーで管理し、配置はStaticBandedSceneryInstances(SceneRenderer所有)へ登録する。
//
#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../render/mesh/Mesh.h"
#include "../../world/scene/SceneEntity.h"
#include "../../world/scene/SceneRegistry.h"
#include "../scene/SceneRenderer.h"
#include "../scene/StaticMeshVariantSet.h"
#include "EditorViewport.h"
#include "../scene/TrackLightSources.h"

namespace rs::app {

// 架線柱・橋脚のバッチに光源の元があれば、配置1件ぶんを world で置いて list へ足す。
void AppendBatchLights(const std::unordered_map<std::string, ModelLights>& batchLights, const std::string& batchKey,
                       const rs::core::Mat4& world, const rs::render::LocalLightTuning& tuning, TrackLightList& list);

// バリアント切り替え対象の基底キー→StaticBandedSceneryInstancesのグループ番号。
using BandedGroupIndexMap = std::unordered_map<std::string, size_t>;

// SceneRegistryのScenery全件と、信号プラグインのモデル(SceneRenderer::SignalModels。
// SceneRegistryには入れない)から、必要なバッチ(静的メッシュ)をpendingへ積む。
// 孤立Pierはtrack plugin側と同じキー規則でtrackPluginSeenへ載せる。
// 配置の行列を積み直すもの(StaticMeshVariantSet::NeedsMembers。バリアントの切り替えか、カメラ・光の
// 方を向くもの)は、バリアントごとのキーで積み、グループをSceneRendererのバリアント管理へ登録して
// bandedGroupsへ控える(呼び出し前にReset済みであること)。
// 積んだバッチ数(バリアント含む)をoutBatchCountへ加算する。
void CollectSceneryBatches(const EditorViewportContext& ctx,
                           std::unordered_set<std::string>& trackPluginSeen,
                           std::vector<PendingInstanceBatch>& pending,
                           std::unordered_map<std::string, ModelLights>& batchLights,
                           BandedGroupIndexMap& bandedGroups, int& outBatchCount);

// SceneRegistryのScenery全件と信号プラグインのモデルの配置を登録する。バリアント管理対象はAddMember、それ以外は
// batchOkが真のキーへAddInstanceする。登録した配置数を返す。
int AddSceneryInstances(const EditorViewportContext& ctx,
                        const std::unordered_map<std::string, bool>& batchOk,
                        const std::unordered_map<std::string, ModelLights>& batchLights,
                        const BandedGroupIndexMap& bandedGroups);

// スイッチ値だけが変わった個体について、旧キーと新キーのバッチだけを積み直す
// (RebuildDiscretePlacementInstancesの全再構築を避ける)。changesは
// SceneRegistry::TakePendingSwitchChanges()の結果(信号モデルの変更も含む。
// 個体はレジストリと信号モデルのどちらからでも引く)。
// 次のどれかに当たったら何もせずfalseを返す(呼び出し側は全再構築へ戻す):
// 個体が見つからない/Sceneryでない・孤立Pier/バリアント管理の対象(NeedsMembers)の組が
// 定義単位で描く組でない/バリアント管理の対象でない組のバリアントが1個でない。
// 帯を持つ組・向きを変える組は、個体を帯の管理から抜いて新しい組のグループへ入れ直す。
// 静的化の判定を通らない(スロット経路の)キーはバッチを持たないので、全再構築と同じく対象外として扱う。
bool ApplySwitchChangesToSceneryInstances(
    const EditorViewportContext& ctx,
    const std::vector<rs::world::SceneRegistry::SwitchChange>& changes);

// 位置が変わった個体について、そのバッチだけを積み直す。帯を持つ個体とカメラ・光の方を向く個体は、
// バリアント管理の中の位置と行列を差し替える。戻り値の意味は ApplySwitchChangesToSceneryInstances と同じ。
bool ApplyPlacementChangesToSceneryInstances(
    const EditorViewportContext& ctx,
    const std::vector<rs::world::SceneRegistry::PlacementChange>& changes);

// --- 全再構築(ViewportSceneryInstances.cpp)と差分更新(ViewportSceneryInstanceDiff.cpp)が共通で使う部品 ---

// 孤立Pier(PierLinkに紐付かないPier)か。真なら outEntry に登録情報を返す。
bool IsOrphanPier(const EditorViewportContext& ctx, const rs::world::SceneEntity& entity,
                  const TrackPluginEntry*& outEntry);

// 静的バッチで描く個体の灯具と自己発光の面を、一覧(StaticHeadlightRoster)へ入れ直す。
void UpdateHeadlightRoster(const EditorViewportContext& ctx, const rs::world::SceneEntity& entity);

// 非バリアント切り替えのSceneryを、解決済みのバッチキーへ1配置として積む。
void AddStaticSceneryInstance(const EditorViewportContext& ctx, const rs::world::SceneEntity& entity,
                              const std::string& batchKey);

// 描画対象のScenery系エンティティ全件。SceneRegistryの個体に加え、信号プラグインのモデル
// (SignalModelSet。SceneRegistryには入れない)も同じ経路で扱う。
template <typename Fn>
void ForEachDrawnEntity(const EditorViewportContext& ctx, Fn&& fn) {
    for (const rs::world::SceneEntity& entity : ctx.sceneRegistry.Entities()) {
        if (rs::world::MayUseStaticInstancing(entity)) fn(entity); // 一時的な配置物はスロット側だけで描く
    }
    for (const rs::world::SceneEntity& entity : ctx.sceneRenderer.SignalModels().Entities()) fn(entity);
}

} // namespace rs::app
