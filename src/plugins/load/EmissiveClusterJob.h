//
// EmissiveClusterJob.h - 自己発光の面のまとまりの受け皿と、それを作る常駐ワーカー
//
// まとまりを作る処理は画像の読込を伴って重いので、走行中や読込中のモデルの切り替えではワーカーへ回す。
// 受け皿は組立メッシュを作り直すたびに新しいものに替えるので、古い仕事の結果は誰も読まない。
//
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "../../render/effects/EmissiveClusters.h"

namespace rs::legacy_plugin {

// 組立メッシュ1つ分のまとまり。
class EmissiveClusterSet {
public:
    using Clusters = std::vector<rs::render::EmissiveCluster>;
    using BuildFn = std::function<Clusters()>;

    explicit EmissiveClusterSet(Clusters clusters) : clusters_(std::move(clusters)), ready_(true) {}
    explicit EmissiveClusterSet(BuildFn build) : build_(std::move(build)) {}

    // 出来上がっていれば結果、まだなら nullptr(待たない)。発光する面が無ければ空の配列。
    const Clusters* Ready() const { return ready_.load(std::memory_order_acquire) ? &clusters_ : nullptr; }
    // 結果を返す。誰も作り始めていなければ呼んだスレッドで作り、作っている途中なら終わるまで待つ。
    const Clusters& Wait();
    // 誰も作り始めていなければ、呼んだスレッドで作る。
    void Run();

private:
    std::mutex mutex_;
    std::condition_variable done_;
    BuildFn build_; // 作り始めた人が持っていく
    Clusters clusters_;
    std::atomic<bool> ready_{false};
};

// 常駐ワーカー1本の待ち行列へ積む(積んだ順に作る)。受け皿を持つ側がいなくなった仕事は飛ばす。
void PostEmissiveClusterJob(const std::shared_ptr<EmissiveClusterSet>& set);

// これまでに積んだ仕事の数と、終えた(飛ばした分を含む)仕事の数。
std::uint64_t EmissiveClusterJobsPosted();
std::uint64_t EmissiveClusterJobsFinished();

} // namespace rs::legacy_plugin
