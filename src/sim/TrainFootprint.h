//
// TrainFootprint.h - 編成1本の占有範囲(物理フットプリント)を求める
//
// 閉塞の在線・移動閉塞・占有範囲の索引(OccupancyFootprintIndex)が共有する、いちばん下の部品。
//
#pragma once

#include <cstddef>
#include <vector>

#include "../world/alignment/TrackForwardScan.h"
#include "../world/alignment/TrackPosition.h"
#include "../world/alignment/WarpForwardScan.h"
#include "../world/scene/TrainId.h"
#include "TrainOccupiedPath.h"

namespace rs::world {
struct TrackGraph;
} // namespace rs::world

namespace rs::sim {

using rs::world::TrainId;

// 在線クエリの入力(編成1本ぶん)。呼び出し側が毎tick組み立てる。
struct OccupancyTrain {
    TrainId trainId = rs::world::NilGuid();
    rs::world::TrackPosition head;
    double trainLengthM = 0.0;
    size_t sceneIndex = 0;
    const TrainOccupiedPath* occupiedPath = nullptr;
    GraphForScene graphForScene;
    // 現在の速度[km/h]。前進が正、後退が負。移動閉塞が、向かってくる相手が1tickで進む距離を
    // 見積もるのに使う(既定の0は静止として扱う)。
    double speedKmh = 0.0;
};

// sceneIndexの軌道だけを引く関数(呼び出し側が1つのSceneの軌道しか持たないときに使う)。
// graphはこの関数より長く生きること。
GraphForScene GraphForSingleScene(const rs::world::TrackGraph& graph, size_t sceneIndex);

// 編成1本の物理フットプリント(headから-head.dirへtrainLengthM分)を占有区間として返す。
// ComputeBlockOccupancyと移動閉塞の
// 双方が使う共通ロジック。graphを書き換えない純関数。
std::vector<rs::world::OccupiedRange> ComputeTrainFootprintRanges(
    const rs::world::TrackGraph& graph, const OccupancyTrain& train, size_t sceneIndex = 0);

// 編成1本の物理フットプリントを、Sceneの番号つきで返す。占有経路から作れればそれを使い
// (train.graphForSceneが無ければgraphForSceneで軌道を引く)、作れなければ
// train.sceneIndexの軌道を後ろへ走査する。outFromPathには、占有経路から作れたかを返す。
std::vector<rs::world::OccupiedRangeAcrossScenes> ComputeTrainFootprintAcrossScenes(
    const OccupancyTrain& train, const GraphForScene& graphForScene, bool* outFromPath = nullptr);

} // namespace rs::sim
