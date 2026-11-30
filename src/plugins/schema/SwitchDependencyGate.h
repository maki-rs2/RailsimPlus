//
// SwitchDependencyGate.h - 発動条件が参照するスイッチの値を覚えて、変わっていなければ判定を飛ばす
//
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "SwitchExpr.h"
#include "TriggerInfo.h"

namespace rs::legacy_pi {

// 発動条件の判定(IsTriggerActive)は、参照するスイッチの値だけで決まる。参照する値が前回と
// 同じなら、判定し直しても結果は変わらない。スイッチの世代はどれか1つの値が変わると進むので、
// 世代だけを見ると、時刻のように頻繁に変わるスイッチ1つのために、無関係な条件まで全部
// 判定し直すことになる。この門番は、条件ごとに参照する値を比べて、その判定を飛ばす。
class SwitchDependencyGate {
public:
    // trig が参照するスイッチ名を足す。パースできない条件式があれば、常に判定し直す。
    void AddTrigger(const TriggerInfo& trig);

    // 初回・Invalidate のあと・参照する値のどれかが前回と違うときに true を返し、今の値を覚える。
    bool Changed(const SwitchResolver& resolve);

    // 次の Changed を必ず true にする(判定の結果を外から書き換えたとき)。
    void Invalidate() { valid_ = false; }

private:
    std::vector<std::string> names_;
    std::vector<int32_t> values_;
    bool alwaysChanged_ = false;
    bool valid_ = false;
};

} // namespace rs::legacy_pi
