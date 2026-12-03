#include "AppRuntimeSettingsInit.h"

#include <windows.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <spdlog/spdlog.h>

#include "AppRuntime.h"
#include "EmbeddedLocaleStrings.h"
#include "../input/InputBindingOverrides.h"
#include "../../world/alignment/PointName.h"

namespace rs::app {

void ApplySavedWindowSettings(AppRuntimeState& state) {
    if (state.cli.rmluiWorkspace && !state.viewerMode && !IsUnattendedRun(state.cli)) {
        state.mainWindow.SetFullscreen(state.userSettings.fullscreen);
    }
}

void InitLocalization(Localization& localization) {
    std::vector<std::string> localizationDiagnostics;
    localization = Localization::FromJson(
        std::string_view(reinterpret_cast<const char*>(rs::embedded::kLocaleStringsJson),
                         rs::embedded::kLocaleStringsJsonSize),
        localizationDiagnostics);
    for (const std::string& diagnostic : localizationDiagnostics) {
        spdlog::warn("[locale] {}", diagnostic);
    }
}

void InitLocalization(AppRuntimeState& state) {
    InitLocalization(state.localization);
    state.pluginSelector.AttachLocalization(state.localization);
    // 分岐の既定名は、振るときの表示言語で付ける(名前はレイアウトのデータとして残る)。
    const Localization* localization = &state.localization;
    rs::world::SetDefaultPointNamePattern([localization] { return localization->Text("point.default_name"); });
}

UserSettingsData LoadStartupUserSettings() {
    const std::filesystem::path settingsPath = UserSettings::DefaultPath();
    std::error_code settingsExistsError;
    const bool settingsExists = std::filesystem::exists(settingsPath, settingsExistsError);
    UserSettingsData settings = UserSettings::Load(settingsPath);
    if (!settingsExists && !settingsExistsError &&
        PRIMARYLANGID(::GetUserDefaultUILanguage()) == LANG_JAPANESE) {
        settings.language = Language::Japanese;
    }
    return settings;
}

void LoadUserSettings(AppRuntimeState& state, const RenderSettingsRefs& renderSettings) {
    state.userSettings = LoadStartupUserSettings();
    // CLI の指定は表示だけに使い、userSettings へ入れない(入れると次の保存で設定ファイルに残る)。
    state.localization.SetLanguage(state.cli.language.value_or(state.userSettings.language));
    state.input.SetBindings(input::BuildInputBindings(state.userSettings.keyBindings));
    state.startupRenderSettings = RenderSettingsAction(renderSettings).ViewModel();
}

void InitAutoRecovery(AppRuntimeState& state) {
    state.autoRecoverySchedule.enabled = state.userSettings.autoRecoverEnabled;
    state.autoRecoverySchedule.intervalSeconds = state.userSettings.autoRecoverIntervalMinutes * 60;
    // 起動直後を最後の試行時刻とみなす(既定の0のままだと最初の編集で即座に書き出してしまう)。
    state.autoRecoverySchedule.lastAttemptSeconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    state.autoRecoveryRoot = DefaultAutoRecoveryRoot();
    state.previousRunCrashed = HasCrashMarker(state.autoRecoveryRoot);
    state.autoRecoveryCandidates = FindAutoRecoveryCandidates(state.autoRecoveryRoot);
    spdlog::info("[autorecover] previousCrash={} candidates={}", state.previousRunCrashed,
                 state.autoRecoveryCandidates.size());
    // 復元の画面はワークスペースの通常の起動でだけ出す。それ以外の起動がマーカーを消すと、次の通常の起動で
    // 画面が出なくなるので、マーカーには触らない。
    state.tracksCrashMarker = state.cli.rmluiWorkspace && !state.viewerMode && !IsUnattendedRun(state.cli);
    if (!state.tracksCrashMarker) return;
    state.recoveryChoicePending = state.previousRunCrashed && !state.autoRecoveryCandidates.empty();
    if (!WriteCrashMarker(state.autoRecoveryRoot)) spdlog::warn("[autorecover] クラッシュマーカーの書き込みに失敗しました");
}

void InitAudio(AppRuntimeState& state) {
    state.audioEngine.SetOutputDeviceName(state.userSettings.audioOutputDeviceName);
    state.audioEngine.SetUserMasterVolume(state.userSettings.audioMasterVolume);
    state.audioEngine.SetUserTrainVolume(state.userSettings.audioTrainVolume);
    state.audioEngine.SetUserEnvironmentVolume(state.userSettings.audioEnvironmentVolume);
    state.audioEngine.SetUserEffectsVolume(state.userSettings.audioEffectsVolume);
    if (!state.audioEngine.Init()) spdlog::warn("[audio] サウンドを初期化できませんでした");
    state.uiSound.Load(state.audioEngine);
}

} // namespace rs::app
