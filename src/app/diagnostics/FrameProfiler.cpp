#include "FrameProfiler.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

#include <spdlog/spdlog.h>

#include "../../platform/text/Encoding.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>

namespace rs::app {

namespace {

// 「引っかかり」と数えるフレーム時間[ms]。
constexpr double kHitchMs = 100.0;
constexpr double kBytesPerMb = 1024.0 * 1024.0;
constexpr double kP95 = 0.95;

double CpuFrameMsOf(const FrameProfileRecord& record) { return record[FrameMetric::CpuFrameMs]; }

std::string PathText(const std::filesystem::path& path) { return rs::platform_text::WideToUtf8(path.wstring()); }

std::string FileStamp() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &now);
    std::ostringstream out;
    out << std::put_time(&local, "%Y%m%d-%H%M%S");
    return out.str();
}

template <typename Phase>
void AccumulatePhases(PhaseTimes<Phase>& sum, PhaseTimes<Phase>& max, const PhaseTimes<Phase>& value) {
    for (size_t i = 0; i < PhaseTimes<Phase>::kCount; ++i) {
        sum.ms[i] += value.ms[i];
        max.ms[i] = std::max(max.ms[i], value.ms[i]);
    }
}

// 要約の1行(平均・最大、tickごとの値は1tickあたりも)。0件を検証する列も表の指定に従って出す。
void AppendSummaryLine(std::vector<std::string>& lines, std::string_view name, double sum, double max,
                       size_t frames, double ticks, bool perTick, bool showZero = false) {
    if (!showZero && sum == 0.0 && max == 0.0) return;
    std::ostringstream line;
    line << std::fixed << std::setprecision(3) << "  " << name << ": 平均/フレーム=" << sum / static_cast<double>(frames)
         << " 最大=" << max;
    if (perTick && ticks > 0.0) line << " 平均/tick=" << sum / ticks;
    lines.push_back(line.str());
}

template <typename Phase>
void AppendPhaseLines(std::vector<std::string>& lines, std::string_view prefix, const PhaseTimes<Phase>& sum,
                      const PhaseTimes<Phase>& max, size_t frames, double ticks) {
    for (size_t i = 0; i < PhaseTimes<Phase>::kCount; ++i) {
        AppendSummaryLine(lines, std::string(prefix) + std::string(PhaseTimes<Phase>::Name(i)), sum.ms[i], max.ms[i],
                          frames, ticks, true);
    }
}

} // namespace

FrameProfiler::FrameProfiler(FrameProfilerOptions options) : options_(std::move(options)) {
    if (options_.enabled) records_.reserve(kMaxRecords);
}

void FrameProfiler::BeginSegment(std::string label) {
    if (!options_.enabled) return;
    EndSegment();
    Segment segment;
    segment.label = std::move(label);
    segments_.push_back(std::move(segment));
    segmentOpen_ = true;
}

void FrameProfiler::EndSegment() {
    if (!segmentOpen_) return;
    segmentOpen_ = false;
    Segment& segment = segments_.back();
    PROCESS_MEMORY_COUNTERS counters{};
    counters.cb = sizeof(counters);
    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters));
    segment.workingSetMb = static_cast<double>(counters.WorkingSetSize) / kBytesPerMb;
    segment.peakWorkingSetMb = static_cast<double>(counters.PeakWorkingSetSize) / kBytesPerMb;
    Summarize(segment);
    for (const std::string& line : segment.lines) spdlog::info("[profile] {}", line);
}

void FrameProfiler::Record(const FrameProfileRecord& record) {
    if (!Recording()) return;
    Segment& segment = segments_.back();
    const double cpuFrameMs = CpuFrameMsOf(record);
    if (segment.frames == 0) segment.firstFrameMs = cpuFrameMs;
    ++segment.frames;
    segment.ticks += record[FrameMetric::GameTicks];
    if (cpuFrameMs >= kHitchMs) ++segment.hitches;
    segment.cpuFrameMs.push_back(cpuFrameMs);
    Accumulated& accumulated = segment.accumulated;
    for (size_t i = 0; i < record.values.size(); ++i) {
        accumulated.sum[i] += record.values[i];
        accumulated.max[i] = std::max(accumulated.max[i], record.values[i]);
    }
    AccumulatePhases(accumulated.trainSum, accumulated.trainMax, record.trainPhases);
    AccumulatePhases(accumulated.scenerySum, accumulated.sceneryMax, record.sceneryPhases);

    StoredRecord stored{segments_.size() - 1, nextFrameIndex_++, record};
    if (records_.size() < kMaxRecords) {
        records_.push_back(std::move(stored));
    } else {
        records_[nextSlot_] = std::move(stored);
        nextSlot_ = (nextSlot_ + 1) % kMaxRecords;
    }
}

void FrameProfiler::Summarize(Segment& segment) const {
    segment.lines.clear();
    std::ostringstream head;
    head << std::fixed << std::setprecision(1) << segment.label << ": フレーム数=" << segment.frames
         << " tick数=" << segment.ticks;
    if (segment.frames > 0) {
        std::vector<double> sorted = segment.cpuFrameMs;
        std::sort(sorted.begin(), sorted.end());
        const size_t p95Index =
            std::min(sorted.size() - 1, static_cast<size_t>(static_cast<double>(sorted.size()) * kP95));
        const double meanMs = segment.accumulated.sum[workspace::EnumIndex(FrameMetric::CpuFrameMs)] /
                              static_cast<double>(segment.frames);
        head << " 先頭=" << segment.firstFrameMs << "ms 平均=" << meanMs << "ms p95=" << sorted[p95Index]
             << "ms 最大=" << sorted.back() << "ms " << kHitchMs << "ms以上=" << segment.hitches << "フレーム";
    }
    head << std::setprecision(0) << " ワーキングセット=" << segment.workingSetMb << "MB ピーク="
         << segment.peakWorkingSetMb << "MB";
    segment.lines.push_back(head.str());
    if (segment.frames == 0) return;
    const Accumulated& accumulated = segment.accumulated;
    for (const FrameMetricInfo& info : kFrameMetrics) {
        const size_t index = workspace::EnumIndex(info.metric);
        AppendSummaryLine(segment.lines, info.name, accumulated.sum[index], accumulated.max[index], segment.frames,
                          segment.ticks, info.perTick, info.showZero);
    }
    AppendPhaseLines(segment.lines, "train.", accumulated.trainSum, accumulated.trainMax, segment.frames,
                     segment.ticks);
    AppendPhaseLines(segment.lines, "scenery.", accumulated.scenerySum, accumulated.sceneryMax, segment.frames,
                     segment.ticks);
}

void FrameProfiler::WriteCsv(const std::filesystem::path& path) const {
    std::ofstream out(path);
    if (!out.is_open()) {
        spdlog::warn("[profile] CSVを書けませんでした: {}", PathText(path));
        return;
    }
    out << "segment,frameIndex";
    for (const FrameMetricInfo& info : kFrameMetrics) out << ',' << info.name;
    for (size_t i = 0; i < PhaseTimes<TrainTickPhase>::kCount; ++i)
        out << ",train." << PhaseTimes<TrainTickPhase>::Name(i);
    for (size_t i = 0; i < PhaseTimes<SceneryTickPhase>::kCount; ++i)
        out << ",scenery." << PhaseTimes<SceneryTickPhase>::Name(i);
    out << '\n' << std::fixed << std::setprecision(3);
    // 上限に達する前は追記順、達したあとはnextSlot_が最も古い記録を指すので、そこから1周する。
    const size_t count = records_.size();
    for (size_t i = 0; i < count; ++i) {
        const StoredRecord& stored = records_[(nextSlot_ + i) % count];
        out << stored.segment + 1 << ',' << stored.frameIndex;
        for (const double value : stored.record.values) out << ',' << value;
        for (const double value : stored.record.trainPhases.ms) out << ',' << value;
        for (const double value : stored.record.sceneryPhases.ms) out << ',' << value;
        out << '\n';
    }
}

void FrameProfiler::WriteSummary(const std::filesystem::path& path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out.is_open()) {
        spdlog::warn("[profile] 要約を書けませんでした: {}", PathText(path));
        return;
    }
    for (const Segment& segment : segments_) {
        for (const std::string& line : segment.lines) out << line << "\r\n";
        out << "\r\n";
    }
}

void FrameProfiler::Flush() {
    if (!options_.enabled || flushed_) return;
    flushed_ = true;
    EndSegment();
    std::error_code error;
    std::filesystem::create_directories(options_.outputDirectory, error);
    const std::string stamp = FileStamp();
    const std::filesystem::path csvPath = options_.outputDirectory / ("frame-" + stamp + ".csv");
    const std::filesystem::path summaryPath = options_.outputDirectory / ("frame-" + stamp + "-summary.txt");
    WriteCsv(csvPath);
    WriteSummary(summaryPath);
    spdlog::info("[profile] 書き出しました: {} / {}", PathText(csvPath), PathText(summaryPath));
}

} // namespace rs::app
