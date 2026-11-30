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
#include "../../world/scene/SceneRegistry.h"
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
// SceneRegistry::TakePendingSwitchChanges()の結果に、SignalModelSet::TakePendingSwitchChanges()の
// 結果を足したもの(個体はどちらからでも引く)。
// 次のどれかに当たったら何もせずfalseを返す(呼び出し側は全再構築へ戻す):
// 個体が見つからない/Sceneryでない・孤立Pier/旧キーか新キーがバリアント管理の対象
// (NeedsMembers)/バリアントが1個でない。
// 静的化の判定を通らない(スロット経路の)キーはバッチを持たないので、全再構築と同じく対象外として扱う。
bool ApplySwitchChangesToSceneryInstances(
    const EditorViewportContext& ctx,
    const std::vector<rs::world::SceneRegistry::SwitchChange>& changes);

// 位置が変わった個体について、そのバッチだけを積み直す。カメラ・光の方を向く個体は、バリアント管理の中の
// 行列を差し替える。戻り値の意味は ApplySwitchChangesToSceneryInstances と同じ。
bool ApplyPlacementChangesToSceneryInstances(
    const EditorViewportContext& ctx,
    const std::vector<rs::world::SceneRegistry::PlacementChange>& changes);

} // namespace rs::app
