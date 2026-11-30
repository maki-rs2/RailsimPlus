//
// ForwardSpanReplay.h - 前の tick の前方 span を、新しい先端から再生して使い回す。
//
#pragma once

#include <cstddef>
#include <functional>

#include "TrackTraversal.h"
#include "WarpForwardScan.h"
#include "WarpLinkTable.h"

namespace rs::world {

struct TrackGraph;

// 前の走査の結果 span を、新しい先端 start から再生して、start から最初に走査したときと同じ
// span(distance・warpHops・termination・scannedM まで bit 単位で同じ)にする。span をその場で書き換える。
//
// - 新しい先端は、spanの先頭から maxHeadSearch 件までの要素から探す(シーン・edge・向きが一致し、
//   位置がその要素の進行区間の中にある、最初のもの)。見つからないときや、spanが再生できない
//   (使い回さない印がある・値が写されていない要素)ときは、何も書き換えずに false を返す。
// - 再生は、観察者が再生してよいと答える出口の間だけ行う。再生できない出口に来たら、その要素から
//   本物の走査に引き継ぐ。最後の要素は、いつも本物の走査で処理する。再生の途中から全走査へ戻ることは
//   しないので、観察者が決定を消費するのは、本物の走査のときだけ(二重に消費しない)。
// - maxSearchM が前回より縮んでいれば、全走査と同じ式で、同じ要素で止まる。
bool ReplayForwardSpanAcrossScenes(
    const std::function<const TrackGraph*(size_t)>& graphForScene, const WarpLinkTable& warpTable,
    ForwardScanSpan& span, size_t startScene, const TrackPosition& start, double maxSearchM,
    size_t maxHeadSearch, ForwardScanObserver& observer);

}  // namespace rs::world
