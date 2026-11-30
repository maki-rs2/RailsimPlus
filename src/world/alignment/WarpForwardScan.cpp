#include "WarpForwardScan.h"

#include <algorithm>
#include <cmath>

#include "BlockSpeedLimit.h"
#include "RailLinkOverlay.h"
#include "TrackEdge.h"
#include "TrackGraph.h"
#include "TrackTraversal.h"

namespace rs::world {

namespace {

// 走査の途中の状態。最初から走査するときは開始位置と0で始め、走査済みの列を延ばすときは
// 列の最後のedgeに入った時点の値で始める(どちらも同じ列を作る)。
struct ScanResumeState {
    size_t sceneIndex = 0;
    TrackPosition pos;
    double accumulated = 0.0;
    int warpHops = 0;
    // これまでに処理したedgeの数(走査の打ち切り回数の上限と比べる)。
    int hop = 0;
};

// stateの位置から前方へ走査を続け、通ったedgeをresultの末尾へ足す。
// 1歩ごとに同じedgeやgraphを引き直さないよう、次のedgeとgraphは引いたものを持ち越す。
WarpScanTermination ContinueScanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    const ScanResumeState& state, double maxSearchM, const NodeSlotOverride* slotOverride,
    std::vector<EdgeAheadAcrossScenes>& result, ForwardScanObserver* observer = nullptr) {
    if (observer != nullptr) slotOverride = observer->SlotOverride();
    WarpScanTermination termination;
    size_t sceneIndex = state.sceneIndex;
    TrackPosition pos = state.pos;
    double accumulated = state.accumulated;
    int warpHops = state.warpHops;
    int hop = state.hop;
    constexpr int kMaxHops = 4096;
    constexpr int kMaxWarpHops = 64;
    const TrackGraph* graph = graphForScene(sceneIndex);
    // pos.edgeのedge。前の1歩で引いていればそれを使う(まだならnullptr)。
    const TrackEdge* edgePtr = nullptr;
    for (; hop <= kMaxHops && accumulated <= maxSearchM; ++hop) {
        if (graph == nullptr) {
            termination.atEnd = true;
            termination.reason = ScanEndReason::DeadEnd;
            break;
        }
        if (edgePtr == nullptr) {
            const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator edgeIt = graph->edges.find(pos.edge);
            if (edgeIt == graph->edges.end()) {
                termination.atEnd = true;
                termination.reason = ScanEndReason::DeadEnd;
                break;
            }
            edgePtr = &edgeIt->second;
        }
        const TrackEdge& edge = *edgePtr;
        const double edgeLength = EdgeLength(edge);
        result.push_back(
            EdgeAheadAcrossScenes{sceneIndex, pos.edge, accumulated, pos.direction >= 0, pos.s, warpHops});
        result.back().indexFlags = EdgeIndexFlags(*graph, pos.edge);
        result.back().edgeLengthM = edgeLength;

        const double toEnd = ScanToEndM(pos.direction, pos.s, edgeLength);
        accumulated += toEnd;
        if (accumulated > maxSearchM) { termination.exceededMax = true; break; }
        const Guid endNode = LinkNodeOfEnd(*graph, edge, pos.direction >= 0 ? 1 : 0);
        const TrackNode* node = FindLinkNode(*graph, endNode);
        if (node == nullptr) {
            termination.atEnd = true;
            termination.reason = ScanEndReason::DeadEnd;
            break;
        }
        result.back().exitMayBePoint = node->IsPoint();
        if (observer != nullptr) {
            observer->OnExitNode(*graph, *node, endNode, pos.edge, toEnd);
            if (observer->StoppedForOtherReason()) termination.observerStopped = true;
        }
        const TrackEdge* nextEdge = nullptr;
        const LinkSelection selection =
            SelectNextRealLink(*graph, *node, pos.edge, slotOverride, &nextEdge);
        if (selection.next.has_value()) {
            const TrackNode::Link& next = *selection.next;
            if (nextEdge == nullptr) {
                termination.atEnd = true;
                termination.reason = ScanEndReason::DeadEnd;
                break;
            }
            pos.edge = next.edge;
            pos.s = next.end == 0 ? 0.0 : EdgeLength(*nextEdge);
            pos.direction = next.end == 0 ? +1 : -1;
            edgePtr = nextEdge;
            continue;
        }
        if (warpHops >= kMaxWarpHops) {
            termination.atEnd = true;
            termination.reason = ScanEndReason::SceneBoundary;
            break;
        }
        const std::optional<WarpEndpoint> other = warpTable.Find(sceneIndex, endNode);
        if (!other.has_value()) {
            termination.atEnd = true;
            termination.reason = ScanEndReason::DeadEnd;
            break;
        }
        const TrackGraph* otherGraph = graphForScene(other->sceneIndex);
        if (otherGraph == nullptr) {
            termination.atEnd = true;
            termination.reason = ScanEndReason::SceneBoundary;
            break;
        }
        const TrackNode* otherNode = FindLinkNode(*otherGraph, other->node);
        if (otherNode == nullptr || otherNode->links.empty()) {
            termination.atEnd = true;
            termination.reason = ScanEndReason::SceneBoundary;
            break;
        }
        const TrackNode::Link& next = otherNode->links[0];
        const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator nextEdgeIt = otherGraph->edges.find(next.edge);
        if (nextEdgeIt == otherGraph->edges.end()) {
            termination.atEnd = true;
            termination.reason = ScanEndReason::SceneBoundary;
            break;
        }
        sceneIndex = other->sceneIndex;
        graph = otherGraph;
        ++warpHops;
        pos.edge = next.edge;
        pos.s = next.end == 0 ? 0.0 : EdgeLength(nextEdgeIt->second);
        pos.direction = next.end == 0 ? +1 : -1;
        edgePtr = &nextEdgeIt->second;
    }
    if (!termination.atEnd && !termination.exceededMax) termination.atEnd = true;
    return termination;
}

} // namespace

// 走査が覆った距離。上限で打ち切ったなら上限、そうでなければ最後のedgeの終わりまで。
double ScannedDistanceM(const std::function<const TrackGraph*(size_t)>& graphForScene,
                        const ForwardScanSpan& span, double maxSearchM) {
    if (span.termination.exceededMax) return maxSearchM;
    if (span.entries.empty()) return 0.0;
    const EdgeAheadAcrossScenes& last = span.entries.back();
    const TrackGraph* graph = graphForScene(last.sceneIndex);
    if (graph == nullptr) return 0.0;
    const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator edgeIt =
        graph->edges.find(last.edge);
    if (edgeIt == graph->edges.end()) return 0.0;
    const double edgeLength = EdgeLength(edgeIt->second);
    const double remainingM = last.alongEdgeDir ? edgeLength - last.entryS : last.entryS;
    return std::min(maxSearchM, last.distance + std::max(0.0, remainingM));
}

ForwardScanSpan ScanForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const NodeSlotOverride* slotOverride, ForwardScanObserver* observer) {
    ForwardScanSpan result;
    result.entries = ScanEdgesAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                                maxSearchM, &result.termination, slotOverride, observer);
    result.scannedM = ScannedDistanceM(graphForScene, result, maxSearchM);
    return result;
}

void ResumeForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, ForwardScanSpan& span, size_t fromIndex, double maxSearchM,
    const NodeSlotOverride* slotOverride, ForwardScanObserver* observer) {
    const EdgeAheadAcrossScenes from = span.entries[fromIndex];
    span.entries.erase(span.entries.begin() + static_cast<std::ptrdiff_t>(fromIndex), span.entries.end());
    ScanResumeState state;
    state.sceneIndex = from.sceneIndex;
    state.pos = TrackPosition{from.edge, from.entryS, from.alongEdgeDir ? +1 : -1};
    state.accumulated = from.distance;
    state.warpHops = from.warpHops;
    state.hop = static_cast<int>(fromIndex);
    span.termination = ContinueScanAcrossScenes(graphForScene, warpTable, state, maxSearchM, slotOverride,
                                                span.entries, observer);
    span.scannedM = ScannedDistanceM(graphForScene, span, maxSearchM);
}

ForwardScanSpan ExtendForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, const ForwardScanSpan& span, double maxSearchM,
    const NodeSlotOverride* slotOverride) {
    if (!span.termination.exceededMax || span.entries.empty() || !std::isfinite(maxSearchM) ||
        maxSearchM <= span.scannedM) {
        return span;
    }
    ForwardScanSpan result = span;
    ResumeForwardSpanAcrossScenes(graphForScene, warpTable, result, result.entries.size() - 1, maxSearchM,
                                  slotOverride);
    return result;
}

std::vector<EdgeAheadAcrossScenes> ScanEdgesAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    WarpScanTermination* outTermination, const NodeSlotOverride* slotOverride,
    ForwardScanObserver* observer) {
    WarpScanTermination termination;
    std::vector<EdgeAheadAcrossScenes> result;
    if (!std::isfinite(maxSearchM) || maxSearchM < 0.0) {
        termination.atEnd = true;
        termination.reason = ScanEndReason::DeadEnd;
        if (outTermination != nullptr) *outTermination = termination;
        return result;
    }
    ScanResumeState state;
    state.sceneIndex = startScene;
    state.pos = start;
    termination = ContinueScanAcrossScenes(graphForScene, warpTable, state, maxSearchM, slotOverride, result, observer);
    if (outTermination != nullptr) *outTermination = termination;
    return result;
}

std::optional<OccupiedRangeAcrossScenes> OccupiedRangeOfSpanEntry(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const ForwardScanSpan& span,
    size_t entryIndex, double maxSearchM) {
    const std::vector<EdgeAheadAcrossScenes>& entries = span.entries;
    const EdgeAheadAcrossScenes& entry = entries[entryIndex];
    const TrackGraph* graph = graphForScene(entry.sceneIndex);
    if (graph == nullptr) return std::nullopt;
    const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator edgeIt = graph->edges.find(entry.edge);
    if (edgeIt == graph->edges.end()) return std::nullopt;
    const double edgeLength = EdgeLength(edgeIt->second);
    const double distanceIntoEdge =
        (entryIndex + 1 < entries.size() ? entries[entryIndex + 1].distance : maxSearchM) - entry.distance;
    const double available = entry.alongEdgeDir ? edgeLength - entry.entryS : entry.entryS;
    const double occupiedLength = std::max(0.0, std::min(distanceIntoEdge, available));
    const double exitS = entry.entryS + (entry.alongEdgeDir ? occupiedLength : -occupiedLength);
    const double sBegin = std::min(entry.entryS, exitS);
    const double sEnd = std::max(entry.entryS, exitS);
    if (sEnd <= sBegin) return std::nullopt;
    return OccupiedRangeAcrossScenes{entry.sceneIndex, entry.edge, sBegin, sEnd};
}

std::vector<OccupiedRangeAcrossScenes> ScanOccupiedRangesAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const NodeSlotOverride* slotOverride) {
    const ForwardScanSpan span = ScanForwardSpanAcrossScenes(graphForScene, warpTable, startScene,
                                                              start, maxSearchM, slotOverride);
    return ScanOccupiedRangesAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                               maxSearchM, span, slotOverride);
}

std::vector<OccupiedRangeAcrossScenes> ScanOccupiedRangesAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const ForwardScanSpan& span, const NodeSlotOverride* slotOverride) {
    if (maxSearchM > span.scannedM && !span.termination.atEnd) {
        const ForwardScanSpan fallback = ScanForwardSpanAcrossScenes(
            graphForScene, warpTable, startScene, start, maxSearchM, slotOverride);
        return ScanOccupiedRangesAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                                   maxSearchM, fallback, slotOverride);
    }
    std::vector<OccupiedRangeAcrossScenes> result;
    for (size_t i = 0; i < span.entries.size(); ++i) {
        const std::optional<OccupiedRangeAcrossScenes> range =
            OccupiedRangeOfSpanEntry(graphForScene, span, i, maxSearchM);
        if (range.has_value()) result.push_back(*range);
    }
    return result;
}

std::vector<SpeedLimitAhead> ScanSpeedLimitsAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const NodeSlotOverride* slotOverride, const SignalSpeedForTrainFn& signalSpeed) {
    const ForwardScanSpan span = ScanForwardSpanAcrossScenes(graphForScene, warpTable, startScene,
                                                              start, maxSearchM, slotOverride);
    return ScanSpeedLimitsAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                            maxSearchM, span, slotOverride, signalSpeed);
}

std::vector<SpeedLimitAhead> ScanSpeedLimitsAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const ForwardScanSpan& span, const NodeSlotOverride* slotOverride,
    const SignalSpeedForTrainFn& signalSpeed) {
    if (maxSearchM > span.scannedM && !span.termination.atEnd) {
        const ForwardScanSpan fallback = ScanForwardSpanAcrossScenes(
            graphForScene, warpTable, startScene, start, maxSearchM, slotOverride);
        return ScanSpeedLimitsAheadAcrossScenes(graphForScene, warpTable, startScene, start,
                                                maxSearchM, fallback, slotOverride, signalSpeed);
    }
    std::vector<SpeedLimitAhead> result;
    const std::vector<EdgeAheadAcrossScenes>& entries = span.entries;
    for (const EdgeAheadAcrossScenes& entry : entries) {
        const TrackGraph* graph = graphForScene(entry.sceneIndex);
        if (graph == nullptr) continue;
        const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator edgeIt = graph->edges.find(entry.edge);
        if (edgeIt == graph->edges.end()) continue;
        // edgeごとに1件。進行方向と同じ向きの信号の制限速度と重ねて小さい方が有効。
        const float limit = EffectiveSpeedLimitKmh(*graph, entry.edge, edgeIt->second,
                                                   entry.alongEdgeDir, signalSpeed, &warpTable,
                                                   entry.sceneIndex);
        result.push_back(SpeedLimitAhead{entry.distance, limit});
    }
    return result;
}

WarpForwardScanResult FindForwardEdgeAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start,
    const std::function<bool(size_t sceneIndex, const Guid& edge)>& isTarget,
    double maxSearchM, const NodeSlotOverride* slotOverride) {
    const ForwardScanSpan span = ScanForwardSpanAcrossScenes(graphForScene, warpTable, startScene,
                                                              start, maxSearchM, slotOverride);
    return FindForwardEdgeAcrossScenes(graphForScene, warpTable, startScene, start, isTarget,
                                       maxSearchM, span, slotOverride);
}

WarpForwardScanResult FindForwardEdgeAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start,
    const std::function<bool(size_t sceneIndex, const Guid& edge)>& isTarget,
    double maxSearchM, const ForwardScanSpan& span, const NodeSlotOverride* slotOverride) {
    const std::function<bool(const EdgeAheadAcrossScenes&)> isTargetEntry =
        [&isTarget](const EdgeAheadAcrossScenes& entry) { return isTarget(entry.sceneIndex, entry.edge); };
    return FindForwardEdgeAcrossScenes(graphForScene, warpTable, startScene, start, isTargetEntry, maxSearchM,
                                       span, slotOverride);
}

WarpForwardScanResult FindForwardEdgeAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start,
    const std::function<bool(const EdgeAheadAcrossScenes& entry)>& isTargetEntry,
    double maxSearchM, const ForwardScanSpan& span, const NodeSlotOverride* slotOverride) {
    if (maxSearchM > span.scannedM && !span.termination.atEnd) {
        const ForwardScanSpan fallback = ScanForwardSpanAcrossScenes(
            graphForScene, warpTable, startScene, start, maxSearchM, slotOverride);
        return FindForwardEdgeAcrossScenes(graphForScene, warpTable, startScene, start, isTargetEntry,
                                           maxSearchM, fallback, slotOverride);
    }
    WarpForwardScanResult result;
    result.sceneIndex = startScene;
    result.entryPos = start;

    const std::vector<EdgeAheadAcrossScenes>& entries = span.entries;
    for (const EdgeAheadAcrossScenes& entry : entries) {
        if (isTargetEntry(entry)) {
            result.found = true;
            result.sceneIndex = entry.sceneIndex;
            result.foundEdge = entry.edge;
            result.distance = entry.distance;
            result.entryPos = TrackPosition{entry.edge, entry.entryS, entry.alongEdgeDir ? +1 : -1};
            result.warpHops = entry.warpHops;
            return result;
        }
    }
    result.atEnd = span.termination.atEnd;
    return result;
}

} // namespace rs::world
