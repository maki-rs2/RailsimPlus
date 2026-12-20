//
// SwitchDependencyGate.h - 発動条件が参照するスイッチの値を覚えて、変わっていなければ判定を飛ばす
//
#pragma once

#include <cstdint>
#include <span>
#include <vector>


namespace rs::legacy_pi {

// 発動条件の判定は、参照するスイッチの値だけで決まる。参照する値が前回と
// 同じなら、判定し直しても結果は変わらない。スイッチの世代はどれか1つの値が変わると進むので、
// 世代だけを見ると、時刻のように頻繁に変わるスイッチ1つのために、無関係な条件まで全部
// 判定し直すことになる。この門番は、条件ごとに参照する値を比べて、その判定を飛ばす。
class SwitchDependencyGate {
public:
    // 参照するスイッチの番号を決める。決め直したあとの最初の Changed は true を返す。
    void SetIndices(std::vector<int> indices);
    // 初回・番号を決め直した直後・参照する値のどれかが前回と違うときに true を返し、今の値を覚える。
    bool Changed(std::span<const int32_t> values);

private:
    std::vector<int> indices_;
    std::vector<int32_t> values_;
    bool valid_ = false;
};

} // namespace rs::legacy_pi
