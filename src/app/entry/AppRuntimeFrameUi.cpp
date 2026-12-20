//
// AppRuntimeFrameUi.cpp - RunFrameLoop()のUI関連ステージ(遅延読込・読込表示・Scene切替)
//
#include "AppRuntimeFrameInternal.h"
#include "LayoutResultReporter.h"
#include "ViewerMode.h"

#include <utility>
#include <format>
#include <iterator>

#include <magic_enum/magic_enum.hpp>

#include <spdlog/spdlog.h>

#include "../action/LayoutPersistenceAction.h"
#include "../action/SceneAction.h"
#include "../action/ErrorDetail.h"
#include "../settings/UserSettings.h"
#include "../workspace/CatalogCheck.h"
#include "../ui/LoadProgressText.h"
#include "../../editor/tool/Editor.h"

namespace rs::app {

namespace {

// 前回の値より増えていたら音を積み、前回の値を更新する。
void PushIfIncreased(AppRuntimeState& state, std::size_t current, std::size_t& last, UiSound sound) {
    if (current > last) state.uiSound.Push(sound);
    last = current;
}

// 操作の効果音を、数の前フレームとの差で決める。
// 入れ方や経路によらず同じ音になる。
void PushOperationSounds(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    AppRuntimeState::UiSoundWatch& last = state.lastUiSound;
    rmlui::RmlUiWorkspaceView* const workspace = state.rmlUiIntegration.WorkspaceView();
    const std::size_t placedTrains = state.modePanels.TrainPlacementUi().placedTrainIds.size();
    const rs::editor::Editor& editor = loopState.globals.editor;

    // 読込中の幕の間に変わる数は操作によるものではないので、取り込むだけにする。通知は幕が消えるまで
    // 隠れているので、警告・エラーの数は取り込まず、通知が見えるフレームで鳴らす。幕の表示の変更が
    // 画面に出るのは次のフレームなので、前のフレームで幕が出ていた回も幕の間に含める。
    const bool loading = workspace != nullptr && workspace->Loading().Visible();
    const bool wasLoading = std::exchange(last.loadingShown, loading);
    if (loading || wasLoading) {
        last.placedTrains = placedTrains;
        last.editorPlaced = editor.PlacedCount();
        last.editorRemoved = editor.RemovedCount();
        last.layingPoints = editor.FixedLayingPointCount();
        last.rejectedOperations = editor.RejectedOperationCount();
        return;
    }

    if (placedTrains < last.placedTrains) state.uiSound.Push(UiSound::TrainRemove);
    PushIfIncreased(state, placedTrains, last.placedTrains, UiSound::TrainPlace);

    PushIfIncreased(state, editor.PlacedCount(), last.editorPlaced, UiSound::NodePlace);
    PushIfIncreased(state, editor.RemovedCount(), last.editorRemoved, UiSound::Delete);
    PushIfIncreased(state, editor.FixedLayingPointCount(), last.layingPoints, UiSound::Click);
    PushIfIncreased(state, editor.RejectedOperationCount(), last.rejectedOperations, UiSound::Warning);

    if (workspace != nullptr) {
        const ToastQueue& toasts = workspace->Toasts();
        PushIfIncreased(state, toasts.PostedCount(ToastSeverity::Warning), last.warnings, UiSound::Warning);
        PushIfIncreased(state, toasts.PostedCount(ToastSeverity::Error), last.errors, UiSound::Error);
    }
}

} // namespace

void RunUiSound(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;

    PushOperationSounds(loopState);
    state.uiSound.Flush(state.audioEngine);
}

void TickAudio(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    state.audioEngine.Update();
    ToastQueue* const toasts = state.rmlUiIntegration.Toasts();
    if (toasts == nullptr) return;
    ReportUserSettingsWarnings(state.userSettings, *toasts, state.localization);
    const std::optional<rs::sim::AudioDeviceFailure> failure = state.audioEngine.ConsumeDeviceFailure();
    if (!failure.has_value()) return;
    using Kind = rs::sim::AudioDeviceFailureKind;
    struct FailureRow { Kind kind; const char* messageKey; const char* detailKey; };
    constexpr FailureRow kFailures[] = {
        {Kind::Fallback, "audio.output_device_failed", "error.detail.audio_fallback"},
        {Kind::Initialization, "audio.initialize_failed", "error.detail.audio_api"},
        {Kind::Reinitialization, "audio.reinitialize_failed", "error.detail.audio_api"}};
    static_assert(std::size(kFailures) == magic_enum::enum_count<Kind>());
    static_assert(workspace::IsCatalogInEnumOrder(kFailures, &FailureRow::kind));
    const FailureRow& row = kFailures[static_cast<std::size_t>(failure->kind)];
    ToastPostOptions options;
    options.key = "audio.device";
    options.detail = FormatErrorDetail({{}, {}, 0,
        std::format("{}, device={}, ALC=0x{:04X}", failure->operation,
                    DiagnosticValue(failure->deviceName), static_cast<unsigned int>(failure->code)), row.detailKey},
        state.localization);
    toasts->UpsertKeyed(ToastSeverity::Warning, state.localization.Text(row.messageKey), std::move(options));
}

void RunDeferredStartupLoadIfDue(FrameLoopState& loopState) {
    AppRuntimeGlobals& globals = loopState.globals;
    AppRuntimeState& state = loopState.state;

    if (state.deferredStartupLoad.pending && loopState.framesBeforeStartupLoad >= 1) {
        const std::chrono::steady_clock::time_point tLoad0 = std::chrono::steady_clock::now();
        RunStartupLoad(globals, state, state.deferredStartupLoad.openPluginPath);
        state.deferredStartupLoad.pending = false;
        spdlog::debug("[startup] 遅延した起動時読込={:.0f}ms (助走{}フレーム後)",
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tLoad0)
                         .count(),
                     loopState.framesBeforeStartupLoad);
    }
}

void TickPendingLayoutLoad(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    state.LayoutAction().TickPendingLoad();
    // 予約の読込だけでなく、新規レイアウトの結果もここで受け取る。通知などは、配置まで済んで読込中の
    // 扱いが終わってから出す。
    if (!state.LayoutAction().IsLayoutLoading()) ReportFinishedLayoutResults(state, &loopState.layoutDocument);
}

void UpdateStandaloneLoadingDisplay(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    LayoutPersistenceAction& action = state.LayoutAction();
    rmlui::RmlUiViewerView* const viewerView = state.rmlUiIntegration.ViewerView();
    if (action.HasPendingLoad() && (viewerView == nullptr || loopState.standaloneLoadingShown)) {
        action.MarkPendingLoadIndicatorShown();
    }
    if (viewerView == nullptr) return;

    rmlui::RmlUiLoadingView& loading = viewerView->Loading();
    const LayoutLoadProgress progress = action.LoadProgress();
    if (progress.jobActive) {
        loading.Set(true, LoadPhaseLabel(progress.phase, state.localization), static_cast<float>(progress.fraction),
                    LoadProgressPercentText(progress.fraction, state.localization));
    } else if (action.HasPendingLoad()) {
        loading.Set(true, state.localization.Text(kLoadPendingKey), 0.0f, {});
    } else if (state.deferredStartupLoad.pending) {
        loading.Set(true, state.localization.Text(kStartupPluginLoadingKey), 0.0f, {});
    } else {
        loading.Set(false, {}, 0.0f, {});
        loopState.standaloneLoadingShown = false;
        return;
    }
    loopState.standaloneLoadingShown = true;
}

void HandleSceneSwitchHotkey(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    // テキスト入力中(UIのキーボード捕捉中)は、入力Action層が発火させない(WASD移動と同じ規約)。
    // Triggeredは押下エッジのみで、押しっぱなしでは連続発火しない(キーリピートで発火させると
    // 1回のホールドでScene・カメラが高速に何度も切り替わってしまうため)。
    const bool scenePrev = loopState.input.Triggered(rs::app::input::InputAction::ViewScenePrev);
    const bool sceneNext = loopState.input.Triggered(rs::app::input::InputAction::ViewSceneNext);
    if (!scenePrev && !sceneNext) return;
    if (rmlui::RmlUiWorkspaceView* workspace = state.rmlUiIntegration.WorkspaceView()) {
        if (workspace->IsModalOverlayVisible() || !workspace->Snapshot().bottomBarVisible) return;
        if (scenePrev) scene_action::PreviousScene(state.LayoutAction(), workspace->Toasts(), state.localization);
        else scene_action::NextScene(state.LayoutAction(), workspace->Toasts(), state.localization);
    } else {
        state.LayoutAction().SwitchScene(scenePrev ? -1 : +1);
    }
}

void HandleSceneRestoreHotkey(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    if (!loopState.input.TriggeredInAnyContext(rs::app::input::InputAction::EditorUndo)) return;
    if (loopState.globals.editor.CanUndo() || !state.LayoutAction().HasRestorableScene()) return;
    if (rmlui::RmlUiWorkspaceView* workspace = state.rmlUiIntegration.WorkspaceView()) {
        if (workspace->IsModalOverlayVisible()) return;
        scene_action::RestoreDeletedScene(state.LayoutAction(), workspace->Toasts(), state.localization);
    } else {
        state.LayoutAction().RestoreDeletedScene();
    }
}

void HandleSceneHotkeys(FrameLoopState& loopState) {
    HandleSceneSwitchHotkey(loopState);
    HandleSceneRestoreHotkey(loopState);
}

GameSettingsRefs MakeGameSettingsRefs(AppRuntimeGlobals& globals, AppRuntimeState& state) {
    return {globals.app,
            globals.camera,
            {globals.gameClock, globals.solarOverrides},
            state.localization,
            state.userSettings,
            state.audioEngine,
            state.layoutDocument,
            &state.updateChecker,
            [&state](bool enabled) { state.mainWindow.SetFullscreen(enabled); },
            &state.input,
            &state.updateDownloader,
            &state.requestRestartForUpdate};
}

void HandleDisplayHotkeys(FrameLoopState& loopState) {
    AppRuntimeState& state = loopState.state;
    if (state.input.Triggered(input::InputAction::ToggleUi)) state.rmlUiIntegration.ToggleUiHidden();
    if (state.input.Triggered(input::InputAction::ToggleFullscreen)) {
        state.mainWindow.ExitLayingArrowMode(); // カーソルを閉じ込める範囲は窓の大きさで決まるため、解除してから変える
        GameSettingsAction(MakeGameSettingsRefs(loopState.globals, state)).SetFullscreen(!state.userSettings.fullscreen);
    }
}

} // namespace rs::app
