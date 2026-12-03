//
// LogSetup.h - 起動時のログの書式・出力レベル・ファイル出力の設定
//
#pragma once

#include <string>

namespace rs::app {

// ログの書式と出力レベルを決め、RS_LOG_FILE があればファイルへも書く。
// レベルの優先順: --log-level(logLevel) > 環境変数 RS_LOG_LEVEL >
// RS_PROFILE_LOAD があれば debug > 既定 info。
// writeUserLog が true のときは、ユーザーのデータフォルダの logs\RailsimPlus.log にも常に書く(起動のたびに
// 前回の分を RailsimPlus.log.old へ回す)。人が使う通常の起動だけ true にし、検証・ヘッドレスの起動では false にする。
// ファイル出力のシンクを使うのはこのファイルだけにする。spdlog のライブラリ内で同じ関数が2か所で
// 実体化されていて、それを参照する .obj が変わるとリンカが増分リンクをやめるため、
// 影響の広いヘッダを読む .cpp からは参照しない。
void ConfigureLogging(const std::string& logLevel, bool writeUserLog);

} // namespace rs::app
