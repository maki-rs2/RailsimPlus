#pragma once

// RunFrameLoop()の実装を複数TUへ分割するための内部専用ヘッダ。
// AppRuntime.h(main.cppから広く波及する)には入れず、AppRuntime.cpp /
// AppRuntimeFrameUi.cpp / AppRuntimeFrameSim.cpp / AppRuntimeFrameRender.cpp の
// 4TUだけがincludeする(src/app/scene/SceneSlotSyncInternal.hと同じパターン)。

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <cstdint>

#include "AppRuntime.h"
#include "FrameClock.h"
#include "../action/GameSettingsAction.h"
#include "../action/PlacementHeightAction.h"
#include "../action/SceneryYawAction.h"
#include "../camera/PhotoAutoIso.h"
#include "../diagnostics/FrameProfiler.h"
#include "../input/InputSource.h"
#include "../diagnostics/ProfileRunDriver.h"
#include "../diagnostics/SceneCycleSmokeDriver.h"
#include "../diagnostics/SwitchFlipSmokeDriver.h"
#include "../gpu/App.h"
#include "../scene/SceneTrainController.h"
#include "../scene/ViewContext.h"
#include "../ui/PluginSettingsViewportLink.h"
#include "../ui/SignalBlockViewportLink.h"
#include "../ui/UiPanels.h"
#include "ScreenshotCapture.h"
#include "CameraOverride.h"
#include "CameraPhotoCapture.h"
#include "LayoutDocumentController.h"
#include "WorkspaceEditorBridge.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../../render/postprocess/OutputRect.h"
#include "../../render/postprocess/PostProcessPlan.h"
#include "../../world/time/MoonPosition.h"
#include "../../world/time/SolarPosition.h"
#include "../../editor/tool/Editor.h"
#include "../../world/alignment/Guid.h"

namespace rs::world {
struct TrackGraph;
} // namespace rs::world

namespace rs::app {

// 保存されていない変更がレイアウトにあるか(自動復元の保存とデバイスロスト時のバックアップが同じ判定を使う)。
inline bool HasUnsavedLayout(const AppRuntimeGlobals& globals, const AppRuntimeState& state) {
    return state.layoutDocument.IsDirty(globals.editor.DocumentRevision(), state.sceneRegistry.PersistentRevision());
}

// ループ横断で生き続ける状態。RunFrameLoop()のwhileループの外で構築し、参照で
// 各ステージへ持ち回る(1フレームで死ぬ作業用のFrameScratchとは寿命が異なるため
// 混ぜない)。
struct FrameLoopState {
    AppRuntimeGlobals& globals;
    AppRuntimeState&   state;
    const rs::app::input::InputSource& input;

    // フレーム間の実時間を測る時計と、このフレームの経過秒。経過秒はスモークのときだけ固定値に差し替わり、
    // 固定tickの進行・アニメ・カメラの移動はすべてこの値を読む。
    FrameClock frameClock;
    float deltaSeconds = 1.0f / 60.0f;
    // RmlUi画面(ワークスペース以外)の読込中の幕を、前のフレームで出したか。
    bool standaloneLoadingShown = false;

    double fixedTickAccumulator = 0.0;
    ViewMode viewMode;
    int    frame = 0;
    CameraOverrideState cameraOverride;
    CameraOrbitState cameraOrbit;
    int placedSoundDumpFrame = 0;
    uint64_t placedSoundSceneGeneration = UINT64_MAX;
    // 遅延した起動時読込を実行するまでに描いたフレーム数。ウィンドウと「読込中」
    // 表示を最低1フレーム出してから読み込む(そうしないと読込中は未描画の白窓に
    // なり、ウィンドウを先に出す意味が無い)。この助走フレームは --smoke の
    // フレーム数に数えない(「読込後にNフレーム描く」意味を保つため)。
    int    framesBeforeStartupLoad = 0;
    // フレームの計測(--profile / --profile-frames のときだけ記録する)。
    FrameProfiler frameProfiler;

    // ファインダーの出入りの記憶(ResolveFrameFieldOfView が使う)。
    bool photoFinderActive = false;
    // ファインダーへ入るとき入力欄へ書いた焦点距離[mm]。出るときに、ユーザーが変えたかの判定に使う。
    double photoFinderEntryFocalMm = 0.0;

    // ISO オート(ResolvePhotoRender・CollectPhotoMeter が使う)。測光した画面の輝度(読み戻しのたびに入り、
    // 次の更新で取り込む)と、決まった ISO の追従の状態。測光が要らない間は捨てる。
    AutoIsoState photoAutoIso;
    std::optional<double> photoMeteredLuminance;
    int photoMeterDiscardFrames = 0;
    // RS_AUTOISO のログ(最初の測光と、そのあと一定の間隔だけ出す)。
    bool photoAutoIsoLogged = false;
    double photoAutoIsoLogSeconds = 0.0;

    SwitchFlipSmokeDriver switchFlipSmoke;
    SceneCycleSmokeDriver sceneCycleSmoke;
    // --profile-frames: レイアウトを順に開いて、1本ごとに計測の区間を作る。
    ProfileRunDriver profileRun;
    // --screen: 読込が落ち着いたら1回だけ入る(計測の進行役が動くときは進行役が入るので使わない)。
    bool startupScreenPending = false;
    // --train-view: 読込が落ち着いたあと、列車が出るまで待って1回だけ視点を切り替える。
    bool startupTrainViewPending = false;
    int startupTrainViewWaitFrames = 0;

    // F12の3Dだけスクリーンショット(撮影待ちの状態を持つ)。
    ScreenshotCapture screenshot;
    CameraPhotoCapture cameraPhoto;
    CameraFocusProbe cameraFocus;

    // ↑↓キーとCtrl+ホイールの高さ調整(キー長押しの状態を持つので、ループ横断でここに置く)。
    PlacementHeightAction placementHeight;
    SceneryYawAction sceneryYaw;

    // --rmlui-workspaceの画面状態と編集ツールのつなぎ。
    WorkspaceEditorBridge workspaceBridge;
    // --rmlui-workspaceの主メニューの保存・ロード・終了。
    LayoutDocumentController layoutDocument;
    // プラグイン設定パネルとビューポートの受け渡し(WorkspaceEditorBridge::TickとTickEditorViewportが使う)。
    PluginSettingsViewportLink pluginSettingsLink;
    SignalBlockViewportLink signalBlockLink;
    // --rmlui-workspaceのプラグインブラウザの裏側(カタログ・走査・画面状態)。走査のワーカーを持つので、
    // RunFrameLoopを抜けるとき(FrameRendererとRmlUiの終了より前)に壊れる位置=ここに置く。
    std::optional<rs::app::plugin_browser::PluginBrowserService> pluginBrowser;

    FrameLoopState(AppRuntimeGlobals& g, AppRuntimeState& s, const rs::app::input::InputSource& inputSource, ViewMode initialViewMode,
                   bool switchFlipSmokeActive)
        : globals(g), state(s), input(inputSource), viewMode(initialViewMode),
          frameProfiler(FrameProfilerOptions{s.cli.profile || s.cli.profileFrames > 0,
                                             UserSettings::ExecutableDirectory() / "profiles"}),
          switchFlipSmoke(switchFlipSmokeActive), sceneCycleSmoke(s.cli.sceneCycleSmokeSwitches),
          profileRun(ProfileRunOptions{s.cli.profileFrames, s.cli.profileFromLoad, s.cli.startupScreen},
                     s.cli.openLayoutPaths),
          startupScreenPending(s.cli.startupScreen.has_value() && s.cli.profileFrames <= 0),
          startupTrainViewPending(s.cli.startupTrainView.has_value()),
          placementHeight(g.editor) {
        s.sceneRenderer.SetProfiling(frameProfiler.Enabled());
        // 操作する計測は、起動から終了までを1つの区間にする(起動するだけの計測は進行役が区間を作る)。
        if (frameProfiler.Enabled() && !profileRun.Active()) frameProfiler.BeginSegment("操作");
        if (s.cli.rmluiWorkspace) {
            // サムネイルの撮影は本編と同じデバイス・PSO・トーンマップを使う。FrameRenderer(g.app)は
            // このループの状態より長く生きる。
            pluginBrowser.emplace(rs::rhi::Device(g.app.Device()), &g.app.MeshPipelineShared(), &g.app.Tonemap());
        }
    }
};

// 1フレームで死ぬ作業用の状態。ループ本体の先頭で毎イテレーション新しいローカルと
// して構築する(メンバに持たせてステージがリセットする形にはしない。「クリアし
// 忘れ」を構築の仕組みで防ぐため)。
struct FrameScratch {
    ViewContext viewContext;
    std::chrono::steady_clock::time_point tCpuFrame0;
    double gameDtPerTick = 0.0;
    int    gameTicksThisFrame = 0;
    rs::world::SolarState sunState;
    // 太陽の通り道の緯度[度](現在のEnvのLatitude、無ければ環境プリセット)。AdvanceSimulationの
    // 冒頭で1回だけ決め、太陽位置・昼夜判定・季節スイッチの全呼び出しが同じ値を使う。
    double solarLatitudeDeg = 0.0;
    float  eye[3] = {0.0f, 0.0f, 0.0f};
    // eyeと対になる視線方向(正規化済み)。カブ視点が有効な間はeye同様、俯瞰カメラでは
    // なくCabinViewCamera::TryResolveEyeForwardの値になる(AdvanceSimulation参照)。
    float  forward[3] = {0.0f, 0.0f, 1.0f};
    std::function<rs::world::TrackGraph*(size_t)> graphForScene;
    int    sceneTicksThisFrame = 0;
    double sceneDtPerTick = 0.0;
    CameraView view{};
    // このフレームの実効の縦の視野角[rad]。フレームの先頭で ResolveFrameFieldOfView が1回だけ決め、
    // LOD・_CAMDIST・ヘッドライト・車輪音のスナップショットと描画が同じ値を読む。
    float fieldOfView = 0.0f;
    bool photoFinderEntered = false;
    // このフレームの計測の値(tickごとの統計は、tickの回数ぶん足し込む)。
    FrameProfileRecord profile;
};

// --- AppRuntimeFrameUi.cpp ---

// ゲーム設定の操作の対象。ゲーム設定の画面とキー操作が同じものを使う。
GameSettingsRefs MakeGameSettingsRefs(AppRuntimeGlobals& globals, AppRuntimeState& state);
// 表示のキー操作(UIを隠す・全画面の切り替え)。毎フレーム呼ぶ。
void HandleDisplayHotkeys(FrameLoopState& loopState);

// 操作の効果音を流す(描画の後に呼ぶ)。
void RunUiSound(FrameLoopState& loopState);
// フレームループ先頭でオーディオを更新する。
void TickAudio(FrameLoopState& loopState);

// 遅延した起動時読込の実行(初回1助走フレーム後)。
void RunDeferredStartupLoadIfDue(FrameLoopState& loopState);

// レイアウト読込予約(LayoutPersistenceAction::RequestLoadLayout)の実行。
// 「読込中」インジケータが1回でも描画された予約があれば、ここでLoadLayout()を
// 実行しログ/パネルのエラー表示へ結果を反映する(起動時CLI・ボタン経由で共通)。
void TickPendingLayoutLoad(FrameLoopState& loopState);

// ワークスペース以外のRmlUi画面(ビューアーなど)の読込中の幕。起動時の読込・レイアウトの読込予約・読込ジョブの
// 間だけ出す。読込予約は、幕を出したフレームが画面に出てから進める(ワークスペースと同じ取り決め)。
// 幕を持たない画面では、予約をすぐ進める。RmlUiのNewFrameより前に毎フレーム呼ぶ。
void UpdateStandaloneLoadingDisplay(FrameLoopState& loopState);

// Ctrl+上下キーによるレイアウトのScene切替。毎フレーム呼ぶ。
void HandleSceneSwitchHotkey(FrameLoopState& loopState);

// Ctrl+Z(Undoの割当)で、直近に削除したシーンを戻す。今のシーンのEditorに取り消せる編集があるときは、
// EditorのUndoを優先し、ここでは何もしない。編集コンテキストの外(シーン画面・鑑賞)でも受け付ける。
void HandleSceneRestoreHotkey(FrameLoopState& loopState);

// シーンのホットキー(切り替えと、削除の取り消し)をまとめて処理する。毎フレーム呼ぶ。
void HandleSceneHotkeys(FrameLoopState& loopState);

// --- AppRuntimeFrameFov.cpp ---

// 実効の視野角を決めて scratch.fieldOfView へ入れる。フレームの先頭(SyncScene より前)で1回呼ぶ。
// ファインダー中は撮影カメラの焦点距離とファインダーの縦横比から、そうでなければ FlyCamera::fieldOfView。
// ファインダーへ入る瞬間は fieldOfView に近い焦点距離の段を入力欄へ入れ、出る瞬間は、ユーザーが焦点距離を
// 変えていれば fieldOfView へ書き戻す。ファインダー中は Shift+ホイールの視野角変更を止める。
void ResolveFrameFieldOfView(FrameLoopState& loopState, FrameScratch& scratch);

// --- AppRuntimeFramePhoto.cpp ---

// フォトモード(ファインダー)の、描画へ渡す入力。ファインダーが出ていなければ、値はすべて空・偽。
struct PhotoRenderInputs {
    std::optional<rs::render::OutputRect> finderRect;               // ファインダーの枠(バックバッファのピクセル座標)
    std::optional<rs::render::DepthOfFieldCamera> dofCamera;        // 撮影カメラの被写界深度の値
    std::optional<float> exposureMultiplier;                        // トーンマップの固定露出を置き換える撮影カメラの倍率
    std::optional<float> shutterSeconds;                            // モーションブラーの長さを連動させるシャッター速度[秒]
    bool luminanceMeter = false;                                    // ISO オートの測光を走らせる
};

// App::Render の直前に呼ぶ。ファインダーの枠と撮影カメラの値を求め、ISO オートの追従を進めて決まった ISO を
// 露出の倍率と7セグ表示へ反映し、scratch.view の縦横比と視野角を決める。
PhotoRenderInputs ResolvePhotoRender(FrameLoopState& loopState, FrameScratch& scratch);

// App::Render の直後に毎回呼ぶ。測光の結果が読み戻せていれば、画面の輝度にして次の追従で使えるよう覚える。
void CollectPhotoMeter(FrameLoopState& loopState);
// --screen の画面への入場と、--profile-frames の進行(Syncの後に毎フレーム呼ぶ)。
void TickStartupDrivers(FrameLoopState& loopState);

// --- AppRuntimeFrameSim.cpp ---

// GameClockの固定tick進行・太陽位置再計算・システムスイッチ更新・
// ChangeTexture/ChangeMaterial/SetAnimation等の実行時反映。
void AdvanceSimulation(FrameLoopState& loopState, FrameScratch& scratch);

// SceneRegistryとの差分反映(Sync)・switch-flip-smokeの計測/切替・
// sceneTickループ(列車物理+可動部アニメ)・時間駆動アニメ反映・
// SubmitTrainRenderSnapshot。
void SyncScene(FrameLoopState& loopState);
void TickScene(FrameLoopState& loopState, FrameScratch& scratch);

void UpdateFrameParticles(FrameLoopState& loopState, bool loading);

// --- AppRuntimeFrameRender.cpp ---

// WASD移動・カメラビュー構築・敷設エディタのTick(ビューワーモードでは無効)。
void UpdateCamera(FrameLoopState& loopState, FrameScratch& scratch);
void UpdateEditor(FrameLoopState& loopState, FrameScratch& scratch);

// スモーク/PNGキャプチャ判定・App::Render・キャプチャ結果評価・PNG保存・
// cpuFrameMs算出・FrameProfiler::Record。
struct FrameCaptureState {
    bool anySmokeReady = false;
    bool captureThisFrame = false;
    rmlui::RmlUiWorkspaceView* photoView = nullptr;
};

FrameCaptureState RequestFrameCaptures(FrameLoopState& loopState);
bool RenderFrame(FrameLoopState& loopState, FrameScratch& scratch);
void CaptureFrame(FrameLoopState& loopState, const FrameCaptureState& capture);
void RecordFrameProfile(FrameLoopState& loopState, FrameScratch& scratch);
// キャプチャの要求・描画・キャプチャ結果の保存・計測の記録を、この順に1フレームぶん行う。
void RunRenderStage(FrameLoopState& loopState, FrameScratch& scratch);

// --smoke の終了時に、--save-layout と --layout-digest の出力を書く(指定があるものだけ)。
void WriteSmokeArtifacts(AppRuntimeGlobals& globals, AppRuntimeState& state);

// 遅延起動読込待ちで助走フレームを消費すべきかを判定する(trueならオーケストレータ
// 側でframesBeforeStartupLoadを加算しcontinueする)。frame/switchFlipSmokeの終了
// 判定は含まない(この関数の後、オーケストレータ側でそのまま行う)。
bool ShouldSkipStartupLoadFrame(FrameLoopState& loopState);

} // namespace rs::app
