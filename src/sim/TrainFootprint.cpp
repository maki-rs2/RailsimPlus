#include "TrainFootprint.h"

#include <algorithm>

#include "../world/alignment/TrackGraph.h"

namespace rs::sim {

GraphForScene GraphForSingleScene(const rs::world::TrackGraph& graph, size_t sceneIndex) {
    return [&graph, sceneIndex](size_t requestedSceneIndex) -> const rs::world::TrackGraph* {
        return requestedSceneIndex == sceneIndex ? &graph : nullptr;
    };
}

std::vector<rs::world::OccupiedRangeAcrossScenes> ComputeTrainFootprintAcrossScenes(
    const OccupancyTrain& train, const GraphForScene& graphForScene, bool* outFromPath) {
    if (outFromPath != nullptr) *outFromPath = false;
    if (train.occupiedPath != nullptr) {
        // graphForSceneはtrain.sceneIndex以外のsceneも解決できるため、warpを跨いで
        // 延びた占有区間も、それぞれのsceneIndexつきで拾える。
        const GraphForScene& pathGraphForScene = train.graphForScene ? train.graphForScene : graphForScene;
        std::vector<rs::world::OccupiedRangeAcrossScenes> pathRanges =
            OccupiedRangesFromPath(*train.occupiedPath, pathGraphForScene, train.trainLengthM);
        if (!pathRanges.empty()) {
            if (outFromPath != nullptr) *outFromPath = true;
            return pathRanges;
        }
    }
    const rs::world::TrackGraph* graph = graphForScene(train.sceneIndex);
    if (graph == nullptr) return {};
    rs::world::TrackPosition backwardStart = train.head;
    backwardStart.direction = -backwardStart.direction;
    const std::vector<rs::world::OccupiedRange> ranges = rs::world::ScanOccupiedRangesAhead(
        *graph, backwardStart, std::max(0.0, train.trainLengthM));
    std::vector<rs::world::OccupiedRangeAcrossScenes> result;
    result.reserve(ranges.size());
    for (const rs::world::OccupiedRange& range : ranges) {
        result.push_back({train.sceneIndex, range.edge, range.sBegin, range.sEnd});
    }
    return result;
}

std::vector<rs::world::OccupiedRange> ComputeTrainFootprintRanges(
    const rs::world::TrackGraph& graph, const OccupancyTrain& train, size_t sceneIndex) {
    // 渡されたgraphはsceneIndexのもの。占有経路はtrain.graphForSceneがあれば他のSceneへも延びるので、
    // 範囲を作ってからsceneIndexのぶんだけを返す。
    const std::vector<rs::world::OccupiedRangeAcrossScenes> footprint =
        ComputeTrainFootprintAcrossScenes(train, GraphForSingleScene(graph, sceneIndex));
    std::vector<rs::world::OccupiedRange> ranges;
    for (const rs::world::OccupiedRangeAcrossScenes& range : footprint) {
        if (range.sceneIndex != sceneIndex) continue;
        ranges.push_back({range.edge, range.sBegin, range.sEnd});
    }
    return ranges;
}

} // namespace rs::sim
