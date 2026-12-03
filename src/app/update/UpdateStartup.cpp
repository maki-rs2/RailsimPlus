#include "UpdateStartup.h"

#include <spdlog/spdlog.h>
#include "../../platform/file/ErrorCode.h"


namespace rs::app {
namespace {
namespace fs = std::filesystem;

bool LaunchOrLog(const fs::path& executable, const fs::path& workingDirectory, const UpdateApplyOptions& options,
                 ErrorDetail& outError) {
    const bool launched = LaunchExecutable(executable, workingDirectory, options, outError);
    if (!launched) spdlog::error("[update] 元に戻した実行ファイルを起動できませんでした");
    return launched;
}

bool RemoveMarker(const fs::path& markerPath) {
    std::error_code error;
    fs::remove(markerPath, error);
    if (error) spdlog::warn("[update] 更新マーカーの削除に失敗しました: {}", error.message());
    return !error;
}

bool RollbackStartupUpdate(const fs::path& executablePath, const UpdateMarker& marker,
                           const UpdateApplyOptions& options, ErrorDetail& outError) {
    const fs::path installDirectory = executablePath.parent_path();
    spdlog::warn("[update] 前回の更新が起動を完了しなかったため、{}へ戻します", marker.fromVersion);
    // 戻しきれていないのに起動し直すと、新しい版がまた戻す処理を始めて、起動を繰り返してしまう。
    if (!RollbackUpdate(installDirectory, marker, options, outError)) {
        spdlog::error("[update] 巻き戻しが完了しなかったため、再起動を取りやめます");
        return false;
    }
    return true;
}
} // namespace

StartupMarkerOutcome RunStartupMarkerCheck(const fs::path& executablePath, std::string_view currentVersion,
                                           const UpdateApplyOptions& options) {
    const fs::path installDirectory = executablePath.parent_path();
    const fs::path markerPath = UpdateMarkerPath(installDirectory);
    UpdateMarkerRead read = ReadUpdateMarker(markerPath);
    StartupMarkerOutcome outcome;
    switch (DecideStartupAction(read, currentVersion)) {
    case StartupAction::None:
        break;
    case StartupAction::CorruptMarker: {
        // ほかのファイルには触らず、マーカーだけ脇へ寄せて、そのまま起動する。
        std::error_code error;
        fs::path corruptPath = markerPath;
        corruptPath += L".corrupt";
        fs::rename(markerPath, corruptPath, error);
        spdlog::warn("[update] 更新マーカーが壊れているため、別の場所へ移しました({})", error ? error.message() : "ok");
        break;
    }
    case StartupAction::RollbackAndRelaunch:
        outcome.exitProcess = true;
        if (!RollbackStartupUpdate(executablePath, read.marker, options, outcome.result.detail)) {
            outcome.result.kind = UpdateResultKind::StartupRollbackFailed;
        } else if (!LaunchOrLog(executablePath, installDirectory, options, outcome.result.detail)) {
            outcome.result.kind = UpdateResultKind::StartupRelaunchFailed;
        }
        return outcome;
    case StartupAction::NotifyRolledBack:
        // 戻したあとの掃除はここで1回だけやってみる。消せなくても害はない。
        CleanupUpdateFiles(installDirectory, read.marker.plan);
        RemoveMarker(markerPath);
        outcome.rolledBackNotice = true;
        break;
    case StartupAction::DiscardStaleMarker:
        // 手で差し替えられた。トーストは出さない。
        CleanupUpdateFiles(installDirectory, read.marker.plan);
        RemoveMarker(markerPath);
        break;
    case StartupAction::ConfirmPendingStart: {
        // 最初のフレームまで届いたら ConfirmUpdateSucceeded が消す。届かなければ、次の起動で戻す。
        read.marker.attempts = 1;
        ErrorDetail error;
        if (!WriteUpdateMarker(markerPath, read.marker, error)) {
            spdlog::warn("[update] 起動の試行を記録できませんでした: {} ({})", error.target,
                         rs::platform_file::FormatHResult(error.code));
        }
        break;
    }
    }
    return outcome;
}

std::optional<UpdateSuccess> ConfirmUpdateSucceeded(const fs::path& installDirectory) {
    const fs::path markerPath = UpdateMarkerPath(installDirectory);
    const UpdateMarkerRead read = ReadUpdateMarker(markerPath);
    if (read.status != UpdateMarkerReadStatus::Ok || read.marker.state != UpdateMarkerState::Pending) return std::nullopt;
    // 先にマーカーを消す。ここで落ちても `.bak` が残るだけで、次の起動が成功を戻してしまうことは無い。
    if (!RemoveMarker(markerPath)) return std::nullopt;
    if (!CleanupUpdateFiles(installDirectory, read.marker.plan)) {
        spdlog::warn("[update] 一部のバックアップファイルを削除できませんでした");
    }
    return UpdateSuccess{read.marker.fromVersion, read.marker.toVersion};
}

void ConfirmUpdateOnFirstFrame(UpdateSessionState& session, bool unattendedRun) {
    if (session.firstFrameHandled) return;
    session.firstFrameHandled = true;
    if (unattendedRun || session.executablePath.empty()) return;
    session.succeeded = ConfirmUpdateSucceeded(session.executablePath.parent_path());
}

} // namespace rs::app
