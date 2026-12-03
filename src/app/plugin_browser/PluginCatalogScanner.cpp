#include "PluginCatalogScanner.h"

#include <algorithm>
#include <filesystem>
#include <stop_token>

#include <spdlog/spdlog.h>

#include "../../platform/text/Encoding.h"
#include "../../plugins/load/PluginHeaderRead.h"

namespace rs::app::plugin_browser {

namespace {

namespace fs = std::filesystem;

// ReadHeadersの1件で調べるフォルダ数。1件ずつだと出口のロックが多すぎるためまとめる。
constexpr std::size_t kFoldersPerRequest = 64;
// 優先度(小さいほど先)。前回の結果の読込は列挙より先に届くよう最初に、書込は最後にする。
constexpr int kPriorityLoadCache = -1;
constexpr int kPriorityHigh = 0;
constexpr int kPriorityNormal = 1;
constexpr int kPrioritySaveCache = 2;

ScanResponse ListKindDir(const ScanRequest& request, std::stop_token stopToken) {
    ScanResponse response;
    response.type = request.type;
    response.serial = request.serial;
    const fs::path dir = fs::path(rs::platform_text::Utf8ToWide(request.rootUtf8)) /
                         rs::platform_text::Utf8ToWide(GetBrowserKind(request.kind).folderName);
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    if (ec) return response; // 種別フォルダが無いルートは空として扱う
    for (const fs::directory_entry& item : it) {
        if (stopToken.stop_requested()) break;
        std::error_code itemEc;
        if (!item.is_directory(itemEc)) continue;
        response.folderNames.push_back(rs::platform_text::WideToUtf8(item.path().filename().wstring()));
    }
    std::sort(response.folderNames.begin(), response.folderNames.end());
    return response;
}

ScanResponse ReadHeaders(const ScanRequest& request, std::stop_token stopToken) {
    ScanResponse response;
    response.type = request.type;
    response.serial = request.serial;
    response.results.reserve(request.folders.size());
    for (const ScanRequest::Folder& folder : request.folders) {
        if (stopToken.stop_requested()) break;
        PluginScanResult result;
        const std::wstring folderWide = rs::platform_text::Utf8ToWide(folder.folderUtf8);
        const PluginScanResult* cached = nullptr;
        if (request.cache != nullptr) {
            const PluginScanCache::const_iterator found = request.cache->find(folder.folderUtf8);
            if (found != request.cache->end()) cached = &found->second;
        }
        if (cached != nullptr &&
            rs::legacy_plugin::ReadPluginCatalogStamp(folderWide, cached->header) == cached->stamp) {
            result = *cached;
            result.reused = true;
        } else {
            result.header = rs::legacy_plugin::ReadPluginHeader(folderWide);
            result.stamp = rs::legacy_plugin::ReadPluginHeaderStamp(folderWide, result.header);
        }
        result.generation = request.generation;
        result.rootIndex = request.rootIndex;
        result.kind = request.kind;
        result.relativeKey = folder.relativeKey;
        result.folderUtf8 = folder.folderUtf8;
        response.results.push_back(std::move(result));
    }
    return response;
}

ScanResponse EmptyResponse(const ScanRequest& request) {
    ScanResponse response;
    response.type = request.type;
    response.serial = request.serial;
    return response;
}

// ワーカースレッドで動く。受付だけを見て、ほかの状態には触らない。
ScanResponse ProcessRequest(const ScanRequest& request, std::stop_token stopToken) {
    switch (request.type) {
    case ScanRequest::Type::LoadCache: {
        ScanResponse response = EmptyResponse(request);
        response.loadedCache = LoadPluginScanCache(request.cacheFile, request.rootsUtf8);
        return response;
    }
    case ScanRequest::Type::ListKindDir:
        return ListKindDir(request, stopToken);
    case ScanRequest::Type::ReadHeaders:
        return ReadHeaders(request, stopToken);
    case ScanRequest::Type::SaveCache:
        if (request.cache != nullptr) SavePluginScanCache(request.cacheFile, request.rootsUtf8, *request.cache);
        break;
    }
    return EmptyResponse(request);
}

} // namespace

PluginCatalogScanner::PluginCatalogScanner() : worker_(&ProcessRequest) {}

int PluginCatalogScanner::PriorityOf(const ScanRequest& request) const {
    if (request.type == ScanRequest::Type::LoadCache) return kPriorityLoadCache;
    if (request.type == ScanRequest::Type::SaveCache) return kPrioritySaveCache;
    return std::find(priorityKinds_.begin(), priorityKinds_.end(), request.kind) != priorityKinds_.end()
               ? kPriorityHigh
               : kPriorityNormal;
}

void PluginCatalogScanner::Post(ScanRequest request) {
    request.serial = nextSerial_++;
    const int priority = PriorityOf(request);
    outstanding_[request.serial] = request;
    worker_.Post(std::move(request), priority);
}

void PluginCatalogScanner::Start(const std::vector<std::string>& rootsUtf8, std::uint64_t generation,
                                 const std::vector<BrowserKind>& priorityKinds,
                                 const std::filesystem::path& cacheFile, bool readCache) {
    // 前回の走査の書き込みは捨てない(読み込みが先に走って古い内容を読んでも、照合で読み直すので結果は同じ)。
    worker_.ClearPendingIf([](const ScanRequest& request) { return request.type != ScanRequest::Type::SaveCache; });
    outstanding_.clear(); // 処理中の1件の結果は、突き合わせる受付が無いので捨てられる
    unmerged_.clear();
    priorityKinds_ = priorityKinds;
    generation_ = generation;
    rootCount_ = rootsUtf8.size();
    rootsUtf8_ = rootsUtf8;
    cacheFile_ = cacheFile;
    cache_.reset();
    scanned_.clear();
    prefilled_ = false;
    changed_ = false;
    reusedCount_ = 0;
    updatedCount_ = 0;
    wasScanning_ = true;
    startTime_ = std::chrono::steady_clock::now();

    if (readCache) {
        ScanRequest load;
        load.type = ScanRequest::Type::LoadCache;
        load.generation = generation;
        load.rootsUtf8 = rootsUtf8;
        load.cacheFile = cacheFile;
        Post(std::move(load));
    }

    // 同じ優先度の中ではルート順・種別表の順に処理されるよう、その順にPostする。
    for (std::size_t rootIndex = 0; rootIndex < rootsUtf8.size(); ++rootIndex) {
        for (const BrowserKind kind : GetScanKinds()) {
            ScanRequest request;
            request.type = ScanRequest::Type::ListKindDir;
            request.generation = generation;
            request.rootIndex = rootIndex;
            request.rootUtf8 = rootsUtf8[rootIndex];
            request.kind = kind;
            Post(std::move(request));
        }
    }
}

void PluginCatalogScanner::SetPriorityKinds(const std::vector<BrowserKind>& priorityKinds) {
    priorityKinds_ = priorityKinds;
    // 受付の写しを出し直す。処理中の1件も写しに残っているので二重に積まれるが、
    // 先の結果を受け取った時点で写しから消えるため、後の結果は突き合わせられず捨てられる。
    // 書き込みは写しに無いので、捨てずに残す。
    worker_.ClearPendingIf([](const ScanRequest& request) { return request.type != ScanRequest::Type::SaveCache; });
    for (const std::pair<const std::uint64_t, ScanRequest>& item : outstanding_) {
        worker_.Post(item.second, PriorityOf(item.second));
    }
}

void PluginCatalogScanner::HandleListResponse(const ScanRequest& request, const ScanResponse& response) {
    const std::string kindFolder = GetBrowserKind(request.kind).folderName;
    const fs::path kindDir = fs::path(rs::platform_text::Utf8ToWide(request.rootUtf8)) /
                             rs::platform_text::Utf8ToWide(kindFolder);
    for (std::size_t begin = 0; begin < response.folderNames.size(); begin += kFoldersPerRequest) {
        const std::size_t end = std::min(begin + kFoldersPerRequest, response.folderNames.size());
        ScanRequest next;
        next.type = ScanRequest::Type::ReadHeaders;
        next.generation = request.generation;
        next.rootIndex = request.rootIndex;
        next.kind = request.kind;
        next.cache = cache_;
        for (std::size_t i = begin; i < end; ++i) {
            const std::string& name = response.folderNames[i];
            ScanRequest::Folder folder;
            folder.folderUtf8 = rs::platform_text::WideToUtf8((kindDir / rs::platform_text::Utf8ToWide(name)).wstring());
            folder.relativeKey = kindFolder + "/" + name;
            next.folders.push_back(std::move(folder));
        }
        Post(std::move(next));
    }
}

void PluginCatalogScanner::HandleResponse(ScanResponse& response) {
    const std::map<std::uint64_t, ScanRequest>::iterator found = outstanding_.find(response.serial);
    if (found == outstanding_.end()) return; // やり直し前の結果、または二重に積んだ片方
    const ScanRequest request = std::move(found->second);
    outstanding_.erase(found);
    if (request.generation != generation_) return;
    switch (response.type) {
    case ScanRequest::Type::LoadCache:
        HandleLoadedCache(response);
        break;
    case ScanRequest::Type::ListKindDir:
        HandleListResponse(request, response);
        break;
    case ScanRequest::Type::ReadHeaders:
        HandleHeaderResults(response);
        break;
    case ScanRequest::Type::SaveCache:
        break;
    }
}

void PluginCatalogScanner::HandleLoadedCache(const ScanResponse& response) {
    cache_ = response.loadedCache;
    if (cache_ == nullptr || cache_->empty()) return;
    // 照合を待たずに一覧へ出す。変わっていたものは走査の終わりに作り直す。
    prefilled_ = true;
    for (const std::pair<const std::string, PluginScanResult>& item : *cache_) {
        PluginScanResult result = item.second;
        result.generation = generation_;
        unmerged_.push_back(std::move(result));
    }
}

void PluginCatalogScanner::HandleHeaderResults(ScanResponse& response) {
    for (PluginScanResult& result : response.results) {
        if (result.reused) {
            ++reusedCount_;
        } else {
            changed_ = true;
            if (cache_ != nullptr && cache_->contains(result.folderUtf8)) ++updatedCount_;
        }
        scanned_.insert_or_assign(result.folderUtf8, result);
        // 先に入れた前回の結果と同じものは、取り込み直さない。
        if (!(result.reused && prefilled_)) unmerged_.push_back(std::move(result));
    }
}

void PluginCatalogScanner::FinishScan(PluginCatalog& catalog) {
    // 前回の結果にあったフォルダのうち、読み直したもの(更新)と見つからなかったもの(削除)は
    // 先に入れた一覧に古いまま残るので、作り直す。追加だけなら途中のMergeで入っている。
    const bool removed = cache_ != nullptr && reusedCount_ + updatedCount_ < cache_->size();
    const bool stale = changed_ || removed;
    if (prefilled_ && (updatedCount_ > 0 || removed)) {
        catalog.Reset();
        generation_ = catalog.Generation();
        for (const std::pair<const std::string, PluginScanResult>& item : scanned_) {
            PluginScanResult result = item.second;
            result.generation = generation_;
            unmerged_.push_back(std::move(result));
        }
    }
    if (stale || cache_ == nullptr) {
        // 出口の突き合わせ(outstanding_)には入れない。走査中の扱いにしないため。
        ScanRequest save;
        save.type = ScanRequest::Type::SaveCache;
        save.serial = nextSerial_++;
        save.rootsUtf8 = rootsUtf8_;
        save.cacheFile = cacheFile_;
        save.cache = std::make_shared<const PluginScanCache>(std::move(scanned_));
        worker_.Post(std::move(save), kPrioritySaveCache);
    }
    scanned_.clear();
    cache_.reset();
    prefilled_ = false;
}

void PluginCatalogScanner::Tick(PluginCatalog& catalog, const FrameBudget& budget) {
    // 予算の中で、Mergeを先にし、溜まりが無いときだけ出口を1件ずつ受け取る(持ち越しを膨らませない)。
    // 予算を超えていても、1フレームに最低1件は進める。
    bool progressed = false;
    while (!progressed || !budget.Exceeded()) {
        if (!unmerged_.empty()) {
            catalog.Merge(unmerged_.front());
            unmerged_.pop_front();
        } else {
            std::vector<ScanResponse> responses = worker_.Drain(1);
            if (responses.empty()) break;
            HandleResponse(responses.front());
        }
        progressed = true;
    }

    if (wasScanning_ && !Scanning()) {
        wasScanning_ = false;
        const std::size_t reused = reusedCount_;
        lastReusedCount_ = reused;
        FinishScan(catalog);
        const long long elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now() - startTime_)
                                        .count();
        spdlog::info("[catalog] {}件を{}msで走査しました(roots={}、前回の結果を使ったフォルダ={})",
                     catalog.Entries().size(), elapsedMs, rootCount_, reused);
    }
}

bool PluginCatalogScanner::Scanning() const {
    return !outstanding_.empty() || !unmerged_.empty();
}

} // namespace rs::app::plugin_browser
