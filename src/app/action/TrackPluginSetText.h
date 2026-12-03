//
// TrackPluginSetText.h - 敷設プラグインセット操作の失敗を、画面に出す文へ直す
//
// TrackPluginSetActionの結果(TrackPluginSetResult)を表示側の言語で解決する。
//
#pragma once

#include <string>

#include "TrackPluginSetAction.h"

namespace rs::app {
class Localization;

// 成功なら空文字を返す。
std::string TrackPluginSetErrorText(const TrackPluginSetResult& result, const Localization& localization);

} // namespace rs::app
