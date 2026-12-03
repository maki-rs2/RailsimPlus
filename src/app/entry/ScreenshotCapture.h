//
// ScreenshotCapture.h - F12の3Dだけ(UIなし)スクリーンショット
//
// 描画前にRequestIfTriggeredでキー入力を見て読み戻しを要求し、描画後にSaveIfPendingで
// 設定の写真の保存先へPNG保存する。撮る時点はトーンマップ後・UI描画前
// (GpuContext::RecordSceneOnlyCaptureIfRequested)。フォトモードとは別の簡易機能。
//
#pragma once

#include "../input/InputSource.h"
#include <cstdint>
#include <string>
#include <vector>
#include "../action/ErrorDetail.h"

namespace rs::app {

class App;
class Localization;
class ToastQueue;
struct UserSettingsData;

struct ScreenshotSaveResult {
    std::string pathUtf8;
    std::string errorKey;
    ErrorDetail failure;
};
ScreenshotSaveResult SaveScreenshotPng(const std::vector<std::uint8_t>& pixels,
                                       std::uint32_t width, std::uint32_t height, std::uint32_t rowPitch,
                                       const UserSettingsData& settings);

class ScreenshotCapture {
public:
    // F12が押されたフレームなら3Dだけの読み戻しを要求して撮影待ちにする。
    // otherCaptureRequested=--capture-png/スモークが同じフレームで読み戻しを要求済みのときは、
    // 衝突を避けてこのフレームは見送る(キーは押した瞬間しか見ないので撮影されない)。
    // 要求したらtrue(撮影音を鳴らす側が使う)。
    bool RequestIfTriggered(const rs::app::input::InputSource& input, App& app,
                            bool otherCaptureRequested);

    void SaveIfPending(App& app, ToastQueue* toasts, const Localization& localization, const UserSettingsData& settings);

private:
    bool pending_ = false;
};

} // namespace rs::app
