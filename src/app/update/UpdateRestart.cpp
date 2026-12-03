#include "UpdateRestart.h"

#include <spdlog/spdlog.h>
#include <magic_enum/magic_enum.hpp>
#include <iterator>

#include "../../platform/file/FileRead.h"
#include "../../platform/text/Encoding.h"
#include "../../platform/file/ErrorCode.h"
#include "../workspace/CatalogCheck.h"

namespace rs::app {
namespace {
namespace fs = std::filesystem;

// staging の通常ファイルを、相対パス(UTF-8、`/` 区切り)で列挙する。
std::vector<std::string> ListStagedFiles(const fs::path& stagingDirectory) {
    std::vector<std::string> files;
    std::error_code error;
    for (fs::recursive_directory_iterator it(stagingDirectory, error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error)) continue;
        files.push_back(rs::platform_text::WideToUtf8(it->path().lexically_relative(stagingDirectory).generic_wstring()));
    }
    return files;
}

} // namespace

UpdateResult ApplyStagedUpdate(const UpdateRestartRequest& request, const UpdateApplyOptions& options) {
    const fs::path installDirectory = request.executablePath.parent_path();
    UpdateApplyRequest apply;
    apply.installDirectory = installDirectory;
    apply.stagingDirectory = request.stagingDirectory;
    apply.fromVersion = request.fromVersion;
    apply.toVersion = request.toVersion;
    apply.plan = BuildUpdatePlan(
        ListStagedFiles(request.stagingDirectory),
        rs::platform_file::ReadFileText(installDirectory / fs::path(rs::platform_text::Utf8ToWide(std::string(kInstalledFilesName))))
            .value_or(std::string{}),
        [&](const std::string& relativePath) {
            std::error_code error;
            return fs::exists(installDirectory / fs::path(rs::platform_text::Utf8ToWide(relativePath)), error);
        });

    ErrorDetail error;
    const UpdateApplyStatus status = ApplyUpdate(apply, options, error);
    if (status != UpdateApplyStatus::Applied) {
        spdlog::error("[update] 更新を適用できませんでした: {} ({})", error.target,
                      rs::platform_file::FormatHResult(error.code));
    }
    struct StatusRow { UpdateApplyStatus status; UpdateResultKind kind; };
    constexpr StatusRow kStatuses[] = {
        {UpdateApplyStatus::Applied, UpdateResultKind::Succeeded},
        {UpdateApplyStatus::InsufficientSpace, UpdateResultKind::ApplyFailed},
        {UpdateApplyStatus::Failed, UpdateResultKind::ApplyFailed},
        {UpdateApplyStatus::RollbackIncomplete, UpdateResultKind::RollbackFailed}};
    static_assert(std::size(kStatuses) == magic_enum::enum_count<UpdateApplyStatus>());
    static_assert(workspace::IsCatalogInEnumOrder(kStatuses, &StatusRow::status));
    return {kStatuses[workspace::EnumIndex(status)].kind, std::move(error)};
}

UpdateResult RelaunchUpdatedExecutable(const UpdateRestartRequest& request, const UpdateApplyOptions& options) {
    const fs::path installDirectory = request.executablePath.parent_path();
    ErrorDetail launchError;
    if (LaunchExecutable(request.executablePath, installDirectory, options, launchError)) return {};

    // 新しい実行ファイルを起動できなかった(ウイルス対策ソフトに隔離された場合など)。その場で戻す。
    spdlog::error("[update] 更新後の実行ファイルを起動できなかったため、元に戻します");
    const UpdateMarkerRead read = ReadUpdateMarker(UpdateMarkerPath(installDirectory));
    ErrorDetail rollbackError = read.detail;
    if (read.status == UpdateMarkerReadStatus::Ok && RollbackUpdate(installDirectory, read.marker, options, rollbackError)) {
        ErrorDetail restoredLaunchError;
        if (!LaunchExecutable(request.executablePath, installDirectory, options, restoredLaunchError)) {
            spdlog::error("[update] 元に戻した実行ファイルを起動できませんでした");
            return {UpdateResultKind::RollbackFailed, std::move(restoredLaunchError)};
        }
        return {UpdateResultKind::RelaunchRolledBack, std::move(launchError)};
    } else {
        spdlog::error("[update] 起動失敗後の巻き戻しが完了しませんでした");
    }
    return {UpdateResultKind::RollbackFailed, std::move(rollbackError)};
}


} // namespace rs::app
