#pragma once

#include <cstddef>
#include <string>
#include <unordered_map>

#include "../diagnostics/PhaseTimes.h"
#include "SceneSceneryBatching.h"
#include "SceneSlotPool.h"
#include "../../sim/PlatformApproach.h"
#include "../../world/scene/SceneRegistry.h"
#include "../../world/time/GameClock.h"
#include "../../world/time/SolarPosition.h"

namespace rs::app {

class App;
struct ViewContext;

// 情景のtickの段。計測の記録が、段ごとの時間を列にする(名前は列挙の名前)。
enum class SceneryTickPhase {
    Switches,       // スイッチ(時刻・視点距離・駅の接近)と、その確定
    Pose,           // 可動部とパーツ行列
    PlatformParent, // 親に追従する番線のレール
    PickBox,        // 選ぶための箱
};

class SceneSceneryRuntime {
public:
    // 1回のtickの統計。
    struct TickStats {
        PhaseTimes<SceneryTickPhase> phases;
        size_t slots = 0;
        size_t skipped = 0;    // 動かないので飛ばしたスロット
        size_t recomputed = 0; // パーツ行列を計算し直したスロット
    };

    void Tick(App& app, rs::world::SceneRegistry& registry,
              rs::world::TrackGraph* activeGraph, std::vector<SceneSlotPool::Slot>& slots,
              uint64_t activeGraphRevision, double dt,
              const std::unordered_map<rs::world::Guid, rs::sim::StationApproachMask,
                                       rs::world::GuidHash>& approachMasks,
              const rs::world::GameClock& clock, const rs::world::SolarState& sun,
              double latitudeDeg, double nightThresholdSin, const ViewContext& view,
              bool refreshFrameSwitches);
    // 描画フレームごとに1回、個体をバッチかスロットのどちらで描くかを決めて書く。
    // バッチで描く個体はバッチへ登録し、変わったバッチだけを積み直す。スロットで描く個体は、
    // GPUのメッシュを(無ければ)上げて、姿勢・材質・アニメをスロットの MeshPipeline へ書く。
    void UpdateAnimations(App& app, std::vector<SceneSlotPool::Slot>& slots);
    const TickStats& LastTickStats() const { return lastTickStats_; }

    // 一時的な配置物(isTemporary)のスロットで、Tickが日付・時刻・_SEASONを書くか。既定は書く。
    // プラグインビューアーは、これらをビューアー設定の値のまま保つため偽にする
    // (昼夜係数・_NIGHT・_SHADOW・_ENVMAP・_CAMDISTは偽でも、フレームの最後のtickで更新する)。
    void SetWriteCalendarForTemporary(bool write) { writeCalendarForTemporary_ = write; }

private:
    // 1スロットのスイッチ(時刻・視点距離・駅の接近)を書いて、変わりうるときだけ確定する。
    // timeFrame が null のtickは、時刻スイッチと`_CAMDIST`を書かない(フレームの最後のtickだけ渡す)。
    void UpdateSlotSwitches(SceneSlotPool::Slot& slot, const rs::world::SceneEntity& entity,
                            const rs::world::TrackGraph& graph,
                            const std::unordered_map<rs::world::Guid, rs::sim::StationApproachMask,
                                                     rs::world::GuidHash>& approachMasks,
                            const TimeSwitchFrame* timeFrame, const ViewContext& view);

    bool writeCalendarForTemporary_ = true;
    SceneSceneryBatching batching_;
    TickStats lastTickStats_;
    size_t lastAnimatedSlotCount_ = SIZE_MAX;
};

} // namespace rs::app
