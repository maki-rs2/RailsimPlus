#include "LayoutResultReporter.h"
#include "../action/LayoutActionErrorText.h"

#include <format>
#include <string>
#include <vector>
#include <utility>

#include <spdlog/spdlog.h>

#include "AppRuntime.h"
#include "LayoutDocumentController.h"
#include "../action/LayoutPersistenceAction.h"
#include "../action/ToastQueue.h"
#include "../action/LayoutWarningViewModel.h"
#include "../rmlui/RmlUiIntegration.h"
#include "../rmlui/RmlUiWorkspaceView.h"
#include "../locale/Localization.h"

namespace rs::app {
namespace {

void LogResult(const LayoutActionResult& result, const std::string& errorMessage) {
    for (const rs::core::LayoutWarning& warning : result.warnings) {
        spdlog::warn("[layout] {}: {}", warning.summary, warning.detail);
    }
    if (result.Ok()) return;
    // ヘッドレス実行でも読めるようログへ流す。
    spdlog::error("[layout] 読込に失敗しました: {}({})", errorMessage, result.diagnostic);
}

void PostWarningToast(AppRuntimeState& state, const LayoutActionResult& result) {
    rmlui::RmlUiWorkspaceView* const workspace = state.rmlUiIntegration.WorkspaceView();
    if (workspace == nullptr) return;
    rmlui::RmlUiLoadProblemsView& problems = workspace->LoadProblems();
    problems.SetWarnings(result.warnings);
    // 不足プラグイン・個別の警告・「ほか」を合わせて最大4件。前の読込の通知を次の結果へ持ち越さない。
    constexpr std::size_t kWarningToastSlots = 4;
    for (std::size_t index = 0; index < kWarningToastSlots; ++index)
        workspace->Toasts().DismissKey("layout.warning." + std::to_string(index));
    std::size_t index = 0;
    const std::size_t missingPluginCount = problems.CollectMissingCount();
    for (const LayoutWarningToast& toast :
         BuildLayoutWarningToasts(result.warnings, missingPluginCount, state.localization)) {
        ToastPostOptions options;
        options.key = "layout.warning." + std::to_string(index++);
        workspace->Toasts().PostWithOptions(ToastSeverity::Warning, toast.text, std::move(options));
    }
}

void PostOperationWarnings(AppRuntimeState& state) {
    rmlui::RmlUiWorkspaceView* const workspace = state.rmlUiIntegration.WorkspaceView();
    if (workspace == nullptr) return;
    std::vector<LayoutOperationWarning> warnings = state.LayoutAction().TakeOperationWarnings();
    if (const std::optional<EnvLoadFailure> failure = state.activeEnv.TakeLoadFailure()) {
        warnings.push_back({"environment.load_failed", {{}, {}, 0,
            "path=" + failure->definitionPathUtf8 + ", " + failure->diagnostic, "error.detail.env_load"}});
    }
    for (const LayoutOperationWarning& warning : warnings) {
        ToastPostOptions options;
        options.key = warning.messageKey;
        options.detail = FormatErrorDetail(warning.detail, state.localization);
        workspace->Toasts().UpsertKeyed(ToastSeverity::Warning, state.localization.Text(warning.messageKey),
                                      std::move(options));
    }
}

}  // namespace

void ReportFinishedLayoutResults(AppRuntimeState& state, LayoutDocumentController* controller) {
    PostOperationWarnings(state);
    for (const FinishedLayoutResult& finished : state.LayoutAction().TakeFinishedResults()) {
        const LayoutActionResult& result = finished.result;
        const std::string errorMessage = result.Ok() ? std::string{} : LayoutActionErrorMessage(result, state.localization);
        LogResult(result, errorMessage);
        PostWarningToast(state, result);
        if (controller != nullptr) controller->OnLayoutFinished(finished, state.localization);
        // 起動時に指定したレイアウトの結果は、最初に終えた1件。呼び出し側のスクリプトが気づけるよう
        // 失敗を終了コードへ残す。
        if (state.startupLayoutPending) {
            state.startupLayoutPending = false;
            state.startupLayoutFailed = !result.Ok();
        }
    }
}

// 起動時の--openlayout指定を処理する。診断系CLIは完全同期、通常起動は予約経路に乗せる。
void OpenStartupLayout(AppRuntimeState& state, bool diagnosticsNeedPreloadedContent) {
    state.startupLayoutPending = true;
    if (diagnosticsNeedPreloadedContent) {
        // 診断系CLI(--capture-png等)はフレーム0時点で読込済みであることが前提のため、
        // 予約経由にせず完全同期で読み込む。結果の通知は予約経路と同じ受け口で行う。
        state.LayoutAction().LoadLayout(state.cli.openLayoutPath);
        ReportFinishedLayoutResults(state, nullptr);
    } else {
        // 通常起動: ボタン経由の読込と同じ予約経路に乗せる(経路を分けない)。
        // 実行はRunFrameLoop側のTickPendingLayoutLoadが1フレーム目以降に行う。
        state.LayoutAction().RequestLoadLayout(state.cli.openLayoutPath);
    }
}

} // namespace rs::app
