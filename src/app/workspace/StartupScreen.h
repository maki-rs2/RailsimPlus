//
// StartupScreen.h - 起動時に開く画面の名前(--screen)と、WorkspaceShellへの適用
//
// 画面の名前は、鑑賞・環境画面・カメラ画面を表(StartupScreenNames)で、作業モードをWorkModeの列挙名で受ける。
// 新しい画面や作業モードを足したときは、列挙名(作業モード)か表(画面)を直す。
//
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "WorkspaceShell.h"

namespace rs::app::workspace {

struct StartupScreen {
    Screen screen = Screen::Spectate;
    WorkMode mode = WorkMode::Rail; // screenがWorkのときだけ意味を持つ
};

// 名前から画面を引く(大文字小文字は問わない)。知らない名前はnullopt。
std::optional<StartupScreen> ParseStartupScreen(std::string_view name);

// 指定できる名前を「,」区切りで返す(エラーメッセージ用)。
std::string StartupScreenNameList();

} // namespace rs::app::workspace
