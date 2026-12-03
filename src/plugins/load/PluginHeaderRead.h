//
// PluginHeaderRead.h - プラグイン一覧用のヘッダと定義の特徴を読む
//
// ブラウザの一覧づくり用。モデルやテクスチャの本体は読まず、定義全体から
// ヘッダ・絞り込みに使う値と、補完画像のパスを集める。
// PluginDefinitionCacheは通さない(全件走査でキャッシュを押し出さないため)。
// グローバルな状態を書かないので、ワーカースレッドから呼んでよい。
//
#pragma once

#include <cstdint>
#include <string>
#include "../schema/PluginHeader.h"
#include "PluginCatalogFacts.h"


namespace rs::legacy_plugin {

struct PluginHeaderReadResult {
    bool ok = false;           // 定義ファイルを読めて、PluginHeaderがあった
    bool noDefinition = false; // *2.txt / *2k.txt が無い(共有リソースのフォルダなど)
    rs::legacy_pi::PluginHeader header;
    std::string definitionPathUtf8; // 読込対象の定義ファイルのパス。候補が無ければ空
    std::string iconPathUtf8;  // IconTextureを定義ファイルのフォルダ基準で絶対パスにしたもの。ファイルが無ければ空
    bool hasSignal = false;    // 種別がStationで、station.jsonにsignalキーがある
    PluginCatalogFacts facts;
};

PluginHeaderReadResult ReadPluginHeader(const std::wstring& folder);

// ReadPluginHeaderの結果を左右するファイルの状態。前回と同じなら、ヘッダを読み直さずに
// 前回の結果を使ってよい。定義ファイルの選び直し・station.jsonの追加や変更・アイコンの
// 追加や削除のどれでも値が変わる。
struct PluginHeaderStamp {
    std::string definitionPathUtf8;      // 選ばれる定義ファイル(無ければ空)
    std::int64_t definitionWriteTime = 0;
    std::uint64_t definitionSize = 0;
    std::int64_t sidecarWriteTime = -1;  // station.json(無ければ-1)
    std::uint64_t sidecarSize = 0;
    bool iconFound = false;              // iconTextureが定義ファイル基準で見つかる
    std::int64_t trainSidecarWriteTime = -1;
    std::uint64_t trainSidecarSize = 0;
    std::vector<std::string> pairedTextures;
    std::vector<std::string> modelFolderStamps; // モデルのフォルダと直下のサブフォルダの更新時刻

    bool operator==(const PluginHeaderStamp&) const = default;
};

// folderの今の状態を調べる。iconTextureは前回読んだヘッダのIconTexture(無ければ空)。
// 定義ファイルの探索はReadPluginHeaderと同じ規則で行う。
PluginHeaderStamp ReadPluginHeaderStamp(const std::wstring& folder, const std::string& iconTexture);
// ReadPluginHeaderを呼んだ直後の状態。選ばれた定義ファイルはreadに入っているので、探し直さない。
PluginHeaderStamp ReadPluginHeaderStamp(const std::wstring& folder, const PluginHeaderReadResult& read);
PluginHeaderStamp ReadPluginCatalogStamp(const std::wstring& folder, const PluginHeaderReadResult& read);
PluginHeaderReadResult ReadPluginHeader(const std::wstring& folder, const std::wstring& definitionFileName);

// 定義ファイルの本文(UTF-8)のうち、最上位のPluginHeaderブロックの閉じ括弧の直後までの
// 長さを返す。文字列(\"のエスケープを含む)とコメント(//、/* */)の中の括弧や語は数えない。
// 見つからなければstd::string::nposを返す(呼び出し側は全体を解析する)。
std::size_t FindPluginHeaderEnd(const std::string& utf8);

} // namespace rs::legacy_plugin
