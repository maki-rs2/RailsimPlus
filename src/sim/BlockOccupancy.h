#pragma once

#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../world/alignment/TrackForwardScan.h"
#include "../world/alignment/TrackPosition.h"
#include "../world/alignment/WarpForwardScan.h"
#include "../world/scene/TrainId.h"
#include "TrainFootprint.h"
#include "TrainOccupiedPath.h"
#include "../world/alignment/Guid.h"

namespace rs::world {
struct TrackGraph;
} // namespace rs::world

namespace rs::sim {

using rs::world::TrainId;

class OccupancyFootprintIndex;

// 移動閉塞の探索で最も近かった在線の持ち主と、その接触点(持ち主のフットプリントの端)。
struct NearestOccupant {
    TrainId trainId = rs::world::NilGuid();
    rs::world::Guid edge = rs::world::NilGuid();
    double s = 0.0;
};

struct BlockOccupancy {
    std::vector<TrainId> occupantTrainIds;
};

using BlockOccupancySnapshot =
    std::unordered_map<rs::world::Guid, BlockOccupancy, rs::world::GuidHash>;

std::optional<double> FindNearestOccupiedAheadAcrossScenes(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene,
    const rs::world::WarpLinkTable& warpTable, size_t startScene,
    const rs::world::TrackPosition& start, TrainId ownTrainId,
    const std::vector<OccupancyTrain>& trains, double maxSearchM,
    const rs::world::NodeSlotOverride* slotOverride = nullptr,
    NearestOccupant* nearest = nullptr);
std::optional<double> FindNearestOccupiedAheadAcrossScenes(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene,
    const rs::world::WarpLinkTable& warpTable, size_t startScene,
    const rs::world::TrackPosition& start, TrainId ownTrainId,
    const std::vector<OccupancyTrain>& trains, double maxSearchM,
    const rs::world::ForwardScanSpan& span,
    const rs::world::NodeSlotOverride* slotOverride = nullptr,
    NearestOccupant* nearest = nullptr);
// 上の2つと同じ探索を、tickの入口で作った占有範囲の索引から行う(tickの中で何度も呼ぶ側はこちら)。
// spanがnullptrなら、前方の走査もここで行う。
std::optional<double> FindNearestOccupiedAheadAcrossScenes(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene,
    const rs::world::WarpLinkTable& warpTable, size_t startScene,
    const rs::world::TrackPosition& start, TrainId ownTrainId,
    const OccupancyFootprintIndex& index, double maxSearchM,
    const rs::world::ForwardScanSpan* span,
    const rs::world::NodeSlotOverride* slotOverride = nullptr,
    NearestOccupant* nearest = nullptr);

// 相手(other)が、dtSeconds秒のあいだに自分へ近づく距離[m]。移動閉塞は相手を静止物として
// 距離を測るので、向かい合う場合は相手が1tickで進む分だけ距離が実際より長く見える。
// 接触点(contact)が相手の先頭(ノーズ)なら、前進中の相手は自分へ向かってくる。接触点が相手の
// 後端なら、後退中の相手が自分へ向かってくる。それ以外(追従して離れる相手・停止中)は0。
double ClosingTravelM(const OccupancyTrain& other, const NearestOccupant& contact,
                      double dtSeconds);

// 全編成ぶんの在線判定を行う。graphを書き換えない純関数。
BlockOccupancySnapshot ComputeBlockOccupancy(const rs::world::TrackGraph& graph,
                                             const std::vector<OccupancyTrain>& trains,
                                             size_t sceneIndex = 0);
// 上と同じ判定を、tickの入口で作った占有範囲の索引から行う(Sceneごとに範囲を作り直さない)。
BlockOccupancySnapshot ComputeBlockOccupancy(const rs::world::TrackGraph& graph,
                                             const OccupancyFootprintIndex& index,
                                             size_t sceneIndex = 0);

// trainId以外の編成が在線している閉塞のguid集合。ポイント在線ガード用で、
// 通過しようとしている編成自身の在線ではガードしない(RailSim IIのCRailWay::CheckRailBlockの
// `blockuser != group`と同じ)。
std::unordered_set<rs::world::Guid, rs::world::GuidHash> BlocksOccupiedByOtherTrains(
    const BlockOccupancySnapshot& snapshot, TrainId trainId);

class BlockOccupancyTracker {
public:
    void Update(BlockOccupancySnapshot next) {
        previous_ = std::move(current_);
        current_ = std::move(next);
    }
    const BlockOccupancySnapshot& Current() const { return current_; }
    const BlockOccupancySnapshot& Previous() const { return previous_; }
    // 在線の履歴を捨てる(別のレイアウトへ移るとき)。
    void Clear() {
        current_ = {};
        previous_ = {};
    }

private:
    BlockOccupancySnapshot current_;
    BlockOccupancySnapshot previous_;
};

} // namespace rs::sim
