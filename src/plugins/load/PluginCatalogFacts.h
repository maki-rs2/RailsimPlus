#pragma once

#include <string>
#include <vector>

namespace rs::legacy_plugin {

// 全件走査で求め、表示中はファイルを調べずに使う定義の特徴。
struct PluginCatalogFacts {
    int gaugeMm = 0;
    int spanningTracks = 0;
    int supportedTracks = 0;
    bool stoppable = false;
    bool sound = false;
    bool cabin = false;
    bool pbr = false;
    bool sidecar = false;
    // 補完画像がまだ無いベースも残し、次回の走査で追加・削除を調べる。
    std::vector<std::string> pairedTextureBases;
    // 定義に書かれたモデルの置き場(重複なし)。補完画像の組の有無と更新時刻の照合に使う。
    std::vector<std::string> modelFolders;
    bool operator==(const PluginCatalogFacts&) const = default;
};

} // namespace rs::legacy_plugin
