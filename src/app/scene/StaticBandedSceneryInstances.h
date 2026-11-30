//
// StaticBandedSceneryInstances.h - 静的配置の「バンド・共有状態別バリアント」管理
//
// 静的インスタンス化された情景のうち、配置の行列を積み直すもの(StaticMeshVariantSet::NeedsMembers)を扱う。
// ひとつは、_CAMDISTまたは共有状態(_NIGHT/_SEASON/_SHADOW/_ENVMAP)を参照してバリアントが2個以上あるもので、
// 配置ごとにカメラ距離からバンドを決め、シーン共通の共有状態の値から状態を決めて(CamDistBandAssigner)、
// バリアントが変わった配置が入るバッチだけを積み直す。もうひとつはカメラ・光の方を向くもので、
// 基準姿勢の向きが変わったときに、そのバッチの配置の行列を作り直す。GPUには依存せず、積み直しの操作は
// 関数オブジェクトで受ける(実際のInstanceBatchManagerへの結線はSceneRenderer側)。
//
#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../render/instancing/OrientedInstance.h"
#include "../../world/alignment/Guid.h"
#include "CamDistBandAssigner.h"
#include "StaticMeshVariantSet.h"

namespace rs::app {

class StaticBandedSceneryInstances {
public:
    // 変化したバッチキーの配置を空にする操作(InstanceBatchManager::ClearInstances(keys))。
    using ClearKeysFn = std::function<void(const std::unordered_set<std::string>&)>;
    // バッチキーへ配置を1つ足す操作(InstanceBatchManager::AddInstance)。
    using AddInstanceFn = std::function<void(const std::string&, const float world[16])>;

    // バッチキーの配置を instances に置き換える操作(InstanceBatchManager::ReplaceInstances)。
    using ReplaceFn = std::function<void(const std::string&, std::span<const rs::render::OrientedInstance>)>;

    // グループもメンバも全部消す(リビルドの先頭で呼ぶ)。視点は保持する。
    void Reset();

    // baseKey(MakeStaticInstanceKey)のバリアント集合を1グループとして登録し、番号を返す。
    size_t AddGroup(const std::string& baseKey, const StaticMeshVariantSet& variants);

    // groupIndexのグループへ配置を足す。位置はworld(列優先4x4)の平行移動成分m[12..14]で、
    // スロット経路(UpdateSceneryCamDist)と同じ。id は後から MoveFacingMember で動かす個体の指定。
    void AddMember(size_t groupIndex, const float world[16], const rs::world::Guid& id = {});

    // 向きを変える配置を動かし、次の更新でそのバッチを積み直す。対象の個体が無ければ偽。
    bool MoveFacingMember(const rs::world::Guid& id, const float world[16]);

    // 最新の視点と視野角を保存する(毎フレーム)。
    void SetView(const float eye[3], float viewerFovYRadians);

    size_t MemberCount() const { return assigner_.MemberCount(); }

    // 更新間隔(intervalSeconds)に達していれば全メンバのバリアントを再計算し、変化したキーを
    // clearKeysで空にしてから、そのキーの配置をaddInstanceで積み直す。視点が未設定なら何もしない。
    // sharedは現在の共有状態の値。登録済みグループが参照する軸の値が前回から変わっていたら、
    // 更新間隔を待たずに再計算する。
    // 向きを変えるグループのキーはここでは積まず、次の ApplyViewFacing の対象にする。
    // 積み直したキーの数を返す。intervalSeconds<=0は毎フレーム更新。
    size_t ApplyPending(double nowSeconds, double intervalSeconds,
                        const rs::world::SceneSharedSwitchValues& shared,
                        const ClearKeysFn& clearKeys, const AddInstanceFn& addInstance);

    // 向きを変える配置の行列を、world(ワールドの基準姿勢)の向きで作り直してreplaceで積む。対象は、
    // 使う基準姿勢の向きが前回から変わったキーと、配置の割り当てや位置が変わったキー。積んだキーの数を返す。
    size_t ApplyViewFacing(const SystemJointFrames& world, const ReplaceFn& replace);

private:
    void SetWorld(size_t member, const float world[16]);
    CamDistBandAssigner assigner_;
    std::vector<std::array<float, 16>> worlds_; // メンバ番号→ワールド行列
    std::vector<size_t> groupOfMember_;          // メンバ番号→グループ番号
    std::vector<rs::core::Mat4> inverses_;       // メンバ番号→配置の逆行列(向きを変えないものは恒等)
    std::vector<std::optional<ViewFacing>> facings_;     // グループ番号→向きの中心
    std::unordered_map<std::string, size_t> facingKeys_; // 向きを変えるバッチキー→グループ番号
    std::unordered_map<rs::world::Guid, size_t, rs::world::GuidHash> facingMembers_; // 個体→メンバ番号
    std::unordered_set<std::string> pendingFacingKeys_; // 割り当てか位置が変わって、積み直しを待つキー
    std::optional<SystemJointFrames> appliedFrames_;    // 最後に行列を作った基準姿勢
    std::vector<rs::render::OrientedInstance> facingScratch_;
    float eye_[3] = {0.0f, 0.0f, 0.0f};
    float fovYRadians_ = 0.0f;
    bool hasView_ = false;
};

} // namespace rs::app
