//
// PointRoutineResolve.h - 分岐を物理的に通過する直前に開通先を確定する。
//
#pragma once

#include <functional>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <optional>
#include <vector>

#include "PointExitDecision.h"
#include "PointRoutine.h"
#include "PointRoutineCursors.h"
#include "TrackTraversal.h"
#include "WarpForwardScan.h"
#include "WarpLinkTable.h"
#include "../scene/TrainId.h"
#include "Guid.h"

namespace rs::world {

struct TrackGraph;
struct TrackNode;

// 前方spanが通る分岐のうち、在線ガードが掛かっていて、かつspanが進む先(=転換されていない
// 古い開通の先)のedgeが他編成の在線閉塞に属する最初の分岐までの距離[m]を返す。
// 無ければnullopt。spanは列車ごとの先読みの決定付きで作られ、ガード中の分岐は決定に
// 入らないため、activeSlot(古い開通)をたどっている。ルーチンの中身は見ない。
std::optional<double> FindGuardedPointStopAheadM(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const ForwardScanSpan& span,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks);

// startからdsだけ先読みし、物理的に通過するルーチン設定済み分岐のactiveSlotを
// 確定する。Advance/AdvanceAcrossScenesの直前に同じ(start, ds)で1回だけ呼ぶ。
// この単一Scene版はscene境界を跨いだ後の同tick内の分岐を対象にしない。
// conditionContextを省略した呼び出しは、条件レイヤを常に評価しない(空タグ・
// 空previousOccupiedBlocks・trainId=-1)既定文脈で呼ぶのと同じ。
void ApplyPointRoutinesAhead(TrackGraph& graph, const TrackPosition& start, double ds,
                             PointRoutineCursors& routineCursors,
                             const std::unordered_set<Guid, GuidHash>& occupiedBlocks);
void ApplyPointRoutinesAhead(TrackGraph& graph, const TrackPosition& start, double ds,
                             PointRoutineCursors& routineCursors,
                             const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
                             const PointConditionContext& conditionContext);

// startScene/startからdsだけ先読みし、warp境界を越えたScene内の分岐ルーチン/条件レイヤも
// 進行順に適用する。各分岐でactiveSlotを書き換えてから次リンクを選択する。
void ApplyPointRoutinesAheadAcrossScenes(
    const std::function<TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext);

// startScene/startからdsだけ先読みし(遠方span相当)、通過する分岐のうち
// routineCursors.seekDecisions[trainId]に既に決定が無いもの(=この編成が今回の接近で
// まだ到達していない分岐)だけ、ApplyPointRoutinesAheadAcrossScenesと同じロジックで
// 開通先を解決する。既にroutineCursors.seekDecisions[trainId]に決定がある分岐は
// 再解決せず(Dequeueしない)その決定値をそのまま通す。在線ガード中の分岐は
// カーソルを消費せず、前回までの決定(seekDecisions、なければheldDecisions)を
// heldDecisions[trainId]へ預ける。ガードが外れたら、その決定を使う。**この関数は共有activeSlotへは
// 一切書き込まない**(先読みは経路をプレビューするだけで、実際の分岐転換は物理通過
// パス(ApplyPointRoutinesAheadAcrossScenes)が担う)。呼び出しの最後に、今回のwalkで
// 通過した分岐全ての決定でroutineCursors.seekDecisions[trainId]と
// heldDecisions[trainId]を丸ごと置き換える
// (前回pass分は破棄。RailSim II の「search passごとに集合を作り直す」規則と同じ)。
void ResolveSeekAheadPointRoutines(
    const std::function<TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    TrainId trainId, size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext);

// ResolveSeekAheadSpan と同じ。spanに前の tick の結果を渡すと、新しい先端から再生して使い回す
// (ForwardSpanReplay.h)。spanは、結果で置き換わる。再生できたときだけ真を返す。
// maxHeadSearch が0なら、再生を試みずに全走査する。
bool ResolveSeekAheadSpanReusing(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    TrainId trainId, size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext, ForwardScanSpan& span, size_t maxHeadSearch);

// ResolveSeekAheadPointRoutinesと同じ先読み(分岐の開通先の決定、seekDecisions・heldDecisionsの
// 置き換え)を、前方spanの走査と同じ1回の走査で行い、spanを返す。spanは、決定した開通先
// (ガード中の分岐は今の開通先)をたどった結果で、ResolveSeekAheadPointRoutinesのあとに
// seekDecisions[trainId]を渡して ScanForwardSpanAcrossScenes を呼んだ結果と同じになる。
// 共有activeSlotへは書き込まない。
ForwardScanSpan ResolveSeekAheadSpan(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    TrainId trainId, size_t startScene, const TrackPosition& start, double ds,
    PointRoutineCursors& routineCursors,
    const std::unordered_set<Guid, GuidHash>& occupiedBlocks,
    const PointConditionContext& conditionContext);

}  // namespace rs::world
