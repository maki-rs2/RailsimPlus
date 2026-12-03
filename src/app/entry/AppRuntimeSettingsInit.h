//
// AppRuntimeSettingsInit.h - 起動時に言語・ユーザー設定・自動復元の初期状態を読み込む。
//
#pragma once

namespace rs::app {

struct AppRuntimeState;
struct RenderSettingsRefs;
struct UserSettingsData;
class Localization;

void InitLocalization(Localization& localization);
UserSettingsData LoadStartupUserSettings();

// 以下の3つは、この順に呼ぶ(設定の読み込みは文言データの言語切り替えを使う)。
// 文言データを埋め込みJSONから読む。
void InitLocalization(AppRuntimeState& state);
// ユーザー設定を読んで、言語とキーバインドへ反映し、起動時の描画設定を控える。
void LoadUserSettings(AppRuntimeState& state, const RenderSettingsRefs& renderSettings);
// 自動復元の予定・クラッシュマーカー・復元候補を用意する(設定の読み込みの後)。
void InitAutoRecovery(AppRuntimeState& state);

// 音の出力先と音量をユーザー設定から反映して、音の基盤とUIの効果音を初期化する。
void InitAudio(AppRuntimeState& state);

// 保存済みのウィンドウの設定(全画面表示)を、ウィンドウを見せる前に反映する。切り替えるUIが無い起動と、
// 解像度を固定したい検証用の起動では反映しない。
void ApplySavedWindowSettings(AppRuntimeState& state);

} // namespace rs::app
