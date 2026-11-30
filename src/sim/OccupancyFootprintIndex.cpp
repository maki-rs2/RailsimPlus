#include "OccupancyFootprintIndex.h"

#include <algorithm>

namespace rs::sim {

OccupancyFootprintIndex::OccupancyFootprintIndex(const std::vector<OccupancyTrain>& trains,
                                                 GraphForScene graphForScene)
    : trains_(&trains), graphForScene_(std::move(graphForScene)) {
    footprints_.resize(trains.size());
    fromPath_.assign(trains.size(), false);
    trainIndexById_.reserve(trains.size());
    for (std::size_t trainIndex = 0; trainIndex < trains.size(); ++trainIndex) {
        trainIndexById_.emplace(trains[trainIndex].trainId, trainIndex);
        AddTrain(trainIndex);
    }
}

void OccupancyFootprintIndex::AddTrain(std::size_t trainIndex) {
    bool fromPath = false;
    footprints_[trainIndex] =
        ComputeTrainFootprintAcrossScenes((*trains_)[trainIndex], graphForScene_, &fromPath);
    fromPath_[trainIndex] = fromPath;
    if (!fromPath) {
        const std::vector<std::size_t>::iterator position =
            std::lower_bound(fallbackTrainIndices_.begin(), fallbackTrainIndices_.end(), trainIndex);
        fallbackTrainIndices_.insert(position, trainIndex);
        return;
    }
    // edgeごとの並びを編成の添字の順に保つ(移動閉塞は、距離が同じなら先に並ぶ範囲を採る)。
    for (const rs::world::OccupiedRangeAcrossScenes& range : footprints_[trainIndex]) {
        std::vector<OwnedRange>& ranges = pathRangesBySceneAndEdge_[range.sceneIndex][range.edge];
        const std::vector<OwnedRange>::iterator position = std::upper_bound(
            ranges.begin(), ranges.end(), trainIndex,
            [](std::size_t index, const OwnedRange& owned) { return index < owned.trainIndex; });
        ranges.insert(position, OwnedRange{{range.edge, range.sBegin, range.sEnd}, trainIndex});
    }
}

void OccupancyFootprintIndex::RemoveTrainFromEdges(std::size_t trainIndex) {
    if (!fromPath_[trainIndex]) {
        std::erase(fallbackTrainIndices_, trainIndex);
        return;
    }
    for (const rs::world::OccupiedRangeAcrossScenes& range : footprints_[trainIndex]) {
        const std::unordered_map<std::size_t, RangesByEdge>::iterator sceneIt =
            pathRangesBySceneAndEdge_.find(range.sceneIndex);
        if (sceneIt == pathRangesBySceneAndEdge_.end()) continue;
        const RangesByEdge::iterator edgeIt = sceneIt->second.find(range.edge);
        if (edgeIt == sceneIt->second.end()) continue;
        std::erase_if(edgeIt->second,
                      [trainIndex](const OwnedRange& owned) { return owned.trainIndex == trainIndex; });
        if (edgeIt->second.empty()) sceneIt->second.erase(edgeIt);
    }
}

void OccupancyFootprintIndex::RefreshTrain(TrainId trainId) {
    const std::unordered_map<TrainId, std::size_t, rs::world::GuidHash>::const_iterator found =
        trainIndexById_.find(trainId);
    if (found == trainIndexById_.end()) return;
    RemoveTrainFromEdges(found->second);
    AddTrain(found->second);
}

const std::vector<OccupancyFootprintIndex::OwnedRange>* OccupancyFootprintIndex::PathRangesOnEdge(
    std::size_t sceneIndex, const rs::world::Guid& edge) const {
    const std::unordered_map<std::size_t, RangesByEdge>::const_iterator sceneIt =
        pathRangesBySceneAndEdge_.find(sceneIndex);
    if (sceneIt == pathRangesBySceneAndEdge_.end()) return nullptr;
    const RangesByEdge::const_iterator edgeIt = sceneIt->second.find(edge);
    return edgeIt == sceneIt->second.end() ? nullptr : &edgeIt->second;
}

const OccupancyTrain* OccupancyFootprintIndex::FindTrain(TrainId trainId) const {
    const std::unordered_map<TrainId, std::size_t, rs::world::GuidHash>::const_iterator found =
        trainIndexById_.find(trainId);
    return found == trainIndexById_.end() ? nullptr : &(*trains_)[found->second];
}

} // namespace rs::sim
