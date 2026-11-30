//
// FrameClock.h - フレーム間の経過時間と、直近のフレームの平均から出すフレームレート
//
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <optional>

namespace rs::app {

class FrameClock {
public:
    // 毎フレーム1回呼ぶ。前の呼び出しからの経過秒を返す(最初の呼び出しは1/60秒)。
    float Tick() {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        float deltaSeconds = kFirstDeltaSeconds;
        if (last_.has_value()) {
            // 同じ時刻が続いても0にしない(0除算や「進まないフレーム」を作らない)。
            deltaSeconds = std::max(std::chrono::duration<float>(now - *last_).count(), kMinDeltaSeconds);
        }
        last_ = now;
        deltaSeconds_ = deltaSeconds;

        accumulatedSeconds_ += deltaSeconds - history_[historyIndex_];
        history_[historyIndex_] = deltaSeconds;
        historyIndex_ = (historyIndex_ + 1) % kAverageFrames;
        historyCount_ = std::min(historyCount_ + 1, kAverageFrames);
        return deltaSeconds;
    }

    float DeltaSeconds() const { return deltaSeconds_; }
    // 直近kAverageFrames(足りなければ記録したぶん)の平均から出したフレームレート[fps]。
    float Framerate() const {
        return accumulatedSeconds_ > 0.0f ? static_cast<float>(historyCount_) / accumulatedSeconds_ : 0.0f;
    }

private:
    static constexpr std::size_t kAverageFrames = 60;
    static constexpr float kFirstDeltaSeconds = 1.0f / 60.0f;
    static constexpr float kMinDeltaSeconds = 1.0e-6f;

    std::optional<std::chrono::steady_clock::time_point> last_;
    float deltaSeconds_ = kFirstDeltaSeconds;
    std::array<float, kAverageFrames> history_{};
    std::size_t historyIndex_ = 0;
    std::size_t historyCount_ = 0;
    float accumulatedSeconds_ = 0.0f;
};

} // namespace rs::app
