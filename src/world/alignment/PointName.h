//
// PointName.h - 分岐(TrackNode のうち IsPoint() のもの)に、番号付きの既定名を振る。
//
#pragma once

#include <functional>
#include <string>

#include "Guid.h"

namespace rs::world {
struct TrackGraph;

// 既定名の書式(「{number}」を番号に置き換える。例: 「分岐 {number}」)を返す関数を登録する。
// 名前を振るたびに呼ぶので、表示言語を切り替えたあとは新しい言語の書式で振る。
// 敷設・.rs2の取り込み・古い保存データの読込のどの経路でも同じ書式を使うよう、ここに1つだけ持つ。
// 登録していないときは名前を振らない。
void SetDefaultPointNamePattern(std::function<std::string()> pattern);

// node が分岐で、名前が空なら、同じグラフで使われていない最小の番号で既定名を振る。
// 振ったら true。分岐でない・すでに名前がある・node が無い・書式が未登録のときは何もせず false。
bool AssignDefaultPointName(TrackGraph& graph, const Guid& node);

// 名前が空の分岐すべてに既定名を振る(.rs2の取り込みや古い保存データの読込の後に呼ぶ)。
// ノードの位置に依らず毎回同じ結果にするため、振る順は graph.nodes の走査順ではなく
// guid の昇順にする。振った数を返す(書式が未登録なら0)。
int AssignDefaultPointNames(TrackGraph& graph);

}  // namespace rs::world
