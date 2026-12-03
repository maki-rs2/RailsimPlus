//
// PluginCatalogScanner.h - プラグインルートを走査してカタログへ結果を流す(ワーカー1本)
//
// 受付は4種類で、
//   LoadCache:   前回の走査の結果をディスクから読む(最初に処理する)
//   ListKindDir: <ルート>/<種別フォルダ> 直下のフォルダ名を列挙する
//   ReadHeaders: フォルダ最大64件のヘッダを読む。前回とファイルの状態が同じなら前回の結果を使う
//   SaveCache:   走査の結果をディスクへ書く
// メインスレッドはTickで出口を受け取り、列挙の結果を次のReadHeadersへ分け、
// ヘッダの結果をカタログへMergeする。メインスレッド専用(ワーカーはカタログに触らない)。
// 前回の結果があれば、照合を待たずに先にカタログへ入れる。照合で変わったものか消えたものが
// 見つかったら、走査の終わりにカタログを作り直す(Mergeは同じフォルダの更新・削除を反映しないため)。
//
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../../platform/thread/WorkerThread.h"
#include "BrowserFrameBudget.h"
#include "BrowserKindCatalog.h"
#include "PluginCatalog.h"
#include "PluginCatalogDiskCache.h"

namespace rs::app::plugin_browser {

// 受付の1件。種類はtypeで区別する。
struct ScanRequest {
    enum class Type { LoadCache, ListKindDir, ReadHeaders, SaveCache };

    // ReadHeadersで調べるフォルダ1つ。
    struct Folder {
        std::string folderUtf8;   // 絶対パス
        std::string relativeKey;  // "<種別フォルダ>/<フォルダ名>"
    };

    Type type = Type::ListKindDir;
    std::uint64_t serial = 0;     // 受付ごとの連番(結果と突き合わせる)
    std::uint64_t generation = 0;
    std::size_t rootIndex = 0;
    std::string rootUtf8;         // ListKindDirで使う
    BrowserKind kind = BrowserKind::Rail;
    std::vector<Folder> folders;  // ReadHeadersで使う
    std::vector<std::string> rootsUtf8;           // LoadCache・SaveCacheで使う
    std::filesystem::path cacheFile;              // LoadCache・SaveCacheで使う(空なら読み書きしない)
    std::shared_ptr<const PluginScanCache> cache; // ReadHeaders: 前回の結果 / SaveCache: 書く内容
};

// 受付1件に対する結果。
struct ScanResponse {
    ScanRequest::Type type = ScanRequest::Type::ListKindDir;
    std::uint64_t serial = 0;
    std::vector<std::string> folderNames;      // ListKindDir: 見つかったサブフォルダ名
    std::vector<PluginScanResult> results;     // ReadHeaders: 1フォルダ1件
    std::shared_ptr<const PluginScanCache> loadedCache; // LoadCache: 読めなければnull
};

class PluginCatalogScanner {
public:
    PluginCatalogScanner();

    // 受付を捨てて走査をやり直す。priorityKindsに入る種別を先に走査する。
    // cacheFileは前回の結果を読み書きするファイル(空なら使わない)。
    // readCacheがfalseなら前回の結果を読まずに全部読み直し、終わったら書き直す(再走査ボタン用)。
    void Start(const std::vector<std::string>& rootsUtf8, std::uint64_t generation,
               const std::vector<BrowserKind>& priorityKinds, const std::filesystem::path& cacheFile,
               bool readCache = true);

    // 直前に終わった走査で、前回の結果をそのまま使ったフォルダ数。
    std::size_t LastReusedCount() const { return lastReusedCount_; }

    // 優先する種別を付け直す。まだ始めていない受付は並べ直される。
    void SetPriorityKinds(const std::vector<BrowserKind>& priorityKinds);

    // 出口を受け取り、列挙の結果は次の受付へ分け、ヘッダの結果はcatalogへMergeする。
    // budgetの時間内で続ける(超えても最低1件は進める)。
    void Tick(PluginCatalog& catalog, const FrameBudget& budget);

    // 未処理・処理中・未マージの結果のどれかがあればtrue。
    bool Scanning() const;

private:
    int PriorityOf(const ScanRequest& request) const;
    void Post(ScanRequest request);
    void HandleLoadedCache(const ScanResponse& response);
    void HandleHeaderResults(ScanResponse& response);
    // 走査が終わったときに1回呼ぶ。必要ならカタログを作り直し、ディスクへ書く受付を出す。
    void FinishScan(PluginCatalog& catalog);
    void HandleResponse(ScanResponse& response);
    void HandleListResponse(const ScanRequest& request, const ScanResponse& response);

    // 出口を受け取る前の受付の写し(serial -> 受付)。優先度の付け直しと、結果の突き合わせに使う。
    std::map<std::uint64_t, ScanRequest> outstanding_;
    std::deque<PluginScanResult> unmerged_; // 受け取ったが、まだMergeしていない結果
    std::vector<BrowserKind> priorityKinds_;
    std::uint64_t generation_ = 0;
    std::uint64_t nextSerial_ = 1;
    std::size_t rootCount_ = 0;
    std::vector<std::string> rootsUtf8_;
    std::shared_ptr<const PluginScanCache> cache_; // 前回の結果(LoadCacheの結果が届くまでnull)
    PluginScanCache scanned_;                       // 今回の走査の全結果(ディスクへ書く内容)
    bool prefilled_ = false;                        // 前回の結果を先にカタログへ入れた
    bool changed_ = false;                          // 前回と違う結果(更新・追加)があった
    std::size_t reusedCount_ = 0;                   // 前回の結果をそのまま使ったフォルダ数
    std::size_t updatedCount_ = 0;                  // 前回の結果にあったが読み直したフォルダ数
    std::size_t lastReusedCount_ = 0;
    std::filesystem::path cacheFile_;
    bool wasScanning_ = false;
    std::chrono::steady_clock::time_point startTime_;

    // ワーカーは受付だけで動き、他のメンバに触らない。最後に置いて、最初に止める。
    rs::platform_thread::WorkerThread<ScanRequest, ScanResponse> worker_;
};

} // namespace rs::app::plugin_browser
