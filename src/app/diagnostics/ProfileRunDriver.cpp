#include "ProfileRunDriver.h"

#include "../action/LayoutPersistenceAction.h"
#include "../scene/SceneRenderer.h"
#include "FrameProfiler.h"

#include <spdlog/spdlog.h>

#include <windows.h>
#include <psapi.h>

namespace rs::app {

namespace {

// 読み込みを始めたあと、ジョブの終わりを見る前に待つフレーム数。
constexpr int kMinLoadFrames = 3;
// 読込が落ち着いてから区間を始めるまでの助走のフレーム数。落ち着いた直後も、配置物のGPU登録などで
// 重いフレームと追いつきのtickが続くことがある。それを区間に入れないため。
constexpr int kWarmupFrames = 240;

constexpr double kBytesPerMb = 1024.0 * 1024.0;

// 読込が落ち着くまでの時間と、そのときのプロセスのメモリ(ワーキングセットとコミット)を1行出す。
void LogLoadSettled(const std::string& label, double loadMs) {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
    spdlog::info("[profile] 読込完了: {} 読込時間={:.0f}ms ワーキングセット={:.0f}MB コミット={:.0f}MB ピーク={:.0f}MB",
                 label, loadMs, static_cast<double>(counters.WorkingSetSize) / kBytesPerMb,
                 static_cast<double>(counters.PrivateUsage) / kBytesPerMb,
                 static_cast<double>(counters.PeakWorkingSetSize) / kBytesPerMb);
}

std::string DisplayName(const std::string& path) {
    const size_t slash = path.find_last_of("\\/");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

} // namespace

ProfileRunDriver::ProfileRunDriver(ProfileRunOptions options, std::vector<std::string> paths)
    : options_(options), paths_(std::move(paths)) {}

std::string ProfileRunDriver::SegmentLabel() const {
    return std::to_string(index_ + 1) + "/" + std::to_string(paths_.size()) + " " + DisplayName(paths_[index_]);
}

void ProfileRunDriver::BeginLayout(FrameProfiler& profiler) {
    phase_ = Phase::Loading;
    framesSinceLoad_ = 0;
    warmupFrames_ = 0;
    recordedFrames_ = 0;
    loadStart_ = std::chrono::steady_clock::now();
    if (options_.fromLoad) profiler.BeginSegment(SegmentLabel());
}

void ProfileRunDriver::Tick(bool startupPending, LayoutPersistenceAction& action, const SceneRenderer& renderer,
                            FrameProfiler& profiler, const std::function<void(const workspace::StartupScreen&)>& enterScreen) {
    if (!Active() || phase_ == Phase::Done) return;
    if (!started_) {
        started_ = true;
        BeginLayout(profiler);
    }

    if (phase_ == Phase::Loading) {
        ++framesSinceLoad_;
        // 読込ジョブのあとの配置の反映が終わるまで(画面が「読込中」の間)は、読込のうちとして扱う。
        const bool busy = startupPending || action.HasPendingLoad() || action.IsLoading() || renderer.LoadSettling();
        if (busy || framesSinceLoad_ < kMinLoadFrames) return;
        LogLoadSettled(SegmentLabel(),
                       std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - loadStart_).count());
        if (options_.screen.has_value() && enterScreen) enterScreen(*options_.screen);
        // 読込から記録するときは、落ち着いた直後の重さも区間に入れる(助走を待たない)。
        phase_ = options_.fromLoad ? Phase::Recording : Phase::Warmup;
        return;
    }

    if (phase_ == Phase::Warmup) {
        if (++warmupFrames_ < kWarmupFrames) return;
        phase_ = Phase::Recording;
        profiler.BeginSegment(SegmentLabel());
        return;
    }

    if (++recordedFrames_ < options_.frames) return;
    profiler.EndSegment();
    if (index_ + 1 >= paths_.size()) {
        phase_ = Phase::Done;
        return;
    }
    ++index_;
    BeginLayout(profiler);
    // ボタンからの読込と同じ予約の経路に乗せる。適用は次のフレームの頭で行われ、そのあとに
    // Sync(先読みの開始)と編集ビューの再構築が続く順序までGUIと揃う。
    action.RequestLoadLayout(paths_[index_]);
    action.MarkPendingLoadIndicatorShown();
}

} // namespace rs::app
