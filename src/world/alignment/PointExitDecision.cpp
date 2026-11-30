#include "PointExitDecision.h"

#include "PointRoutine.h"
#include "TrackGraph.h"

namespace rs::world {

std::optional<int> FindDecision(const NodeSlotOverride* decisions, const Guid& nodeGuid,
                                int exitSide) {
    if (decisions == nullptr) return std::nullopt;
    const NodeSlotOverride::const_iterator it = decisions->find(nodeGuid);
    if (it == decisions->end()) return std::nullopt;
    return it->second[static_cast<size_t>(exitSide)];
}

bool IsNodeAdjacentToOccupiedBlock(const TrackGraph& graph, const TrackNode& node,
                                   const std::unordered_set<Guid, GuidHash>& occupiedBlocks) {
    for (const TrackNode::Link& link : node.links) {
        const std::unordered_map<Guid, std::vector<size_t>, GuidHash>::const_iterator blockIt =
            graph.edgeToBlocks.find(link.edge);
        if (blockIt == graph.edgeToBlocks.end()) continue;
        for (size_t blockIndex : blockIt->second) {
            if (occupiedBlocks.contains(graph.blocks[blockIndex].guid)) return true;
        }
    }
    return false;
}

std::optional<PointExit> ResolvePointExit(const TrackNode& node, const Guid& enteredEdge) {
    for (const TrackNode::Link& link : node.links) {
        if (link.edge != enteredEdge) continue;
        PointExit exit;
        exit.exitSide = 1 - link.side;
        exit.count = node.LinkCountOnSide(exit.exitSide);
        return exit;
    }
    return std::nullopt;
}

std::optional<PointExitOutcome> DecidePointExit(const TrackGraph& graph, const TrackNode& node,
                                                const Guid& sharedNode, const Guid& cameFromEdge,
                                                const PointExitDecisionInput& input) {
    const std::optional<PointExit> pointExit = ResolvePointExit(node, cameFromEdge);
    if (!pointExit.has_value()) return std::nullopt;
    const int exitSide = pointExit->exitSide;
    const int count = pointExit->count;
    PointExitOutcome outcome;
    outcome.exitSide = exitSide;
    const PointConditionContext& conditionContext = input.conditionContext;
    if (count >= 2 && IsNodeAdjacentToOccupiedBlock(graph, node, input.occupiedBlocks)) {
        if (input.heldOut != nullptr) {
            std::optional<int> held = FindDecision(input.previousDecisions, sharedNode, exitSide);
            if (!held.has_value()) held = FindDecision(input.previousHeld, sharedNode, exitSide);
            if (held.has_value()) {
                (*input.heldOut)[sharedNode][static_cast<size_t>(exitSide)] = held;
            }
        }
    } else if (count >= 2) {
        std::optional<int> decidedSlot = FindDecision(input.previousDecisions, sharedNode, exitSide);
        if (!decidedSlot.has_value()) {
            decidedSlot = FindDecision(input.previousHeld, sharedNode, exitSide);
        }
        if (!decidedSlot.has_value()) {
            const std::optional<int> conditionHand = ResolvePointConditionHand(
                node, conditionContext.trainId, conditionContext.formationId,
                *conditionContext.trainTagIds, *conditionContext.previousOccupiedBlocks,
                conditionContext.nowAbsSeconds);
            if (conditionHand.has_value()) {
                decidedSlot = ResolveHandToOrdinal(graph, node, exitSide, *conditionHand);
                // ルーチンのカーソルは消費しない(条件が勝ったので未使用のまま。
                // ポイント在線ガードと同じ理由: 消費すると転換していないのに順番だけ進む)
            } else {
                const ResolvedPointRoutine resolved = ResolvePointTrainRoutine(
                    node.pointTrainRoutines, node.pointFormationRoutines, node.pointTagRoutines,
                    node.pointRoutine, conditionContext.trainId, conditionContext.formationId,
                    *conditionContext.trainTagIds);
                // ルーチンが空の層ではカーソルを作らない(ポイントを通過するたびに
                // 空のカーソル項目が増えるのを避ける)。
                if (!resolved.routine->empty()) {
                    PointRoutineCursors& routineCursors = input.routineCursors;
                    int& cursor = !GuidIsNil(resolved.trainId)
                        ? routineCursors.trainCursors[sharedNode][resolved.trainId]
                        : routineCursors.layerCursors[sharedNode][resolved.layerKey];
                    const PointRoutineElement* element =
                        DequeuePointRoutineElement(*resolved.routine, cursor);
                    if (element != nullptr) {
                        const int hand = element->random
                            ? static_cast<int>(routineCursors.rng() & 1u)
                            : element->hand;
                        decidedSlot = ResolveHandToOrdinal(graph, node, exitSide, hand);
                    }
                }
            }
            // 条件もルーチンも該当なし: trailing。decidedSlotは未設定のまま
            // (以下で現在のactiveSlotの値へフォールバックする)。
        }
        const int finalSlot = decidedSlot.value_or(node.activeSlot[static_cast<size_t>(exitSide)]);
        outcome.decidedSlot = finalSlot;
        if (input.decisionsOut != nullptr) {
            (*input.decisionsOut)[sharedNode][static_cast<size_t>(exitSide)] = finalSlot;
        }
    }
    return outcome;
}

}  // namespace rs::world
