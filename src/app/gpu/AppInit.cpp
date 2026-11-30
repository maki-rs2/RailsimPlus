//
// AppInit.cpp - AppInit の実装(main.cppから分離)
//
#include "AppInit.h"

#include <chrono>

#include <spdlog/spdlog.h>

#include "App.h"

namespace rs::app {

bool InitGraphics(App& app, HWND hwnd, UINT width, UINT height,
                  bool viewerBackground) {
    // 起動フェーズ別の所要時間(グラフィックスの内訳)。
    using InitClock = std::chrono::steady_clock;
    auto sinceMs = [](InitClock::time_point t) {
        return std::chrono::duration<double, std::milli>(InitClock::now() - t).count();
    };

    const InitClock::time_point tDevice0 = InitClock::now();
    if (!app.Init(hwnd, width, height, viewerBackground)) {
        spdlog::error("[d3d12] D3D12の初期化に失敗しました");
        return false;
    }
    const double deviceMs = sinceMs(tDevice0);
    spdlog::info("[d3d12] D3D12を初期化しました({}x{})", width, height);

    spdlog::info("[startup] gfx内訳: device+pso={:.0f}ms", deviceMs);
    return true;
}

void ShutdownGraphics(App& app) {
    app.Shutdown();
}

} // namespace rs::app
