//
// EdgeIndex.h - edgeごとの静的なフラグの表(閉塞・信号・番線の有無)。
//
// 前方の走査結果を使う側が、edgeごとに別々のマップを引かずに済むよう、走査が1回引いて値で写す。
// グラフの構造と登録(閉塞・信号・番線)が変わらない限り変わらない値だけを入れる。
//
#pragma once

#include <cstdint>

#include "Guid.h"

namespace rs::world {

struct TrackGraph;

inline constexpr uint8_t kEdgeInBlock = 1;               // 閉塞がかかる
inline constexpr uint8_t kEdgeHasSpeedSignal = 2;        // 速度制限の信号がある
inline constexpr uint8_t kEdgeHasPlatform = 4;           // 番線がある
inline constexpr uint8_t kEdgeHasStoppablePlatform = 8;  // 停車できる番線がある
// 走査以外で作ったspanの要素のフラグ。すべて立てて、使う側が元のマップを引くようにする
// (フラグが無いedgeは「確実に無い」、フラグがあるedgeは「あるかもしれない」と読む)。
inline constexpr uint8_t kEdgeIndexUnknown = 0xFF;

// edgeToBlocks・edgeToSpeedSignals・edgeToPlatforms・edgeToPlatform から表を作り直し、
// indexGeneration を、プロセス全体で一意な新しい値にする。3つの索引の再構築関数が、末尾で呼ぶ。
void RebuildEdgeIndex(TrackGraph& graph);

// edgeのフラグ。表に無ければ0。
uint8_t EdgeIndexFlags(const TrackGraph& graph, const Guid& edge);

}  // namespace rs::world
