#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <magic_enum/magic_enum.hpp>

#include "SceneSlotPool.h"
#include "SlotBatchRow.h"

namespace rs::app {

class App;

// 動く部品を持つ情景のスロットを、定義単位のバッチで描く。
// スロットは可動部・アニメ・音・粒子を CPU 側で動かす部品として残し、描画だけをバッチに移す。
// 毎フレーム全個体を書き直さず、バッチごとに「どれかの個体の姿勢・行・上書きが変わったか」を見て、
// 変わったバッチだけを空にして積み直す。変わらないバッチには触れない(GPU へも書かない)。
class SceneSceneryBatching {
public:
    struct FrameStats {
        size_t slots = 0;          // 使用中の情景のスロット
        size_t noPose = 0;         // 姿勢をまだ計算していないので、描かなかったスロット
        size_t batchedSlots = 0;
        // スロットで描いた個体の数(理由ごと)。
        std::array<size_t, magic_enum::enum_count<TrainBatchFallbackReason>()> slotDrawn{};
        size_t batches = 0;        // 個体を持つバッチ
        size_t rebuiltMotion = 0;  // 姿勢か時間で動くアニメが変わって積み直したバッチ
        size_t rebuiltOther = 0;   // 個体の入れ替わり・行・バッチの作り直しで積み直したバッチ
        size_t unchanged = 0;      // 触れなかったバッチ
        size_t addFailures = 0;
        SlotBatchResolveStats resolve;
    };

    void BeginFrame(size_t slotCount);
    // 使用中の情景のスロット1つを数える。姿勢が無く描かないスロットは、理由として別に数える。
    void CountSlot(bool hasPose) {
        ++currentFrameStats_.slots;
        if (!hasPose) ++currentFrameStats_.noPose;
    }
    // バッチに個体を登録する。登録できたら nullopt、スロットで描くべきなら理由を返す。
    // 登録した個体は、EndFrame でまとめて積む。
    std::optional<TrainBatchFallbackReason> TryAddInstance(App& app, size_t slotIndex,
                                                           SceneSlotPool::Slot& slot);
    // 変わったバッチだけを積み直し、使われなくなったバッチを捨て、計測を進める。
    void EndFrame(App& app, const std::vector<SceneSlotPool::Slot>& slots);
    const FrameStats& CurrentFrameStats() const { return currentFrameStats_; }

private:
    struct SlotEntry {
        SlotBatchRowCache cache;
        // 行・上書きを解き直した回数。個体の行が変わったかを、バッチの指紋へ反映するのに使う。
        uint64_t resolveSerial = 0;
        // 時間で動くアニメを持つ個体は、毎フレーム上書きが変わる。
        bool timedAnimation = false;
    };
    struct BatchState {
        bool built = false;
        uint64_t stableFingerprint = 0; // 個体の並び・行・バッチの世代
        uint64_t motionFingerprint = 0; // 姿勢と時間で動くアニメ
    };

    bool Rebuild(App& app, const std::string& batchKey, const std::vector<size_t>& members,
                 const std::vector<SceneSlotPool::Slot>& slots);
    void LogProfile();

    std::vector<SlotEntry> entries_;
    std::unordered_map<std::string, std::vector<size_t>> accepted_;
    std::unordered_map<std::string, BatchState> states_;
    // EnsureBatch が一度失敗したキー。内容が変わらない限り、再試行しても結果は同じ。
    std::unordered_set<std::string> failedBatchKeys_;
    uint64_t frameSerial_ = 0;
    FrameStats currentFrameStats_;
    // 計測のログ用の積算。
    FrameStats windowTotals_;
    size_t windowFrames_ = 0;
    size_t unaccountedSlots_ = 0;
    size_t maxRebuiltMotionPerFrame_ = 0;
    size_t maxRebuiltOtherPerFrame_ = 0;
};

} // namespace rs::app
