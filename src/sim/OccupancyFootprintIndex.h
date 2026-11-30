//
// OccupancyFootprintIndex.h - 全編成の占有範囲を、Sceneとedgeから引ける形にまとめた索引
//
// 閉塞の在線と移動閉塞は、どちらも全編成の占有範囲を使う。範囲は編成の占有経路から作るので重く、
// 呼ぶたびに全編成ぶん作り直すと、tickあたり「編成数×編成数×経路の長さ」になる。
// この索引はtickの入口で1回だけ作り、編成が動いて占有経路が変わったら、その編成の分だけ作り直す。
//
// 占有経路から範囲が作れない編成(経路が無い・足りない)は、軌道を後ろへ走査して範囲を求める。
// 走査の結果はポイントの開通先で変わり、開通先はtickの途中でも切り替わるので、
// この編成の範囲は索引に入れず、問い合わせのたびに求める(FallbackTrainIndices)。
//
#pragma once

#include <cstddef>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../world/alignment/Guid.h"
#include "TrainFootprint.h"

namespace rs::sim {

class OccupancyFootprintIndex {
public:
    // 占有範囲1つと、その持ち主の編成(trains内の添字)。
    struct OwnedRange {
        rs::world::OccupiedRange range;
        std::size_t trainIndex = 0;
    };

    // trainsとgraphForSceneは、この索引より長く生きること。
    OccupancyFootprintIndex(const std::vector<OccupancyTrain>& trains, GraphForScene graphForScene);

    // 編成が動いたあとに呼ぶ。その編成の範囲だけを作り直す(無い編成なら何もしない)。
    void RefreshTrain(TrainId trainId);

    const std::vector<OccupancyTrain>& Trains() const { return *trains_; }
    const GraphForScene& GraphForSceneFn() const { return graphForScene_; }

    // 編成の占有範囲(Sceneの番号つき)。占有経路から作れなかった編成は、索引を作ったときの走査結果。
    const std::vector<rs::world::OccupiedRangeAcrossScenes>& FootprintOf(std::size_t trainIndex) const {
        return footprints_[trainIndex];
    }

    // 占有経路から作った範囲のうち、そのSceneのedgeにかかるもの。並びは編成の添字の順、同じ編成の中では範囲の順。
    const std::vector<OwnedRange>* PathRangesOnEdge(std::size_t sceneIndex, const rs::world::Guid& edge) const;

    // 占有経路から範囲が作れず、問い合わせのたびに走査する編成(添字の昇順)。
    const std::vector<std::size_t>& FallbackTrainIndices() const { return fallbackTrainIndices_; }

    // trainIdの編成(無ければnullptr)。
    const OccupancyTrain* FindTrain(TrainId trainId) const;

private:
    using RangesByEdge = std::unordered_map<rs::world::Guid, std::vector<OwnedRange>, rs::world::GuidHash>;

    // 編成の範囲を作り、占有経路から作れたものだけをedgeの表へ入れる。
    void AddTrain(std::size_t trainIndex);
    void RemoveTrainFromEdges(std::size_t trainIndex);

    const std::vector<OccupancyTrain>* trains_ = nullptr;
    GraphForScene graphForScene_;
    std::vector<std::vector<rs::world::OccupiedRangeAcrossScenes>> footprints_;
    std::vector<bool> fromPath_;
    std::unordered_map<std::size_t, RangesByEdge> pathRangesBySceneAndEdge_;
    std::vector<std::size_t> fallbackTrainIndices_;
    std::unordered_map<TrainId, std::size_t, rs::world::GuidHash> trainIndexById_;
};

} // namespace rs::sim
