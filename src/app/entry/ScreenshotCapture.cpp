#include "ScreenshotCapture.h"
#include "../gpu/App.h"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>
#include <utility>

#include <spdlog/spdlog.h>

#include "ScreenshotFileName.h"
#include "../action/PhotoErrorText.h"
#include "../action/ToastQueue.h"
#include "../locale/Localization.h"
#include "../diagnostics/BackBufferCapturePng.h"
#include "../settings/SaveDirectoryCatalog.h"
#include "../../platform/text/Encoding.h"
#include "../../platform/file/ErrorCode.h"

namespace rs::app {

bool ScreenshotCapture::RequestIfTriggered(const rs::app::input::InputSource& input, App& app,
                                           bool otherCaptureRequested) {
    if (!input.Triggered(rs::app::input::InputAction::TakeScreenshot)) return false;
    if (otherCaptureRequested) return false;
    app.RequestBackBufferCapture(BackBufferCaptureStage::SceneOnly);
    pending_ = true;
    return true;
}

void ScreenshotCapture::SaveIfPending(App& app, ToastQueue* toasts, const Localization& localization,
                                     const UserSettingsData& settings) {
    if (!pending_) return;
    pending_ = false;

    std::vector<uint8_t> pixels;
    UINT width = 0, height = 0, rowPitch = 0;
    BackBufferCaptureResult capture;
    ErrorDetail failure;
    if (!app.TakeCapturedBackBuffer(pixels, width, height, rowPitch, &capture)) {
        spdlog::error("[screenshot] バックバッファを読み戻せませんでした");
        failure = PhotoReadbackErrorDetail(capture);
    } else {
        failure = ValidatePhotoReadback(width, height, rowPitch, pixels.size());
        if (failure.inspectionKey.empty()) failure = SaveScreenshotPng(pixels, width, height, rowPitch, settings).failure;
    }
    if (toasts == nullptr || (failure.operationKey.empty() && failure.inspectionKey.empty())) return;
    ToastPostOptions options;
    options.key = "screenshot.failed";
    options.detail = FormatErrorDetail(failure, localization);
    toasts->UpsertKeyed(ToastSeverity::Error, localization.Text("screenshot.save_failed"), std::move(options));
}

ScreenshotSaveResult SaveScreenshotPng(const std::vector<std::uint8_t>& pixels,
                                       std::uint32_t width, std::uint32_t height, std::uint32_t rowPitch,
                                       const UserSettingsData& settings) {
    const std::filesystem::path directory = ResolveSaveDirectory(settings, SaveDirectoryKind::Photo);
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        spdlog::error("[screenshot] 保存先フォルダを作れませんでした: {}", error.message());
        return {{}, "camera.photo.directory_failed",
            {"error.operation.screenshot_directory", rs::platform_text::WideToUtf8(directory.wstring()),
             rs::platform_file::HResultFromErrorCode(error), "category=" + std::string(error.category().name()), {}}};
    }

    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm localTime = {};
    localtime_s(&localTime, &now);
    const std::string fileName = ChooseScreenshotFileName(localTime, [&](const std::string& name) {
        std::error_code existsError;
        return std::filesystem::exists(directory / rs::platform_text::Utf8ToWide(name), existsError);
    });
    const std::string pathUtf8 =
        rs::platform_text::WideToUtf8((directory / rs::platform_text::Utf8ToWide(fileName)).wstring());

    const long code = SaveBackBufferPng(pathUtf8, pixels, width, height, rowPitch);
    if (code < 0) return {{}, "camera.photo.write_failed", PngWriteErrorDetail(pathUtf8, static_cast<std::uint32_t>(code))};
    return {pathUtf8, {}};
}

} // namespace rs::app
