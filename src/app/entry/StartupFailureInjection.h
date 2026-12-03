// StartupFailureInjection.h - 起動の失敗の通り道を確かめるための開発用の指定。
#pragma once

namespace rs::app {

enum class InjectedStartupFailure { None, Window, Gpu, Throw };

// 環境変数 RS_FAIL_STARTUP(window / gpu / throw)を読む。未設定・不明な値なら None。
// 指定があるときは、その旨を警告ログへ出す。
InjectedStartupFailure ReadInjectedStartupFailure();

} // namespace rs::app
