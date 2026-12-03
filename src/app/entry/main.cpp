//
// RailsimPlus - .x ビューア（共通ブロックパーサ + .x テキストパーサ + 基本描画）
//
// 使い方:
//   RailsimPlus.exe                通常起動（エディタモード）
//   RailsimPlus.exe <定義.txt>     プラグインビューワーモード（txt関連付け起動用。
//                                  親フォルダをプラグインとして読込み、PI情報と
//                                  カスタムスイッチのみのUIで表示する）
//   RailsimPlus.exe --smoke N      N フレーム描画して自動終了（ビルド検証）
//   RailsimPlus.exe --open <path>  起動時に .x を読み込む
//   RailsimPlus.exe --testx <path> ヘッドレスで .x を読み統計を出力して終了
//   RailsimPlus.exe --testpi <path> ヘッドレスで txt を AST 化して終了
// (線形カーネル/メッシュ生成/敷設エディタの数値検証は RailsimPlusTests(Catch2)へ移行済み)
//
#include <windows.h>

#include <spdlog/spdlog.h>

#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>

#include "../../platform/text/Encoding.h"
#include "../../platform/EnvironmentVariable.h"
#include "../../platform/file/ExecutableDirectory.h"
#include "../../world/scene/SceneRegistry.h"
#include "AppCommandLine.h"
#include "AppRuntime.h"
#include "AppRuntimeSettingsInit.h"
#include "LogSetup.h"
#include "StartupFailureDialog.h"
#ifdef RS_TUNING_HOT_RELOAD
#include "RenderTuningHotReload.h"
#endif
#include "../camera/CameraControl.h"
#include "../diagnostics/CompatScan.h"
#include "../diagnostics/PluginTools.h"
#include "../diagnostics/Rs2Spike.h"
#include "../diagnostics/ThumbnailCapture.h"
#include "../diagnostics/TonemapCheck.h"
#include "../gpu/App.h"
#include "../plugin_session/Rs2SceneApplier.h"
#include "../scene/TrackPluginPlacement.h"
#include "../update/UpdateRestart.h"
#include "../update/UpdateStartup.h"
#include "../ui/EditorViewport.h"
#include "../../editor/tool/Editor.h"

using rs::app::App;
using rs::app::RunTestX;
using rs::app::RunTestPi;
using rs::app::RunCompatTest;
using rs::app::RunTestPlugin;
using rs::app::RunRs2Spike;

namespace {

App g_app;

// カメラ(オービット/フライ両カメラ+入力状態+WASD更新をCameraControllerに集約)。
rs::app::CameraController g_camera;
// 運転台視点カメラ。俯瞰カメラとは別系統。
rs::app::CabinViewCamera g_cabinViewCamera;

// ゲーム内時刻(可変dtのまま進行。固定tick化は別途)。
rs::world::GameClock g_gameClock;
// .rs2 Time ブロックの EarthRotation/EarthRevolution(自転/公転の強制モード)。
// 既定はAuto(実際の時刻/季節を使う)。DecodeRs2経由で.rs2読込時に設定される。
rs::world::SolarOverrides g_solarOverrides;

// 敷設エディタ本体。
rs::editor::Editor g_editor;
uint64_t g_editorMeshRevision = ~uint64_t(0); // 最後にメッシュ再構築した時点のrevision
uint64_t g_trackPluginEntryRevision = ~uint64_t(0); // 最後にレール系リストを反映した時点のrevision
uint64_t g_sceneRegistrySceneryRevision = ~uint64_t(0); // 最後に静的SceneryをGPUインスタンス化した時点のrevision
uint64_t g_sceneRegistryStructureRevision = ~uint64_t(0); // 同、構造(スイッチ値以外)のrevision
// 自動配置物(Pier/Pole)ピッキング用キャッシュ。
// TickEditorViewportがneedRebuild時に更新する。
std::vector<rs::app::TrackPluginPlacementItem> g_trackPluginPlacementCache;
// 架線の接続点と径間のキャッシュ。
rs::app::WireEditCache g_wireEditCache;
// .rs2インポート由来の架線スパン一覧(DecodeRs2が解決)。
std::vector<rs::app::ImportedWireSpan> g_importedWireSpans;

// 円弧敷設パネル表示用: 直近フレームで計算したプレビュー(main.cppの描画ブロック
// で更新し、パネル側のR/中心角/弧長テキスト表示に使う)。
rs::editor::PlacePreview g_lastArcPreview;

// モデル/パーツ読込時、オービット・フライ両方のカメラをAABBへフィットさせる。
void FitCamerasToAabb(const float mn[3], const float mx[3]) {
    g_camera.FitToAabb(mn, mx);
    g_camera.SnapToTarget();
}

// COM初期化のRAIIガード。main()内の複数の早期returnパスでも
// CoUninitializeの呼び忘れ/不均衡が起きないようにする
// (CoInitializeExがSUCCEEDEDした場合のみ、デストラクタでCoUninitializeを呼ぶ。
// RPC_E_CHANGED_MODEの場合は自スレッドがCOM参照を取得していないため呼ばない)。
class ComInitGuard {
public:
    explicit ComInitGuard(HRESULT hr) : shouldUninitialize_(SUCCEEDED(hr)) {}
    ~ComInitGuard() {
        if (shouldUninitialize_) CoUninitialize();
    }
    ComInitGuard(const ComInitGuard&) = delete;
    ComInitGuard& operator=(const ComInitGuard&) = delete;

private:
    bool shouldUninitialize_;
};

// 未捕捉例外の内容をabort()前にログへ残す。
void InstallTerminateHandler() {
    std::set_terminate([]() {
        spdlog::error("[terminate] std::terminateが呼ばれました");
        try {
            std::exception_ptr eptr = std::current_exception();
            if (eptr) std::rethrow_exception(eptr);
        } catch (const std::exception& e) {
            spdlog::error("[terminate] what(): {}", e.what());
        } catch (...) {
            spdlog::error("[terminate] std::exception以外の型の例外です");
        }
        spdlog::default_logger()->flush();
        std::abort();
    });
}

// ウィンドウもデバイスも作らずに終わるヘッドレスの実行か(main の早期 return の分岐と同じ顔ぶれ)。
bool IsHeadlessRun(const rs::app::AppCommandLine& cli) {
    return !cli.testxPath.empty() || !cli.testpiPath.empty() || !cli.compatTestRoot.empty() ||
           !cli.testPluginPath.empty() || !cli.rs2SpikePath.empty() || !cli.layingSetPreviewFolders.empty() ||
           !cli.templateThumbnailPath.empty() || cli.tonemapCheck;
}

// 起動に失敗して抜けるとき、今回の起動が書いたクラッシュマーカーを消す。起動の前から残っていたマーカーは、
// 直前の本物の異常終了の印なので消さない(次の起動の復元の画面に要る)。
void DiscardCrashMarkerOfFailedStartup(const rs::app::AppRuntimeState& state) {
    if (state.tracksCrashMarker && !state.previousRunCrashed && !rs::app::ClearCrashMarker(state.autoRecoveryRoot)) {
        spdlog::warn("[autorecover] 起動に失敗した回のクラッシュマーカーを消せませんでした");
    }
}

} // namespace

int main(int argc, char** argv) {
    // コンソール出力コードページをUTF-8にする(内部文字列は全てUTF-8正規化方針の
    // ため、既定のANSI/OEMコードページのままだとspdlogの日本語ログが文字化けする)。
    SetConsoleOutputCP(CP_UTF8);

    // COM初期化(プロセスで一度)。音声バックエンド(WASAPIデバイス列挙)が
    // 起動直後に必要とするため、TextureLoader.cpp側の遅延初期化(WIC用、実際に
    // テクスチャを読むまで呼ばれない)より前にここで済ませる。
    const HRESULT comInitResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const ComInitGuard comInitGuard(comInitResult);
    const bool comInitialized = SUCCEEDED(comInitResult) || comInitResult == RPC_E_CHANGED_MODE;

    rs::app::AppCommandLine cli = rs::app::ParseCommandLine(argc, argv);
    if (cli.shouldExit) return cli.exitCode;

    rs::app::ConfigureLogging(cli.logLevel, !IsUnattendedRun(cli) && !IsHeadlessRun(cli));
#ifdef RS_TUNING_HOT_RELOAD
    // 調整値はログの設定の後(警告を出すため)、描画の初期化の前(起動時に1回だけ読む項目にも届けるため)に読む。
    rs::app::LoadRenderTuningFromSource();
#endif

    if (!comInitialized) {
        spdlog::error("[startup] CoInitializeExに失敗しました(hr=0x{:08X})",
                      static_cast<unsigned int>(comInitResult));
    }

    // 診断用: 未捕捉例外の内容をabort()前にログへ残す。
    InstallTerminateHandler();

    std::string openPluginPath = cli.openPluginPath;
    std::string forceDefFile = cli.forceDefFile;

    // ヘッドレスモード（ウィンドウ/デバイス不要）
    if (!cli.testxPath.empty()) return RunTestX(cli.testxPath);
    if (!cli.testpiPath.empty()) return RunTestPi(cli.testpiPath);
    if (!cli.compatTestRoot.empty()) return RunCompatTest(cli.compatTestRoot);
    if (!cli.testPluginPath.empty()) return RunTestPlugin(cli.testPluginPath, cli.forceDefFile);
    if (!cli.rs2SpikePath.empty()) return RunRs2Spike(cli.rs2SpikePath);
    if (!cli.thumbnailPath.empty()) return rs::app::RunThumbnailCapture(cli.thumbnailPath, cli.capturePngPath);
    if (!cli.layingSetPreviewFolders.empty()) {
        return rs::app::RunLayingSetPreviewCapture(cli.layingSetPreviewFolders, cli.capturePngPath);
    }
    if (!cli.templateThumbnailPath.empty()) {
        return rs::app::RunTemplateThumbnailCapture(cli.templateThumbnailPath, cli.capturePngPath);
    }
    if (cli.tonemapCheck) return rs::app::RunTonemapCheck();

    // プラグインビューワーモード: 位置引数のtxt(関連付け「開く」で渡される)の
    // 親フォルダをプラグインフォルダ、txt自体を定義ファイルとして起動時に読み込む。
    // UIはPI情報+カスタムスイッチのみ(エディタ/列車配置パネルは出さない)。
    const bool viewerMode = !cli.viewerTxtPath.empty();
    if (viewerMode) {
        const std::filesystem::path defPath =
            std::filesystem::absolute(rs::platform_text::Utf8ToWide(cli.viewerTxtPath));
        openPluginPath = rs::platform_text::WideToUtf8(defPath.parent_path().wstring());
        forceDefFile = rs::platform_text::WideToUtf8(defPath.wstring());
    }

    // 実行ファイルのパスは最初に1回だけ取る(更新で自分をリネームしたあとも、このパスを使う)。
    // 更新のマーカーの判定は、人が使うGUI起動のときだけ行う(ヘッドレス・無人実行は触らない)。
    const std::filesystem::path executablePath = rs::platform_file::ExecutablePath();
    rs::app::StartupMarkerOutcome updateStartup;
    if (!rs::app::IsUnattendedRun(cli) && !executablePath.empty()) {
        updateStartup = rs::app::RunStartupMarkerCheck(executablePath, RS_APP_VERSION);
        if (updateStartup.exitProcess) {
            if (updateStartup.result.kind != rs::app::UpdateResultKind::Succeeded) {
                rs::app::Localization localization;
                rs::app::InitLocalization(localization);
                const rs::app::UserSettingsData settings = rs::app::LoadStartupUserSettings();
                localization.SetLanguage(cli.language.value_or(settings.language));
                rs::app::ShowUpdateFailureDialog(localization, updateStartup.result);
            }
            return 0;
        }
    }

    // 初期化/フレームループ/終了処理はAppRuntimeが受け持つ。
    // main()はCLI解析とヘッドレス早期終了分岐だけを持つ。
    rs::app::AppRuntimeGlobals globals{
        g_app, g_camera, g_cabinViewCamera, g_gameClock, g_solarOverrides, g_editor,
        g_editorMeshRevision, g_trackPluginEntryRevision, g_sceneRegistrySceneryRevision,
        g_sceneRegistryStructureRevision,
        g_trackPluginPlacementCache, g_wireEditCache, g_importedWireSpans,
        g_lastArcPreview,
    };
    rs::app::AppRuntimeState state(forceDefFile);
    state.update.executablePath = executablePath;
    state.update.rolledBackNotice = updateStartup.rolledBackNotice;
    try {
        // 失敗の理由のダイアログは InitializeAppRuntime の中で出す。
        if (!rs::app::InitializeAppRuntime(globals, cli, viewerMode, openPluginPath, state)) {
            DiscardCrashMarkerOfFailedStartup(state);
            return 1;
        }
        rs::app::RunFrameLoop(globals, state);
        rs::app::ShutdownAppRuntime(globals, state);
        if (state.restartForUpdate && !state.deviceLostExit) {
            // 差し替えに成功して新しい版を起動したら、そのまま終わる。失敗したときは、戻した状態で通常どおり終了する。
            const rs::app::UpdateRestartRequest request{executablePath, state.update.stagingDirectory,
                                                        RS_APP_VERSION, state.update.toVersion};
            rs::app::UpdateResult result = rs::app::ApplyStagedUpdate(request);
            if (result.kind == rs::app::UpdateResultKind::Succeeded) {
                result = rs::app::RelaunchUpdatedExecutable(request);
            }
            if (!rs::app::IsUnattendedRun(cli)) rs::app::ShowUpdateFailureDialog(state.localization, result);
            if (result.kind == rs::app::UpdateResultKind::Succeeded) return 0;
        }
        // 起動時に指定したレイアウトを読めなかったら、呼び出し側のスクリプトが気づけるよう失敗で返す。
        if (state.deviceLostExit) return 3;
        return state.startupLayoutFailed ? 2 : 0;
    } catch (const std::exception& e) {
        spdlog::critical("[app] 実行を中断しました: {}", e.what());
        spdlog::default_logger()->flush();
        // 起動の途中(最初のフレームまで)で抜けたときは、何も出さずに消えないよう理由を見せる。
        if (!state.firstFrameRendered) {
            if (!rs::app::IsUnattendedRun(cli)) rs::app::ShowStartupFailureDialog(state.localization, e.what());
            DiscardCrashMarkerOfFailedStartup(state);
        }
        return 1;
    }
}
