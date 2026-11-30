//
// PointExitDecision.h - 分岐の出口で、開通先を1か所決める。
//
#pragma once

#include <optional>
#include <unordered_set>

#include "Guid.h"
#include "PointRoutineCursors.h"
#include "TrackTraversal.h"

namespace rs::world {

struct TrackGraph;
struct TrackNode;

// ポイント在線ガード判定。nodeにつながるedgeのどれかがoccupiedBlocks(他編成が
// 在線している閉塞)に属していれば真。ガードの判定はこの関数1か所に集める。
bool IsNodeAdjacentToOccupiedBlock(const TrackGraph& graph, const TrackNode& node,
                                   const std::unordered_set<Guid, GuidHash>& occupiedBlocks);

// node・exitSideについての決定をoverrideから引く。無ければnullopt。
std::optional<int> FindDecision(const NodeSlotOverride* decisions, const Guid& nodeGuid, int exitSide);

// enteredEdgeからnodeへ入ったときの出口の面と、その面の分岐数。
struct PointExit {
    int exitSide = 0;
    int count = 0;
};
// enteredEdgeがnodeにつながっていなければnullopt。
std::optional<PointExit> ResolvePointExit(const TrackNode& node, const Guid& enteredEdge);

// DecidePointExitが読み書きするもの。
struct PointExitDecisionInput {
    PointRoutineCursors& routineCursors;
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks;
    const PointConditionContext& conditionContext;
    // 前回までに決めた開通先。決定があれば条件・ルーチンを評価せず、その値を使う。
    const NodeSlotOverride* previousDecisions = nullptr;
    const NodeSlotOverride* previousHeld = nullptr;
    // 非nullなら、決めた開通先・預かった開通先を書き込む。
    NodeSlotOverride* decisionsOut = nullptr;
    NodeSlotOverride* heldOut = nullptr;
};

struct PointExitOutcome {
    int exitSide = 0;
    // 開通先を決めたときだけ値が入る。分岐でないnodeと、在線ガード中の分岐は空。
    std::optional<int> decidedSlot;
};

// nodeに入ったedge(cameFromEdge)の出口で、分岐なら開通先を決める。在線ガード中の分岐は
// カーソルを消費せず、前回までの決定をheldOutへ預ける。nodeを書き換えない(activeSlotへの
// 反映は呼び出し側)。cameFromEdgeがnodeにつながっていなければnullopt。
std::optional<PointExitOutcome> DecidePointExit(const TrackGraph& graph, const TrackNode& node,
                                                const Guid& sharedNode, const Guid& cameFromEdge,
                                                const PointExitDecisionInput& input);

}  // namespace rs::world
