//
// PluginScanResult.h - 走査のワーカーが1フォルダを調べた結果
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "../../plugins/load/PluginHeaderRead.h"
#include "BrowserKindCatalog.h"

namespace rs::app::plugin_browser {

// ワーカーが1フォルダを調べた結果。
struct PluginScanResult {
    std::uint64_t generation = 0;
    std::size_t rootIndex = 0;
    BrowserKind kind = BrowserKind::Rail;
    std::string relativeKey;
    std::string folderUtf8;
    rs::legacy_plugin::PluginHeaderReadResult header;
    rs::legacy_plugin::PluginHeaderStamp stamp; // headerを読んだときのファイルの状態
    bool reused = false;                        // ディスクのキャッシュの結果をそのまま使った
};

} // namespace rs::app::plugin_browser
