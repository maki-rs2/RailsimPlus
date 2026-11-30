//
// AppInit.h - D3D12デバイスと描画パイプラインの初期化・解放
//
// main.cppのフレームループ本体から、起動時1回だけの初期化/終了処理を分離する。
//
#pragma once

#include <windows.h>

namespace rs::app {

class App;

// D3D12デバイス・スワップチェーン・描画パイプラインを初期化する。
// viewerBackground はプラグインビューアーモードの背景色にするか(App::Init へそのまま渡す)。
// 失敗時はfalseを返す(ログはこの関数内で出す)。
bool InitGraphics(App& app, HWND hwnd, UINT width, UINT height,
                  bool viewerBackground = false);

// グラフィックス資源を解放する。
void ShutdownGraphics(App& app);

} // namespace rs::app
