#include "BlockOccupancy.h"
#include "OccupancyFootprintIndex.h"
#include "SimTuning.h"

#include <algorithm>
#include <cmath>

#include "../core/SpeedUnits.h"
#include "../world/alignment/TrackForwardScan.h"
#include "../world/alignment/TrackGraph.h"

namespace rs::sim {

namespace {

void UpdateNearestOccupiedDistance(bool alongEdgeDir, double entryS, double entryDistanceM,
                                   const rs::world::OccupiedRange& range, double maxSearchM,
                                   std::optional<double>& nearestDistanceM,
                                   const TrainId& owner = rs::world::NilGuid(),
                                   NearestOccupant* nearest = nullptr) {
    const double nearS = alongEdgeDir ? range.sBegin : range.sEnd;
    if ((alongEdgeDir && nearS < entryS) || (!alongEdgeDir && nearS > entryS)) return;
    const double distanceM = entryDistanceM + std::fabs(nearS - entryS);
    if (distanceM > maxSearchM) return;
    if (!nearestDistanceM.has_value() || distanceM < *nearestDistanceM) {
        nearestDistanceM = distanceM;
        if (nearest != nullptr) *nearest = NearestOccupant{owner, range.edge, nearS};
    }
}

using OwnedRange = OccupancyFootprintIndex::OwnedRange;
using OwnedRangesByEdge =
    std::unordered_map<rs::world::Guid, std::vector<OwnedRange>, rs::world::GuidHash>;
using ScannedRangesBySceneAndEdge =
    std::unordered_map<size_t, std::unordered_map<rs::world::Guid,
                                                  std::vector<rs::world::OccupiedRangeAcrossScenes>,
                                                  rs::world::GuidHash>>;

// 占有経路から範囲を作れない編成の範囲を、問い合わせの時点の軌道で求める(自分は除く)。
std::unordered_map<size_t, OwnedRangesByEdge> CollectFallbackRanges(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene,
    const OccupancyFootprintIndex& index, TrainId ownTrainId) {
    std::unordered_map<size_t, OwnedRangesByEdge> result;
    for (const size_t trainIndex : index.FallbackTrainIndices()) {
        const OccupancyTrain& train = index.Trains()[trainIndex];
        if (train.trainId == ownTrainId) continue;
        const rs::world::TrackGraph* trainGraph = graphForScene(train.sceneIndex);
        if (trainGraph == nullptr) continue;
        const std::vector<rs::world::OccupiedRange> ranges =
            ComputeTrainFootprintRanges(*trainGraph, train, train.sceneIndex);
        OwnedRangesByEdge& rangesByEdge = result[train.sceneIndex];
        for (const rs::world::OccupiedRange& range : ranges) {
            rangesByEdge[range.edge].push_back({range, trainIndex});
        }
    }
    return result;
}

const std::vector<OwnedRange>* FindOwnedRanges(
    const std::unordered_map<size_t, OwnedRangesByEdge>& rangesBySceneAndEdge, size_t sceneIndex,
    const rs::world::Guid& edge) {
    const std::unordered_map<size_t, OwnedRangesByEdge>::const_iterator sceneIt =
        rangesBySceneAndEdge.find(sceneIndex);
    if (sceneIt == rangesBySceneAndEdge.end()) return nullptr;
    const OwnedRangesByEdge::const_iterator edgeIt = sceneIt->second.find(edge);
    return edgeIt == sceneIt->second.end() ? nullptr : &edgeIt->second;
}

// 2つの並び(どちらも編成の添字の昇順)を、添字の順に1つへまとめる。自分の範囲は除く。
std::vector<const OwnedRange*> MergeOwnedRanges(const std::vector<OwnedRange>* pathRanges,
                                                const std::vector<OwnedRange>* fallbackRanges,
                                                const OccupancyFootprintIndex& index,
                                                TrainId ownTrainId) {
    static const std::vector<OwnedRange> kEmpty;
    const std::vector<OwnedRange>& left = pathRanges != nullptr ? *pathRanges : kEmpty;
    const std::vector<OwnedRange>& right = fallbackRanges != nullptr ? *fallbackRanges : kEmpty;
    std::vector<const OwnedRange*> merged;
    merged.reserve(left.size() + right.size());
    size_t leftIndex = 0;
    size_t rightIndex = 0;
    while (leftIndex < left.size() || rightIndex < right.size()) {
        const bool takeLeft = rightIndex >= right.size() ||
            (leftIndex < left.size() && left[leftIndex].trainIndex <= right[rightIndex].trainIndex);
        const OwnedRange& owned = takeLeft ? left[leftIndex++] : right[rightIndex++];
        if (index.Trains()[owned.trainIndex].trainId == ownTrainId) continue;
        merged.push_back(&owned);
    }
    return merged;
}

} // namespace

std::optional<double> FindNearestOccupiedAheadAcrossScenes(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene,
    const rs::world::WarpLinkTable& warpTable, size_t startScene,
    const rs::world::TrackPosition& start, TrainId ownTrainId,
    const std::vector<OccupancyTrain>& trains, double maxSearchM,
    const rs::world::NodeSlotOverride* slotOverride, NearestOccupant* nearest) {
    const OccupancyFootprintIndex index(trains, graphForScene);
    return FindNearestOccupiedAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                                 ownTrainId, index, maxSearchM, nullptr, slotOverride,
                                                 nearest);
}

std::optional<double> FindNearestOccupiedAheadAcrossScenes(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene,
    const rs::world::WarpLinkTable& warpTable, size_t startScene,
    const rs::world::TrackPosition& start, TrainId ownTrainId,
    const std::vector<OccupancyTrain>& trains, double maxSearchM,
    const rs::world::ForwardScanSpan& span, const rs::world::NodeSlotOverride* slotOverride,
    NearestOccupant* nearest) {
    const OccupancyFootprintIndex index(trains, graphForScene);
    return FindNearestOccupiedAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                                 ownTrainId, index, maxSearchM, &span, slotOverride,
                                                 nearest);
}

std::optional<double> FindNearestOccupiedAheadAcrossScenes(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene,
    const rs::world::WarpLinkTable& warpTable, size_t startScene,
    const rs::world::TrackPosition& start, TrainId ownTrainId,
    const OccupancyFootprintIndex& index, double maxSearchM,
    const rs::world::ForwardScanSpan* span, const rs::world::NodeSlotOverride* slotOverride,
    NearestOccupant* nearest) {
    if (span == nullptr || (maxSearchM > span->scannedM && !span->termination.atEnd)) {
        const rs::world::ForwardScanSpan scanned = rs::world::ScanForwardSpanAcrossScenes(
            graphForScene, warpTable, startScene, start, maxSearchM, slotOverride);
        return FindNearestOccupiedAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                                     ownTrainId, index, maxSearchM, &scanned,
                                                     slotOverride, nearest);
    }
    std::optional<double> nearestDistanceM;
    const std::unordered_map<size_t, OwnedRangesByEdge> fallbackRangesBySceneAndEdge =
        CollectFallbackRanges(graphForScene, index, ownTrainId);
    ScannedRangesBySceneAndEdge scannedRangesBySceneAndEdge;
    // 他の編成の範囲が無いedgeは下の比較で使わないので、範囲へ変換しない(先読みの大半はこちら)。
    struct OccupiedEntry {
        size_t entryIndex = 0;
        const std::vector<OwnedRange>* pathRanges = nullptr;
        const std::vector<OwnedRange>* fallbackRanges = nullptr;
    };
    std::vector<OccupiedEntry> occupiedEntries;
    for (size_t i = 0; i < span->entries.size(); ++i) {
        const rs::world::EdgeAheadAcrossScenes& entry = span->entries[i];
        const OccupiedEntry occupied{i, index.PathRangesOnEdge(entry.sceneIndex, entry.edge),
                                     FindOwnedRanges(fallbackRangesBySceneAndEdge, entry.sceneIndex, entry.edge)};
        if (occupied.pathRanges == nullptr && occupied.fallbackRanges == nullptr) continue;
        occupiedEntries.push_back(occupied);
        const std::optional<rs::world::OccupiedRangeAcrossScenes> scannedRange =
            rs::world::OccupiedRangeOfSpanEntry(graphForScene, *span, i, maxSearchM);
        if (!scannedRange.has_value()) continue;
        scannedRangesBySceneAndEdge[entry.sceneIndex][entry.edge].push_back(*scannedRange);
    }
    for (const OccupiedEntry& occupied : occupiedEntries) {
        const rs::world::EdgeAheadAcrossScenes& entry = span->entries[occupied.entryIndex];
        const std::vector<OwnedRange>* pathRanges = occupied.pathRanges;
        const std::vector<OwnedRange>* fallbackRanges = occupied.fallbackRanges;
        const ScannedRangesBySceneAndEdge::const_iterator scannedRangesBySceneIt =
            scannedRangesBySceneAndEdge.find(entry.sceneIndex);
        if (scannedRangesBySceneIt == scannedRangesBySceneAndEdge.end()) continue;
        const ScannedRangesBySceneAndEdge::mapped_type::const_iterator scannedRangesIt =
            scannedRangesBySceneIt->second.find(entry.edge);
        if (scannedRangesIt == scannedRangesBySceneIt->second.end()) continue;
        for (const OwnedRange* owned : MergeOwnedRanges(pathRanges, fallbackRanges, index, ownTrainId)) {
            const rs::world::OccupiedRange& range = owned->range;
            bool overlapsScannedRange = false;
            for (const rs::world::OccupiedRangeAcrossScenes& scannedRange : scannedRangesIt->second) {
                if (std::max(scannedRange.sBegin, range.sBegin) <
                    std::min(scannedRange.sEnd, range.sEnd)) {
                    overlapsScannedRange = true;
                    break;
                }
            }
            if (!overlapsScannedRange) continue;
            UpdateNearestOccupiedDistance(entry.alongEdgeDir, entry.entryS, entry.distance, range,
                                          maxSearchM, nearestDistanceM,
                                          index.Trains()[owned->trainIndex].trainId, nearest);
        }
    }
    return nearestDistanceM;
}

double ClosingTravelM(const OccupancyTrain& other, const NearestOccupant& contact,
                      double dtSeconds) {
    // 接触点が相手のheadと同じ位置なら、相手の先頭を最初に見つけたことになる。
    if (dtSeconds <= 0.0 || other.speedKmh == 0.0) return 0.0;
    const bool atNose = contact.edge == other.head.edge &&
                        std::fabs(contact.s - other.head.s) < SimTuning::Embedded().occupancyNoseToleranceM;
    const bool closing = other.speedKmh > 0.0 ? atNose : !atNose;
    return closing ? std::fabs(other.speedKmh) * rs::core::kKilometersPerHourToMetersPerSecond * dtSeconds : 0.0;
}

BlockOccupancySnapshot ComputeBlockOccupancy(const rs::world::TrackGraph& graph,
                                             const std::vector<OccupancyTrain>& trains,
                                             size_t sceneIndex) {
    if (graph.edgeToBlocks.empty()) return {};
    const OccupancyFootprintIndex index(trains, GraphForSingleScene(graph, sceneIndex));
    return ComputeBlockOccupancy(graph, index, sceneIndex);
}

BlockOccupancySnapshot ComputeBlockOccupancy(const rs::world::TrackGraph& graph,
                                             const OccupancyFootprintIndex& index,
                                             size_t sceneIndex) {
    BlockOccupancySnapshot result;
    if (graph.edgeToBlocks.empty()) return result;

    for (size_t trainIndex = 0; trainIndex < index.Trains().size(); ++trainIndex) {
        const OccupancyTrain& train = index.Trains()[trainIndex];
        for (const rs::world::OccupiedRangeAcrossScenes& range : index.FootprintOf(trainIndex)) {
            if (range.sceneIndex != sceneIndex) continue;
            const std::unordered_map<rs::world::Guid, std::vector<size_t>, rs::world::GuidHash>::const_iterator
                blockIt = graph.edgeToBlocks.find(range.edge);
            if (blockIt == graph.edgeToBlocks.end()) continue;
            for (const size_t blockIndex : blockIt->second) {
                if (blockIndex >= graph.blocks.size()) continue;
                const rs::world::Block& block = graph.blocks[blockIndex];
                // 閉塞はedge全長にかかるので、占有範囲の長さがそのまま重なりの長さ。
                if (range.sEnd - range.sBegin <= SimTuning::Embedded().occupancyOverlapToleranceM) continue;
                std::vector<TrainId>& occupants = result[block.guid].occupantTrainIds;
                if (std::find(occupants.begin(), occupants.end(), train.trainId) ==
                    occupants.end()) {
                    occupants.push_back(train.trainId);
                }
            }
        }
    }
    return result;
}

std::unordered_set<rs::world::Guid, rs::world::GuidHash> BlocksOccupiedByOtherTrains(
    const BlockOccupancySnapshot& snapshot, TrainId trainId) {
    std::unordered_set<rs::world::Guid, rs::world::GuidHash> result;
    for (const auto& [blockGuid, occupancy] : snapshot) {
        const bool occupiedByOther =
            std::any_of(occupancy.occupantTrainIds.begin(), occupancy.occupantTrainIds.end(),
                        [&trainId](const TrainId& occupant) { return occupant != trainId; });
        if (occupiedByOther) result.insert(blockGuid);
    }
    return result;
}

} // namespace rs::sim
