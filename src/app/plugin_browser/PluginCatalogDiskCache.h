//
// PluginCatalogDiskCache.h - 走査で読んだヘッダを、次の起動のためにディスクへ残す
//
// 1ファイル(JSON)に、走査した全フォルダの結果(読めなかったもの・定義が無いものも含む)と、
// 読んだときのファイルの状態(PluginHeaderStamp)を書く。次の走査は状態が同じフォルダの
// ヘッダを読み直さずに済む。プラグインのルートの並びか形式の版が違えば、全体を捨てる。
// 読み書きはワーカースレッドから呼んでよい(グローバルな状態を書かない)。
//
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "PluginScanResult.h"

namespace rs::app::plugin_browser {

// フォルダの絶対パス(folderUtf8) -> 前回の走査の結果。generationは使わない。
using PluginScanCache = std::unordered_map<std::string, PluginScanResult>;

// 文字列との相互変換。rootsUtf8が書いたときと違う、版が違う、壊れている場合はnulloptを返す。
std::string EncodePluginScanCache(const std::vector<std::string>& rootsUtf8, const PluginScanCache& cache);
std::optional<PluginScanCache> DecodePluginScanCache(std::string_view text,
                                                     const std::vector<std::string>& rootsUtf8);

// 既定の置き場所(%LOCALAPPDATA%\RailsimPlus の下)。環境変数で切ってあれば空のパスを返す。
std::filesystem::path DefaultPluginScanCachePath();

// pathから読む。無い・合わないときはnullを返す。
std::shared_ptr<const PluginScanCache> LoadPluginScanCache(const std::filesystem::path& path,
                                                           const std::vector<std::string>& rootsUtf8);
// pathへ書く。失敗は警告のログだけ出す。
void SavePluginScanCache(const std::filesystem::path& path, const std::vector<std::string>& rootsUtf8,
                         const PluginScanCache& cache);

} // namespace rs::app::plugin_browser
