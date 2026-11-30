//
// UpdateRestart.h - 終了後の差し替えと、新しい実行ファイルの起動。Windows専用。
//
#pragma once

#include <filesystem>
#include <string>

#include "UpdateApplier.h"

namespace rs::app {

struct UpdateRestartRequest {
    std::filesystem::path executablePath; // main の最初に取ったパス
    std::filesystem::path stagingDirectory;
    std::string fromVersion;
    std::string toVersion;
};

// ShutdownAppRuntime の後に、staging から計画を作って差し替える。失敗したときは偽を返す。
bool ApplyStagedUpdate(const UpdateRestartRequest& request, const UpdateApplyOptions& options = {});
// 差し替え成功後に呼ぶ。新版を起動できれば真、起動失敗時は巻き戻して旧版を起動し偽を返す。
bool RelaunchUpdatedExecutable(const UpdateRestartRequest& request, const UpdateApplyOptions& options = {});

} // namespace rs::app
