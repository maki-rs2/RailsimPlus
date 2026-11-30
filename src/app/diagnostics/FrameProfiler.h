//
// FrameProfiler.h - フレームごとの計測の記録(--profile / --profile-frames)
//
// 1フレームごとの値(FrameProfileRecord)を区間に分けて溜め、終わりにCSVと要約を書く。
// 区間は、操作する計測なら起動から終了まで、起動するだけの計測ならレイアウト1本ごと。
// ファイルへの書き込みは計測の妨げになるので、記録中は行わずFlushで1回だけ書く。
// 要約(平均・最大・p95)は区間ごとに足し込むので、CSVの記録の上限を超えても欠けない。
//
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "FrameProfileRecord.h"

namespace rs::app {

struct FrameProfilerOptions {
    bool enabled = false;
    // CSVと要約を書くフォルダ(無ければ作る)。ファイル名は日時から決める。
    std::filesystem::path outputDirectory;
};

class FrameProfiler {
public:
    explicit FrameProfiler(FrameProfilerOptions options = {});

    bool Enabled() const { return options_.enabled; }
    // 区間の中か(区間の外のフレームは記録しない)。
    bool Recording() const { return options_.enabled && segmentOpen_; }

    // 区間を始める。開いている区間があれば閉じる。labelは要約に出す名前。
    void BeginSegment(std::string label);
    // 区間を閉じ、要約をログへ出す。
    void EndSegment();

    // 区間の中なら1フレームぶんを足す。
    void Record(const FrameProfileRecord& record);

    // 開いている区間を閉じ、CSVと要約をファイルへ書く。2回目以降は何もしない。
    void Flush();

private:
    struct Accumulated {
        std::array<double, magic_enum::enum_count<FrameMetric>()> sum{};
        std::array<double, magic_enum::enum_count<FrameMetric>()> max{};
        PhaseTimes<TrainTickPhase> trainSum;
        PhaseTimes<TrainTickPhase> trainMax;
        PhaseTimes<SceneryTickPhase> scenerySum;
        PhaseTimes<SceneryTickPhase> sceneryMax;
    };
    struct Segment {
        std::string label;
        size_t frames = 0;
        double ticks = 0.0;
        double firstFrameMs = 0.0;
        size_t hitches = 0;
        std::vector<double> cpuFrameMs; // p95を求める
        Accumulated accumulated;
        double workingSetMb = 0.0;
        double peakWorkingSetMb = 0.0;
        std::vector<std::string> lines; // 要約の行(閉じたときに作る)
    };
    struct StoredRecord {
        size_t segment = 0;
        uint64_t frameIndex = 0;
        FrameProfileRecord record;
    };

    void Summarize(Segment& segment) const;
    void WriteCsv(const std::filesystem::path& path) const;
    void WriteSummary(const std::filesystem::path& path) const;

    static constexpr size_t kMaxRecords = 32768; // CSVの記録の上限(超えると古いものから上書き)

    FrameProfilerOptions options_;
    std::vector<Segment> segments_;
    bool segmentOpen_ = false;
    std::vector<StoredRecord> records_;
    size_t nextSlot_ = 0;
    uint64_t nextFrameIndex_ = 0;
    bool flushed_ = false;
};

} // namespace rs::app
