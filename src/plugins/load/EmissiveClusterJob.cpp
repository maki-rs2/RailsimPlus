//
// EmissiveClusterJob.cpp
//
#include "EmissiveClusterJob.h"

#include <exception>
#include <limits>
#include <stop_token>

#include <spdlog/spdlog.h>

#include "../../platform/thread/WorkerThread.h"

namespace rs::legacy_plugin {

namespace {

struct ClusterWorker {
    std::atomic<std::uint64_t> posted{0};
    std::atomic<std::uint64_t> finished{0};
    // 他のメンバを使うので、最後に置く。
    rs::platform_thread::WorkerThread<std::weak_ptr<EmissiveClusterSet>, bool> thread{
        [this](const std::weak_ptr<EmissiveClusterSet>& request, std::stop_token) {
            if (const std::shared_ptr<EmissiveClusterSet> set = request.lock()) set->Run();
            finished.fetch_add(1, std::memory_order_acq_rel);
            return true;
        }};

    // 終了時は、始めていない仕事を捨ててから止める。
    ~ClusterWorker() { thread.ClearPending(); }
};

ClusterWorker& Worker() {
    static ClusterWorker worker;
    return worker;
}

} // namespace

const EmissiveClusterSet::Clusters& EmissiveClusterSet::Wait() {
    Run();
    std::unique_lock<std::mutex> lock(mutex_);
    done_.wait(lock, [this] { return ready_.load(std::memory_order_acquire); });
    return clusters_;
}

void EmissiveClusterSet::Run() {
    BuildFn build;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        build.swap(build_);
    }
    if (!build) return;
    Clusters result;
    try {
        result = build();
    } catch (const std::exception& error) {
        spdlog::warn("[local_light] 発光面のまとまりを作れませんでした: {}", error.what());
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        clusters_ = std::move(result);
        ready_.store(true, std::memory_order_release);
    }
    done_.notify_all();
}

void PostEmissiveClusterJob(const std::shared_ptr<EmissiveClusterSet>& set) {
    ClusterWorker& worker = Worker();
    worker.posted.fetch_add(1, std::memory_order_acq_rel);
    worker.thread.Post(set, 0);
    // 結果は受け皿に入るので、出口に溜まる分は捨てる。
    worker.thread.Drain(std::numeric_limits<size_t>::max());
}

std::uint64_t EmissiveClusterJobsPosted() {
    return Worker().posted.load(std::memory_order_acquire);
}

std::uint64_t EmissiveClusterJobsFinished() {
    return Worker().finished.load(std::memory_order_acquire);
}

} // namespace rs::legacy_plugin
