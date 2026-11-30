#include "PointRoutineResolve.h"

#include <algorithm>
#include <utility>

#include "ForwardSpanReplay.h"
#include "PointExitDecision.h"
#include "PointRoutine.h"
#include "RailLinkOverlay.h"
#include "TrackEdge.h"
#include "TrackGraph.h"

namespace rs::world {
namespace {

struct PointRoutineScanResult {
    double remaining = 0.0;
    Guid endNode = NilGuid();
    bool reachedSceneEnd = false;
};

// previousDecisionsが非nullの場合、node(sharedNode)のexitSide面について既に決定が
// あれば(std::nulloptでなければ)、activeSlotの解決・カーソル消費を行わずその決定値を
// 使う(既に決定済みとして扱う)。commitToActiveSlotがtrueなら決定値をnode.activeSlotへ
// 書き込む(物理通過パス用)。falseなら書き込まない(先読み専用。共有activeSlotは
// 変更しない)。decisionsOutが非nullの場合、通過した分岐(count>=2でoccupied隣接で
// ないnode)全てについて、trailing(条件/ルーチンとも該当なし)でも現在のactiveSlotの
// 値をそのままコピーして(node.guid, exitSide)エントリを書き込む(後続の読み取り専用
// スキャンがoverrideなしの生activeSlotへフォールバックして古い状態を再び読むのを
// 防ぐため)。呼び出し側がこのwalk自身の以降の分岐選択に使うoverrideとしても使える
// よう、decisionsOutへの書き込み直後にSelectNextRealLinkへ渡す。
// 在線ガードが掛かった分岐(count>=2でoccupied隣接のnode)ではカーソルを消費せず、
// activeSlotもdecisionsOutも書かない。かわりに、前回までに決めた開通先
// (previousDecisions、なければpreviousHeld)があればheldOutへ写して預かる
// (ガードが外れたときに同じ決定を使い、ルーチンを消費し直さないため)。
// ガードが掛かっていない分岐では、previousDecisions、previousHeldの順に決定を探し、
// どちらにも無いときだけ条件、ルーチンの順で解決する。
PointRoutineScanResult ApplyPointRoutinesInScene(
    TrackGraph& graph, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext, int& totalHops,
    const NodeSlotOverride* previousDecisions, const NodeSlotOverride* previousHeld,
    bool commitToActiveSlot, NodeSlotOverride* decisionsOut, NodeSlotOverride* heldOut) {
    TrackPosition position = start;
    PointRoutineScanResult result;
    result.remaining = std::max(ds, 0.0);
    constexpr int kMaxHops = 4096;
    // position.edgeのedge。前の1歩で引いていればそれを使う(同じedgeを引き直さない)。
    const TrackEdge* edgePtr = nullptr;

    for (; totalHops <= kMaxHops; ++totalHops) {
        if (edgePtr == nullptr) {
            const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator edgeIt =
                graph.edges.find(position.edge);
            if (edgeIt == graph.edges.end()) return result;
            edgePtr = &edgeIt->second;
        }
        const TrackEdge& edge = *edgePtr;
        const double edgeLength = EdgeLength(edge);
        const double toEnd = position.direction >= 0 ? edgeLength - position.s : position.s;
        if (result.remaining <= toEnd) return result;
        result.remaining -= toEnd;

        const Guid sharedNode = LinkNodeOfEnd(graph, edge, position.direction >= 0 ? 1 : 0);
        TrackNode* nodePtr = FindLinkNodeMutable(graph, sharedNode);
        if (nodePtr == nullptr) return result;
        TrackNode& node = *nodePtr;

        const PointExitDecisionInput decisionInput{routineCursors, occupiedBlocks, conditionContext,
                                                   previousDecisions, previousHeld, decisionsOut, heldOut};
        const std::optional<PointExitOutcome> outcome =
            DecidePointExit(graph, node, sharedNode, position.edge, decisionInput);
        if (!outcome.has_value()) return result;
        if (commitToActiveSlot && outcome->decidedSlot.has_value()) {
            node.activeSlot[static_cast<size_t>(outcome->exitSide)] = *outcome->decidedSlot;
        }

        const TrackEdge* nextEdge = nullptr;
        const LinkSelection selection =
            SelectNextRealLink(graph, node, position.edge, decisionsOut, &nextEdge);
        if (!selection.next.has_value()) {
            result.endNode = sharedNode;
            result.reachedSceneEnd = true;
            return result;
        }
        if (nextEdge == nullptr) return result;
        position.edge = selection.next->edge;
        if (selection.next->end == 0) {
            position.s = 0.0;
            position.direction = +1;
        } else {
            position.s = EdgeLength(*nextEdge);
            position.direction = -1;
        }
        edgePtr = nextEdge;
    }
    return result;
}

// warp境界を越えてApplyPointRoutinesInSceneを繰り返す共通コア。
// previousDecisions/previousHeld/commitToActiveSlot/decisionsOut/heldOutは
// ApplyPointRoutinesInSceneへ
// そのまま渡す(意味は同関数の説明を参照)。
void ApplyPointRoutinesAcrossScenesCore(
    const std::function<TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext,
    const NodeSlotOverride* previousDecisions, const NodeSlotOverride* previousHeld,
    bool commitToActiveSlot, NodeSlotOverride* decisionsOut, NodeSlotOverride* heldOut) {
    size_t sceneIndex = startScene;
    TrackPosition position = start;
    double remaining = std::max(ds, 0.0);
    int totalHops = 0;
    constexpr int kMaxWarpHops = 64;

    for (int warpHop = 0; warpHop <= kMaxWarpHops; ++warpHop) {
        TrackGraph* graph = graphForScene(sceneIndex);
        if (graph == nullptr) return;
        const PointRoutineScanResult step = ApplyPointRoutinesInScene(
            *graph, position, remaining, routineCursors, occupiedBlocks, conditionContext,
            totalHops, previousDecisions, previousHeld, commitToActiveSlot, decisionsOut,
            heldOut);
        if (!step.reachedSceneEnd) return;

        const std::optional<WarpEndpoint> other = warpTable.Find(sceneIndex, step.endNode);
        if (!other.has_value()) return;
        TrackGraph* otherGraph = graphForScene(other->sceneIndex);
        if (otherGraph == nullptr) return;
        const TrackNode* otherNode = FindLinkNode(*otherGraph, other->node);
        if (otherNode == nullptr || otherNode->links.empty()) return;
        const TrackNode::Link& nextLink = otherNode->links[0];
        const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator nextEdgeIt =
            otherGraph->edges.find(nextLink.edge);
        if (nextEdgeIt == otherGraph->edges.end()) return;

        sceneIndex = other->sceneIndex;
        position.edge = nextLink.edge;
        if (nextLink.end == 0) {
            position.s = 0.0;
            position.direction = +1;
        } else {
            position.s = EdgeLength(nextEdgeIt->second);
            position.direction = -1;
        }
        remaining = step.remaining;
    }
}

}  // namespace

void PointRoutineCursors::Clear() {
    layerCursors.clear();
    trainCursors.clear();
    seekDecisions.clear();
    heldDecisions.clear();
    rng.seed(kRandomSeed);
}

void PointRoutineCursors::RemoveTrain(TrainId trainId) {
    for (auto& [node, cursors] : trainCursors) {
        (void)node;
        cursors.erase(trainId);
    }
    seekDecisions.erase(trainId);
    heldDecisions.erase(trainId);
}

void ApplyPointRoutinesAhead(TrackGraph& graph, const TrackPosition& start, double ds,
                             PointRoutineCursors& routineCursors,
                             const std::unordered_set<Guid, GuidHash>& occupiedBlocks) {
    static const std::vector<int> kNoTags;
    static const std::unordered_set<Guid, GuidHash> kNoPreviousBlocks;
    const PointConditionContext context{NilGuid(), &kNoTags, &kNoPreviousBlocks, 0.0};
    ApplyPointRoutinesAhead(graph, start, ds, routineCursors, occupiedBlocks, context);
}

void ApplyPointRoutinesAhead(TrackGraph& graph, const TrackPosition& start, double ds,
                             PointRoutineCursors& routineCursors,
                             const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
                             const PointConditionContext& conditionContext) {
    int totalHops = 0;
    ApplyPointRoutinesInScene(graph, start, ds, routineCursors, occupiedBlocks, conditionContext,
                              totalHops, nullptr, nullptr, /*commitToActiveSlot=*/true, nullptr,
                              nullptr);
}

void ApplyPointRoutinesAheadAcrossScenes(
    const std::function<TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext) {
    // 物理通過パス: seek集合(seekDecisions)による確定値を共有activeSlotへ書き込む
    // (just-in-time commit)。既に決定済みの分岐は再Dequeueせず(span構築時に確定した
    // 経路を物理通過時に上書きしないため)、その決定値をそのままactiveSlotへコミットする。
    // seekDecisionsに無い分岐(先読みが間に合わなかった場合のフォールバック)は
    // その場でDequeueする。
    const std::unordered_map<TrainId, NodeSlotOverride, GuidHash>::const_iterator seekIt =
        routineCursors.seekDecisions.find(conditionContext.trainId);
    const NodeSlotOverride* previousDecisions =
        seekIt != routineCursors.seekDecisions.end() ? &seekIt->second : nullptr;
    const std::unordered_map<TrainId, NodeSlotOverride, GuidHash>::const_iterator heldIt =
        routineCursors.heldDecisions.find(conditionContext.trainId);
    const NodeSlotOverride* previousHeld =
        heldIt != routineCursors.heldDecisions.end() ? &heldIt->second : nullptr;
    ApplyPointRoutinesAcrossScenesCore(graphForScene, warpTable, startScene, start, ds,
                                       routineCursors, occupiedBlocks, conditionContext,
                                       previousDecisions, previousHeld,
                                       /*commitToActiveSlot=*/true, nullptr, nullptr);
}

namespace {

// 先読みの走査が分岐に着くたびに、開通先を決める。ApplyPointRoutinesInSceneの先読み版
// (commitToActiveSlot=false)と同じ手順で、距離の数え方も同じ(出口までの距離を引いていく)。
class SeekPointObserver final : public ForwardScanObserver {
public:
    SeekPointObserver(const PointExitDecisionInput& input, double ds)
        : input_(input), remaining_(std::max(ds, 0.0)) {}

    void OnExitNode(const TrackGraph& graph, const TrackNode& node, const Guid& sharedNode,
                    const Guid& cameFromEdge, double toEndM) override {
        if (!ConsumeDistance(toEndM)) return;
        if (!DecidePointExit(graph, node, sharedNode, cameFromEdge, input_).has_value()) {
            finished_ = true;
            stoppedForOtherReason_ = true;
        }
    }
    void OnExitSkipped(double toEndM) override { ConsumeDistance(toEndM); }

    // 分岐でない出口と、前回の決定をそのまま使うだけの出口は、再生してよい。次に選ばれる枝が、前回と
    // 同じになるから。決定を行わない分岐(距離を使い切った後)は、今の開通先で進むので、前回の決定で
    // 選んだ枝とは違うことがある。前回の決定が無い・今ガード中・出口が解決できない出口も含めて、
    // 本物の走査に任せる。
    bool CanReplayExit(const TrackGraph& graph, const TrackNode& node, const Guid& sharedNode,
                       const Guid& cameFromEdge, double toEndM) const override {
        const std::optional<PointExit> exit = ResolvePointExit(node, cameFromEdge);
        if (!exit.has_value()) return false;
        if (exit->count < 2) return true;
        if (finished_ || remaining_ <= toEndM) return false;
        if (!FindDecision(input_.previousDecisions, sharedNode, exit->exitSide).has_value()) return false;
        return !IsNodeAdjacentToOccupiedBlock(graph, node, input_.occupiedBlocks);
    }
    bool StoppedForOtherReason() const override { return stoppedForOtherReason_; }
    const NodeSlotOverride* SlotOverride() const override { return input_.decisionsOut; }

private:
    // 出口までの距離を、残り距離から引く。決定を行うべき出口なら真。距離を使い切ったら、以降の
    // 分岐は決めない。
    bool ConsumeDistance(double toEndM) {
        if (finished_) return false;
        if (remaining_ <= toEndM) {
            finished_ = true;
            return false;
        }
        remaining_ -= toEndM;
        return true;
    }

    PointExitDecisionInput input_;
    double remaining_;
    // 距離を使い切った、または出口がつながっていない。以降の分岐は決めない。
    bool finished_ = false;
    // 距離以外の理由(出口がつながっていない)で打ち切った。
    bool stoppedForOtherReason_ = false;
};

}  // namespace

ForwardScanSpan ResolveSeekAheadSpan(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    TrainId trainId, size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext) {
    ForwardScanSpan span;
    ResolveSeekAheadSpanReusing(graphForScene, warpTable, trainId, startScene, start, ds, routineCursors,
                                occupiedBlocks, conditionContext, span, 0);
    return span;
}

bool ResolveSeekAheadSpanReusing(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    TrainId trainId, size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext, ForwardScanSpan& span, size_t maxHeadSearch) {
    const std::unordered_map<TrainId, NodeSlotOverride, GuidHash>::const_iterator seekIt =
        routineCursors.seekDecisions.find(trainId);
    const NodeSlotOverride* previousDecisions =
        seekIt != routineCursors.seekDecisions.end() ? &seekIt->second : nullptr;
    const std::unordered_map<TrainId, NodeSlotOverride, GuidHash>::const_iterator heldIt =
        routineCursors.heldDecisions.find(trainId);
    const NodeSlotOverride* previousHeld =
        heldIt != routineCursors.heldDecisions.end() ? &heldIt->second : nullptr;

    NodeSlotOverride newDecisions;
    NodeSlotOverride newHeld;
    const PointExitDecisionInput input{routineCursors, occupiedBlocks, conditionContext,
                                       previousDecisions, previousHeld, &newDecisions, &newHeld};
    SeekPointObserver observer(input, ds);
    const bool reused =
        maxHeadSearch > 0 && ReplayForwardSpanAcrossScenes(graphForScene, warpTable, span, startScene, start, ds,
                                                          maxHeadSearch, observer);
    if (!reused) {
        span = ScanForwardSpanAcrossScenes(graphForScene, warpTable, startScene, start, ds, nullptr, &observer);
    }
    // 今回の走査で通った分岐の決定で丸ごと置き換える(前回の分は破棄)。
    // ガード中の分岐の決定はseekDecisionsへ入れず(span経路と実際の走行がずれるため)、
    // heldDecisionsへ預ける。
    routineCursors.seekDecisions[trainId] = std::move(newDecisions);
    routineCursors.heldDecisions[trainId] = std::move(newHeld);
    return reused;
}

void ResolveSeekAheadPointRoutines(
    const std::function<TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    TrainId trainId, size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext) {
    const std::function<const TrackGraph*(size_t)> constGraphForScene = [&graphForScene](size_t sceneIndex) {
        return static_cast<const TrackGraph*>(graphForScene(sceneIndex));
    };
    // 先読みは共有activeSlotを一切書き込まない。決定だけが欲しいので、spanは使わない。
    ResolveSeekAheadSpan(constGraphForScene, warpTable, trainId, startScene, start, ds, routineCursors,
                         occupiedBlocks, conditionContext);
}

std::optional<double> FindGuardedPointStopAheadM(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const ForwardScanSpan& span,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks) {
    if (occupiedBlocks.empty()) return std::nullopt;
    for (size_t index = 0; index + 1 < span.entries.size(); ++index) {
        const EdgeAheadAcrossScenes& entry = span.entries[index];
        const EdgeAheadAcrossScenes& next = span.entries[index + 1];
        // warpをまたぐ境目は分岐ではない。
        if (entry.warpHops != next.warpHops || entry.sceneIndex != next.sceneIndex) continue;
        if (!entry.exitMayBePoint) continue;
        // 次のedgeに閉塞が無ければ、占有の判定の対象にならない。
        if (!SpanEntryHas(next, kEdgeInBlock)) continue;
        const TrackGraph* graph = graphForScene(entry.sceneIndex);
        if (graph == nullptr) continue;
        const std::unordered_map<Guid, TrackEdge, GuidHash>::const_iterator edgeIt =
            graph->edges.find(entry.edge);
        if (edgeIt == graph->edges.end()) continue;
        const Guid sharedNode = LinkNodeOfEnd(*graph, edgeIt->second, entry.alongEdgeDir ? 1 : 0);
        const TrackNode* nodePtr = FindLinkNode(*graph, sharedNode);
        if (nodePtr == nullptr) continue;
        const TrackNode& node = *nodePtr;
        const std::optional<PointExit> pointExit = ResolvePointExit(node, entry.edge);
        if (!pointExit.has_value() || pointExit->count < 2) continue;
        if (!IsNodeAdjacentToOccupiedBlock(*graph, node, occupiedBlocks)) continue;
        const std::unordered_map<Guid, std::vector<size_t>, GuidHash>::const_iterator blockIt =
            graph->edgeToBlocks.find(next.edge);
        if (blockIt == graph->edgeToBlocks.end()) continue;
        for (size_t blockIndex : blockIt->second) {
            if (occupiedBlocks.contains(graph->blocks[blockIndex].guid)) return next.distance;
        }
    }
    return std::nullopt;
}

}  // namespace rs::world
