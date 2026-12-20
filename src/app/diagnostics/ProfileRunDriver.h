//
// ProfileRunDriver.h - 起動するだけの計測(--profile-frames)の進行役
//
// --openlayoutで指定したレイアウトを1つのプロセスで順に開き、1本ごとに計測の区間を作る。
// 区間は既定で読込が落ち着いて助走を終えてから決めたフレーム数、--profile-from-loadなら読込の開始から。
// 全部終えたら終了する。プロセスの中に残るもの(キャッシュ・GPU資源)の影響も、順に開いて比べられる。
//
#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../workspace/StartupScreen.h"

namespace rs::app {

class FrameProfiler;
class LayoutPersistenceAction;
class SceneRenderer;

struct ProfileRunOptions {
    int frames = 0;          // 1本ごとに記録するフレーム数(0なら進行役は動かない)
    bool fromLoad = false;   // 読込の開始から記録する
    // 読込が落ち着いたら入る画面。助走の前に入るので、画面に入った直後の重さは区間に入らない。
    std::optional<workspace::StartupScreen> screen;
};

class ProfileRunDriver {
public:
    // paths: 開くレイアウト。先頭は起動時に開かれている前提(開くのは2本目から)。
    ProfileRunDriver(ProfileRunOptions options, std::vector<std::string> paths);

    bool Active() const { return options_.frames > 0 && !paths_.empty(); }
    bool Finished() const { return phase_ == Phase::Done; }

    // 毎フレーム、Syncの後に呼ぶ。startupPending: 起動時に指定した読込がまだ終わっていない。
    // enterScreen: 画面を指定したとき、読込が落ち着いたフレームで1回呼ぶ。
    void Tick(bool startupPending, LayoutPersistenceAction& action, const SceneRenderer& renderer,
              FrameProfiler& profiler, const std::function<void(const workspace::StartupScreen&)>& enterScreen);

private:
    enum class Phase { Loading, Warmup, Recording, Done };

    void BeginLayout(FrameProfiler& profiler);
    std::string SegmentLabel() const;

    ProfileRunOptions options_;
    std::vector<std::string> paths_;
    size_t index_ = 0;
    Phase phase_ = Phase::Loading;
    bool started_ = false;
    // 読み込みを始めてから数えたフレーム数(読込ジョブは次のフレームから動き出すため、直後は待つ)。
    int framesSinceLoad_ = 0;
    // 読み込みを始めた時刻(読込が落ち着くまでの時間を、ログへ1行出すために使う)。
    std::chrono::steady_clock::time_point loadStart_;
    // 読込が落ち着いてから数えた助走のフレーム数。
    int warmupFrames_ = 0;
    // 区間に入れたフレーム数(読込から記録するときは、読込が終わってからの分だけ数える)。
    int recordedFrames_ = 0;
};

} // namespace rs::app
