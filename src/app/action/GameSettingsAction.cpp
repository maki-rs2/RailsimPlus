#include "GameSettingsAction.h"

#include "PluginRootAction.h"
#include "UpdateAction.h"
#include "../plugin_session/LayoutDocumentState.h"
#include "../gpu/App.h"
#include "../update/UpdateChecker.h"
#include "../../sim/audio/AudioEngine.h"
#include "../../world/time/SolarModeNames.h"

namespace rs::app {

GameSettingsAction::GameSettingsAction(const GameSettingsRefs& refs) : refs_(refs) {}

void GameSettingsAction::SetLanguage(Language language) {
    refs_.localization.SetLanguage(language);
    refs_.userSettings.language = language;
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetLanguage");
}

void GameSettingsAction::SetUiTheme(const std::string& themeName) {
    refs_.userSettings.uiTheme = themeName;
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetUiTheme");
}

void GameSettingsAction::SetUpdateCheckEnabled(bool enabled) {
    if (refs_.userSettings.updateCheckEnabled == enabled) return;
    refs_.userSettings.updateCheckEnabled = enabled;
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetUpdateCheckEnabled");
}

void GameSettingsAction::CheckForUpdates() {
    if (refs_.updateChecker != nullptr) refs_.updateChecker->Request(refs_.userSettings, true);
}

void GameSettingsAction::OpenUpdateDownloadPage() {
    if (refs_.updateChecker != nullptr) refs_.updateChecker->OpenDownloadPage();
}

void GameSettingsAction::DownloadUpdate() {
    UpdateAction(refs_.updateChecker, refs_.updateDownloader, refs_.requestRestartForUpdate).Download();
}

void GameSettingsAction::CancelUpdateDownload() {
    UpdateAction(refs_.updateChecker, refs_.updateDownloader, refs_.requestRestartForUpdate).Cancel();
}

void GameSettingsAction::RestartForUpdate() {
    UpdateAction(refs_.updateChecker, refs_.updateDownloader, refs_.requestRestartForUpdate).Restart();
}

void GameSettingsAction::SetTimeScale(float scale) {
    refs_.world.gameClock.SetTimeScale(rs::world::GameClock::ClampTimeScale(scale > 0.0f ? scale : 0.0f));
}

void GameSettingsAction::SetDateTime(const rs::world::DateParts& date, int hour, int minute) {
    constexpr double kSecondsPerMinute = 60.0;
    constexpr double kSecondsPerHour = 3600.0;
    refs_.world.gameClock.SetDateTime(rs::world::FromDateParts(date), hour * kSecondsPerHour + minute * kSecondsPerMinute);
}

void GameSettingsAction::SetFullscreen(bool enabled) {
    if (refs_.userSettings.fullscreen == enabled) return;
    refs_.userSettings.fullscreen = enabled;
    if (refs_.setFullscreen) refs_.setFullscreen(enabled);
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetFullscreen");
}

void GameSettingsAction::SetViewOperation(ViewOperationMode mode) {
    if (refs_.userSettings.viewOperation == mode) return;
    refs_.userSettings.viewOperation = mode;
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetViewOperation");
}

void GameSettingsAction::SetCameraFollowRotation(CameraFollowRotationMode mode) {
    if (refs_.userSettings.cameraFollowRotation == mode) return;
    refs_.userSettings.cameraFollowRotation = mode;
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetCameraFollowRotation");
}

void GameSettingsAction::SetEarthRotationMode(int mode) {
    refs_.world.solarOverrides.earthRotationMode = rs::world::EarthRotationModeFromIndex(mode);
    // 地球の自転の扱いは .rsl の world.environment に保存する値なので、レイアウトの編集として数える。
    refs_.document.MarkEdited();
}

void GameSettingsAction::SetEarthRevolutionMode(int mode) {
    refs_.world.solarOverrides.earthRevolutionMode = rs::world::EarthRevolutionModeFromIndex(mode);
    // 自転と同じく .rsl に保存する値なので、レイアウトの編集として数える。
    refs_.document.MarkEdited();
}

void GameSettingsAction::SetSaveDirectory(SaveDirectoryKind kind, const std::string& directoryUtf8) {
    refs_.userSettings.*GetSaveDirectorySetting(kind).member = directoryUtf8;
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetSaveDirectory");
}

bool GameSettingsAction::AddPluginRoot(const std::string& rootUtf8) {
    return PluginRootAction(refs_.userSettings).Add(rootUtf8);
}

void GameSettingsAction::SetAudioOutputDevice(const std::string& deviceNameUtf8) {
    refs_.userSettings.audioOutputDeviceName = deviceNameUtf8;
    refs_.audioEngine.SetOutputDeviceName(deviceNameUtf8);
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=SetAudioOutputDevice");
}

std::vector<std::string> GameSettingsAction::EnumerateAudioOutputDevices() const {
    return refs_.audioEngine.EnumerateOutputDevices();
}

void GameSettingsAction::SetAudioMasterVolume(float volume) {
    refs_.userSettings.audioMasterVolume = UserSettingsData::ClampAudioVolume(volume);
    refs_.audioEngine.SetUserMasterVolume(refs_.userSettings.audioMasterVolume);
}

void GameSettingsAction::CommitAudioMasterVolume() {
    CommitAudioCategoryVolumes();
}

void GameSettingsAction::SetAudioTrainVolume(float volume) {
    refs_.userSettings.audioTrainVolume = UserSettingsData::ClampAudioVolume(volume);
    refs_.audioEngine.SetUserTrainVolume(refs_.userSettings.audioTrainVolume);
}

void GameSettingsAction::SetAudioEnvironmentVolume(float volume) {
    refs_.userSettings.audioEnvironmentVolume = UserSettingsData::ClampAudioVolume(volume);
    refs_.audioEngine.SetUserEnvironmentVolume(refs_.userSettings.audioEnvironmentVolume);
}

void GameSettingsAction::SetAudioEffectsVolume(float volume) {
    refs_.userSettings.audioEffectsVolume = UserSettingsData::ClampAudioVolume(volume);
    refs_.audioEngine.SetUserEffectsVolume(refs_.userSettings.audioEffectsVolume);
}

void GameSettingsAction::CommitAudioCategoryVolumes() {
    SaveUserSettingsOrWarn(refs_.userSettings, "Failed to save user settings: context=CommitAudioCategoryVolumes");
}

GameSettingsViewModel GameSettingsAction::ViewModel() const {
    GameSettingsViewModel viewModel;
    viewModel.language = refs_.localization.CurrentLanguage();
    viewModel.uiTheme = refs_.userSettings.uiTheme;
    viewModel.earthRotationMode = static_cast<int>(refs_.world.solarOverrides.earthRotationMode);
    viewModel.earthRevolutionMode = static_cast<int>(refs_.world.solarOverrides.earthRevolutionMode);
    for (const SaveDirectorySetting& setting : kSaveDirectories) {
        viewModel.saveDirectories[workspace::EnumIndex(setting.kind)] = refs_.userSettings.*setting.member;
    }
    viewModel.pluginRoots = refs_.userSettings.pluginRoots;
    viewModel.fullscreen = refs_.userSettings.fullscreen;
    viewModel.audioOutputDevice = refs_.userSettings.audioOutputDeviceName;
    viewModel.audioMasterVolume = refs_.userSettings.audioMasterVolume;
    viewModel.audioTrainVolume = refs_.userSettings.audioTrainVolume;
    viewModel.audioEnvironmentVolume = refs_.userSettings.audioEnvironmentVolume;
    viewModel.audioEffectsVolume = refs_.userSettings.audioEffectsVolume;
    return viewModel;
}

} // namespace rs::app
