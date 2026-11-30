#include "ForwardSpanReplay.h"

#include <algorithm>
#include <cmath>

#include "RailLinkOverlay.h"
#include "TrackEdge.h"
#include "TrackGraph.h"

namespace rs::world {

namespace {

constexpr int kMaxHops = 4096;

// spanの要素のうち、新しい先端が入る最初のもの。無ければspan.entries.size()。
size_t FindHeadEntry(const ForwardScanSpan& span, size_t startScene, const TrackPosition& start,
                     size_t maxHeadSearch) {
    const size_t limit = std::min(span.entries.size(), maxHeadSearch);
    for (size_t index = 0; index < limit; ++index) {
        const EdgeAheadAcrossScenes& entry = span.entries[index];
        if (entry.sceneIndex != startScene || entry.edge != start.edge) continue;
        if (entry.alongEdgeDir != (start.direction >= 0)) continue;
        if (entry.edgeLengthM < 0.0) return span.entries.size();
        // 位置が、その要素の入口から進む向きの先にあること。
        if (start.s < 0.0 || start.s > entry.edgeLengthM) continue;
        const bool ahead = entry.alongEdgeDir ? start.s >= entry.entryS : start.s <= entry.entryS;
        if (ahead) return index;
    }
    return span.entries.size();
}

}  // namespace

bool ReplayForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    ForwardScanSpan& span, size_t startScene, const TrackPosition& start, double maxSearchM,
    size_t maxHeadSearch, ForwardScanObserver& observer) {
    if (!std::isfinite(maxSearchM) || maxSearchM < 0.0) return false;
    if (span.entries.empty() || span.termination.observerStopped) return false;
    const size_t head = FindHeadEntry(span, startScene, start, maxHeadSearch);
    if (head >= span.entries.size()) return false;
    // ここから先は、span を書き換える。途中で全走査へは戻らない。
    const int warpBase = span.entries[head].warpHops;
    span.entries.erase(span.entries.begin(), span.entries.begin() + static_cast<std::ptrdiff_t>(head));
    for (EdgeAheadAcrossScenes& entry : span.entries) entry.warpHops -= warpBase;
    span.entries.front().entryS = start.s;

    double accumulated = 0.0;
    for (size_t index = 0; index < span.entries.size(); ++index) {
        EdgeAheadAcrossScenes& entry = span.entries[index];
        entry.distance = accumulated;
        // 最後の要素と、値が写されていない要素は、本物の走査に引き継ぐ。
        if (index + 1 == span.entries.size() || entry.edgeLengthM < 0.0 ||
            index >= static_cast<size_t>(kMaxHops)) {
            ResumeForwardSpanAcrossScenes(graphForScene, warpTable, span, index, maxSearchM, nullptr, &observer);
            return true;
        }
        const int direction = entry.alongEdgeDir ? +1 : -1;
        const double toEnd = ScanToEndM(direction, entry.entryS, entry.edgeLengthM);
        accumulated += toEnd;
        if (accumulated > maxSearchM) {
            // 距離の上限を超えた要素。出口は見ないで、ここで打ち切る。全走査と同じく、出口の性質は
            // 求めていない(初期値のまま)。
            entry.exitMayBePoint = EdgeAheadAcrossScenes{}.exitMayBePoint;
            span.entries.erase(span.entries.begin() + static_cast<std::ptrdiff_t>(index) + 1, span.entries.end());
            span.termination = WarpScanTermination{};
            span.termination.exceededMax = true;
            span.termination.observerStopped = observer.StoppedForOtherReason();
            span.scannedM = ScannedDistanceM(graphForScene, span, maxSearchM);
            return true;
        }
        if (!entry.exitMayBePoint) {
            observer.OnExitSkipped(toEnd);
            continue;
        }
        const TrackGraph* graph = graphForScene(entry.sceneIndex);
        const TrackNode* node = nullptr;
        Guid endNode = NilGuid();
        if (graph != nullptr) {
            const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator edgeIt =
                graph->edges.find(entry.edge);
            if (edgeIt != graph->edges.end()) {
                endNode = LinkNodeOfEnd(*graph, edgeIt->second, direction >= 0 ? 1 : 0);
                node = FindLinkNode(*graph, endNode);
            }
        }
        if (node == nullptr || !observer.CanReplayExit(*graph, *node, endNode, entry.edge, toEnd)) {
            ResumeForwardSpanAcrossScenes(graphForScene, warpTable, span, index, maxSearchM, nullptr, &observer);
            return true;
        }
        observer.OnExitNode(*graph, *node, endNode, entry.edge, toEnd);
    }
    return true;
}

}  // namespace rs::world
