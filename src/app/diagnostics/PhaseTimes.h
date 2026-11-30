//
// PhaseTimes.h - 処理の段ごとの所要時間を、段の列挙を添字にした配列で持つ
//
// 段は列挙で表し、名前は列挙の名前をそのまま使う(段を足すときは列挙に1つ足すだけ)。
// 計測の記録(FrameProfiler)は、段の名前と値をこの配列から読む。
//
#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <string_view>

#include <magic_enum/magic_enum.hpp>

#include "../workspace/EnumIndex.h"

namespace rs::app {

template <typename Phase>
struct PhaseTimes {
    static constexpr std::size_t kCount = magic_enum::enum_count<Phase>();

    std::array<double, kCount> ms{};

    double& operator[](Phase phase) { return ms[workspace::EnumIndex(phase)]; }
    double operator[](Phase phase) const { return ms[workspace::EnumIndex(phase)]; }

    void Add(const PhaseTimes& other) {
        for (std::size_t i = 0; i < kCount; ++i) ms[i] += other.ms[i];
    }

    static std::string_view Name(std::size_t index) {
        return magic_enum::enum_name(magic_enum::enum_value<Phase>(index));
    }
};

// スコープの経過時間を、段の時間へ足す。
template <typename Phase>
class ScopedPhase {
public:
    ScopedPhase(PhaseTimes<Phase>& times, Phase phase)
        : target_(times[phase]), start_(std::chrono::steady_clock::now()) {}
    ~ScopedPhase() {
        target_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
    }
    ScopedPhase(const ScopedPhase&) = delete;
    ScopedPhase& operator=(const ScopedPhase&) = delete;

private:
    double& target_;
    std::chrono::steady_clock::time_point start_;
};

} // namespace rs::app
