#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include "BlockSpeedLimit.h"
#include "EdgeIndex.h"
#include "TrackForwardScan.h"
#include "WarpLinkTable.h"

namespace rs::world {

struct TrackGraph;
struct TrackNode;

struct WarpForwardScanResult {
    bool found = false;
    size_t sceneIndex = 0;
    Guid foundEdge = NilGuid();
    double distance = 0.0;
    TrackPosition entryPos;
    int warpHops = 0;
    bool atEnd = false;
};

struct EdgeAheadAcrossScenes {
    size_t sceneIndex = 0;
    Guid edge = NilGuid();
    double distance = 0.0;
    bool alongEdgeDir = true;
    double entryS = 0.0;
    // 走査開始位置からこのedgeへ到達するまでにまたいだwarpの回数。呼び出し側は
    // これが0でないentryのsceneIndex/edgeを、開始シーンのgraphで引いてはならない。
    int warpHops = 0;
    // 進む向きの出口のノードが、分岐(ポイント)かもしれないか。falseなら、どちらの面も分岐しない。
    // 走査が出口のノードを見たときに求める。走査以外で作った要素はtrueのまま(調べる側が確かめる)。
    bool exitMayBePoint = true;
    // 走査が値で写した、edgeの静的な情報。tick をまたいで持つのは値だけで、ポインタは持たない。
    // この要素を作るのは走査だけ(ContinueScanAcrossScenes)で、必ず値を写す。初期値(全フラグが立ち、
    // 長さが負)は、値を写していない要素を見分けるためで、前の span の再生は、そういう要素を使わない。
    uint8_t indexFlags = kEdgeIndexUnknown;
    double edgeLengthM = -1.0;
};

// edgeにその索引の対応があるか(走査が写したフラグ)。
inline bool SpanEntryHas(const EdgeAheadAcrossScenes& entry, uint8_t flag) {
    return (entry.indexFlags & flag) != 0;
}

struct OccupiedRangeAcrossScenes {
    size_t sceneIndex = 0;
    Guid edge = NilGuid();
    double sBegin = 0.0;
    double sEnd = 0.0;
};

// 走査が打ち切られた理由。行き止まり/未開通ポイント/warp未接続で終端したのか、
// maxSearchMを使い切ったのかを呼び出し側が区別するために返す。
struct WarpScanTermination {
    bool atEnd = false;
    bool exceededMax = false;
    ScanEndReason reason = ScanEndReason::None;
    // 観察者が、距離以外の理由(出口が解決できないなど)で決定を打ち切った。この結果は、次の tick に
    // 使い回さない(分岐でない出口を、nodeを引かずに進めてよいのは、観察者が打ち切らないとき)。
    bool observerStopped = false;
};

struct ForwardScanSpan {
    std::vector<EdgeAheadAcrossScenes> entries;
    double scannedM = 0.0;
    WarpScanTermination termination;
};

// 走査の歩に合わせて呼ばれる。分岐の開通先を決めながら、同じ1回の走査でspanも作るために使う。
class ForwardScanObserver {
public:
    virtual ~ForwardScanObserver() = default;
    // edgeの出口のnodeに着いたとき、次のリンクを選ぶ前に呼ぶ。toEndMはそのedgeを出口まで進む距離
    // (距離の上限を超えて打ち切るedgeでは、出口のnodeを見ないので呼ばない)。
    virtual void OnExitNode(const TrackGraph& graph, const TrackNode& node, const Guid& sharedNode,
                            const Guid& cameFromEdge, double toEndM) = 0;
    // 分岐でない出口を、nodeを引かずに通る。距離だけを進める(OnExitNodeと同じ式で残り距離を引く)。
    virtual void OnExitSkipped(double toEndM) = 0;
    // 前の走査の結果を再生するとき、この出口を再生してよいか。副作用なしで答える。真なら
    // OnExitNodeを呼んで、前の走査と同じ結果になる(ルーチンを消費しない)。偽なら、この要素から
    // 本物の走査に引き継ぐ。
    virtual bool CanReplayExit(const TrackGraph& graph, const TrackNode& node, const Guid& sharedNode,
                               const Guid& cameFromEdge, double toEndM) const = 0;
    // 距離以外の理由で決定を打ち切ったか。
    virtual bool StoppedForOtherReason() const = 0;
    // 次のリンクの選択に使う開通先の上書き。OnExitNodeで決めたものを含む。
    virtual const NodeSlotOverride* SlotOverride() const = 0;
};

// 1歩で進む距離。edgeの入口の位置sから、進む向きの端までの長さ。走査と再生の両方がこの1か所を使う。
inline double ScanToEndM(int direction, double entryS, double edgeLengthM) {
    return direction >= 0 ? edgeLengthM - entryS : entryS;
}

// observerを渡すと、slotOverrideの代わりに observer->SlotOverride() を使う。
ForwardScanSpan ScanForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const NodeSlotOverride* slotOverride = nullptr, ForwardScanObserver* observer = nullptr);

// 走査が覆った距離。上限で打ち切ったなら上限、そうでなければ最後のedgeの終わりまで。
double ScannedDistanceM(const std::function<const TrackGraph*(size_t)>& graphForScene,
                        const ForwardScanSpan& span, double maxSearchM);

// spanのfromIndex番目の要素から、観察者つきで走査をやり直す。fromIndex以降の要素は捨てて、その要素の
// 入口から続きを作る(distance・warpHops・hopの数え方は、最初から走査したときと同じ)。
void ResumeForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, ForwardScanSpan& span, size_t fromIndex, double maxSearchM,
    const NodeSlotOverride* slotOverride = nullptr, ForwardScanObserver* observer = nullptr);

// spanをmaxSearchMまで延ばす。spanの最後のedgeから走査を続けるので、軌道とポイントの開通先が
// spanを作ったときと同じなら、spanの始点からmaxSearchMまで最初から走査した結果と同じになる。
// spanが距離の上限で打ち切られていない(終端に着いた・空)か、maxSearchMがspanの距離以下なら、spanをそのまま返す。
ForwardScanSpan ExtendForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, const ForwardScanSpan& span, double maxSearchM,
    const NodeSlotOverride* slotOverride = nullptr);

std::vector<EdgeAheadAcrossScenes> ScanEdgesAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    WarpScanTermination* outTermination = nullptr, const NodeSlotOverride* slotOverride = nullptr,
    ForwardScanObserver* observer = nullptr);

std::vector<OccupiedRangeAcrossScenes> ScanOccupiedRangesAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const NodeSlotOverride* slotOverride = nullptr);
// span.entries[entryIndex] の edge のうち、maxSearchM までに通る範囲。長さ0や edge が無いときは空。
// span は maxSearchM まで走査済みであること(ScanOccupiedRangesAheadAcrossScenes は全 entry をこれで変換する)。
std::optional<OccupiedRangeAcrossScenes> OccupiedRangeOfSpanEntry(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const ForwardScanSpan& span,
    size_t entryIndex, double maxSearchM);
std::vector<OccupiedRangeAcrossScenes> ScanOccupiedRangesAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const ForwardScanSpan& span, const NodeSlotOverride* slotOverride = nullptr);

std::vector<SpeedLimitAhead> ScanSpeedLimitsAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const NodeSlotOverride* slotOverride = nullptr,
    const SignalSpeedForTrainFn& signalSpeed = SignalSpeedForTrainFn());
std::vector<SpeedLimitAhead> ScanSpeedLimitsAheadAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start, double maxSearchM,
    const ForwardScanSpan& span, const NodeSlotOverride* slotOverride = nullptr,
    const SignalSpeedForTrainFn& signalSpeed = SignalSpeedForTrainFn());

WarpForwardScanResult FindForwardEdgeAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start,
    const std::function<bool(size_t sceneIndex, const Guid& edge)>& isTarget,
    double maxSearchM, const NodeSlotOverride* slotOverride = nullptr);
WarpForwardScanResult FindForwardEdgeAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start,
    const std::function<bool(size_t sceneIndex, const Guid& edge)>& isTarget,
    double maxSearchM, const ForwardScanSpan& span, const NodeSlotOverride* slotOverride = nullptr);
// 要素ごと判定する版。走査が値で写したフラグ(SpanEntryHas)で判定でき、edgeごとに引かずに済む。
WarpForwardScanResult FindForwardEdgeAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene,
    const WarpLinkTable& warpTable, size_t startScene, TrackPosition start,
    const std::function<bool(const EdgeAheadAcrossScenes& entry)>& isTargetEntry,
    double maxSearchM, const ForwardScanSpan& span, const NodeSlotOverride* slotOverride = nullptr);

} // namespace rs::world
