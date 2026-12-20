#pragma once

#include <cstdint>

#include "../../plugins/load/PluginRenderDefinition.h"

namespace rs::app {

// スロットごとの、解いた行の控え。バッチ・ヘッドライト・上げたメッシュのキーが同じ行を使う。
// 定義・スイッチの世代・個体の世代のどれかが変わったときだけ解き直す(EnsureSlotRow)。
struct SlotRowCache {
    rs::legacy_plugin::PluginRenderRow row;
    // row を解いたときの定義・スイッチの世代・個体の世代。
    const rs::legacy_plugin::PluginRenderDefinition* definition = nullptr;
    uint64_t switchGeneration = 0;
    uint64_t residencyGeneration = 0;
    // 解き直すたびに1つ進む。0=まだ解いていない。行から作ったものを、解き直したときだけ作り直すために使う。
    uint64_t serial = 0;
};

} // namespace rs::app
