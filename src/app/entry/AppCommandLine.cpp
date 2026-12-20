//
// AppCommandLine.cpp - AppCommandLine の実装(main.cppから分離)
//
#include "AppCommandLine.h"

#include <windows.h>
#include <shellapi.h>

#include <CLI/CLI.hpp>

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "../action/GameSettingsScreenModel.h"
#include "../../platform/text/AsciiCase.h"
#include "../../platform/text/Encoding.h"

namespace rs::app {

namespace {

// 開き方ごとの、パスを入れる先。レイアウトは --openlayout の指定があればそちらを優先する。
void AssignPluginViewer(AppCommandLine& cli, const std::string& path) { cli.viewerTxtPath = path; }
void AssignLayout(AppCommandLine& cli, const std::string& path) {
    if (!cli.openLayoutPaths.empty()) return;
    cli.openLayoutPath = path;
    cli.openLayoutPaths.push_back(path);
}

// 位置引数のファイルの拡張子と開き方の対応。
struct InputFileRule {
    std::string_view extension; // 小文字、"." 付き
    void (*assign)(AppCommandLine&, const std::string&);
};

inline constexpr InputFileRule kInputFileRules[] = {
    {".txt", AssignPluginViewer},
    {".rs2", AssignLayout},
    {".rsl", AssignLayout},
};

// 位置引数のファイルを、拡張子(大文字小文字は問わない)で開き方に振り分ける。表に無い拡張子は開けないファイル。
void DispatchInputPath(AppCommandLine& cli) {
    if (cli.inputPath.empty()) return;
    const std::filesystem::path path(rs::platform_text::Utf8ToWide(cli.inputPath));
    const std::string extension = rs::platform_text::ToAsciiLower(rs::platform_text::WideToUtf8(path.extension().wstring()));
    for (const InputFileRule& rule : kInputFileRules) {
        if (rule.extension != extension) continue;
        rule.assign(cli, cli.inputPath);
        return;
    }
    cli.unsupportedInputPath = cli.inputPath;
}

} // namespace

AppCommandLine ParseCommandLine(int argc, char** argv) {
    AppCommandLine result;

    // 日本語パスを正しく扱うため wide コマンドライン引数を使い UTF-8 化する。
    // (char** argv は system ANSI(=CP932) で渡り、UTF-8 前提の処理と食い違うため)
    std::vector<std::string> args; // UTF-8
    {
        int wArgc = 0;
        LPWSTR* wArgv = CommandLineToArgvW(GetCommandLineW(), &wArgc);
        if (wArgv) {
            for (int i = 0; i < wArgc; ++i)
                args.push_back(rs::platform_text::WideToUtf8(wArgv[i]));
            LocalFree(wArgv);
        } else {
            for (int i = 0; i < argc; ++i) args.push_back(argv[i]);
        }
    }

    // CLI11 で解析する。args は上で UTF-8 化済みなので、正順・プログラム名込みの
    // char* 配列に詰めて parse(argc,argv) へ渡す（日本語パスの扱いを維持）。
    // 未知引数は黙って無視する（allow_extras）。
    CLI::App app{"Railsim Plus"};
    app.allow_extras();
    app.add_option("--smoke", result.smokeFrames, "指定フレーム数だけ描画して終了(ヘッドレススモーク)");
    app.add_option("--testx", result.testxPath, ".x ロードのヘッドレステスト");
    app.add_option("--testpi", result.testpiPath, "PI パースのヘッドレステスト");
    app.add_option("--compat-test", result.compatTestRoot,
                   "ルート配下の全プラグインと全.rs2を一括パースし、互換率と未対応項目を集計して合否を出す");
    app.add_option("--testplugin", result.testPluginPath, "単一プラグインのヘッドレステスト");
    app.add_option("--thumbnail", result.thumbnailPath,
                   "プラグインブラウザのサムネイルを1枚撮って終了(--capture-pngのパスへPNG保存、ウィンドウなし)");
    app.add_option("--laying-set-preview", result.layingSetPreviewFolders,
                   "\";\"区切りのプラグインフォルダを敷設プラグインセットとして合成した画像を1枚撮って終了(--capture-pngのパスへPNG保存、ウィンドウなし)");
    app.add_option("--template-thumbnail", result.templateThumbnailPath,
                   "テンプレート(RailwayPluginSet か TrainGroupTemplate の.txt)のカードの画像を1枚撮って終了(--capture-pngのパスへPNG保存、ウィンドウなし)");
    app.add_flag("--tonemap-check", result.tonemapCheck,
                 "トーンマップのHLSLとCPU基準実装の一致をGPUの読み戻しで確かめて終了(ウィンドウなし)");
    app.add_option("--openplugin", result.openPluginPath, "プラグインフォルダを開く");
    app.add_option("--def", result.forceDefFile, "定義ファイルを明示指定(--testplugin と併用)");
    app.add_option("input", result.inputPath,
                   "開くファイル。PI定義txtはプラグインビューワーで、.rs2/.rslはレイアウトとして開く");
    app.add_option("--scene-instance-smoke", result.sceneInstanceSmokePath,
                   "指定プラグインフォルダをグリッド状にインスタンス配置し"
                   "描画位置をヘッドレス検証して終了");
    app.add_option("--scene-instance-count", result.sceneInstanceCount,
                   "--scene-instance-smoke で配置するインスタンス数(既定100)");
    app.add_option("--train-instance-smoke", result.trainInstanceSmokePath, "multi-part train instancing smoke folder");
    app.add_option("--train-instance-count", result.trainInstanceCount, "multi-part train instance count");
    app.add_option("--scene-instance-smoke-batch", result.sceneInstanceSmokeBatchSpec,
                   "複数(フォルダ,配置数)ペアを一括インスタンス配置してヘッドレス"
                   "検証して終了。書式\"フォルダ1=配置数1;フォルダ2=配置数2;...\"");
    app.add_option("--scene-residency-smoke", result.sceneResidencySmokePath,
                   "指定フォルダ直下のサブフォルダを異なる常駐スロットへ配置し"
                   "動的SRVアロケータをヘッドレス検証して終了");
    app.add_option("--scene-residency-max-slots", result.sceneResidencySmokeMaxSlots,
                   "--scene-residency-smoke で使う最大サブフォルダ数(既定30)");
    app.add_option("--rs2spike", result.rs2SpikePath,
                   ".rs2 読込の確認用: RailConnector/RailWayを数件ダンプして終了");
    app.add_option("--openlayout", result.openLayoutPath,
                   ".rs2/.rslレイアウトを読み込んで敷設エディタ/シーンへ反映しGUIで開く。"
                   "\";\"区切りで複数指定すると、先頭を起動時に開き、2本目以降は--profile-framesと併用して順に開く");
    app.add_flag("--profile", result.profile,
                 "フレームの計測(操作する計測)。起動から終了までを記録し、終了時に実行ファイルの隣の"
                 "profilesフォルダへCSVと要約を書く");
    app.add_option("--profile-frames", result.profileFrames,
                   "フレームの計測(起動するだけの計測)。--openlayoutの各レイアウト(\";\"区切りで順に開く)で、"
                   "読込が落ち着いて助走を終えてからこのフレーム数を記録し、全部終えたら終了する");
    app.add_flag("--profile-from-load", result.profileFromLoad,
                 "--profile-framesの記録を、読込の開始から始める(助走を待たない。読込直後の引っかかりを見るとき)");
    app.add_flag("--profile-fixed-step", result.profileFixedStep,
                 "--profile-framesの時間の刻みを1/60秒に固定する(既定は実時間。固定すると毎回同じtick数になる)");
    app.add_option("--screen", result.screenName,
                   "読込が落ち着いたら、下部バーのボタンと同じ経路でこの画面へ入る(" +
                       rs::app::workspace::StartupScreenNameList() +
                       "。大文字小文字は問わない)。--profile-framesと併用すると、入ってから助走と記録をする");
    app.add_option("--train-view", result.trainViewName,
                   "読込が落ち着いたら、アクティブSceneの最初の列車を画面の操作と同じ経路で見る"
                   "(cabin=運転台視点、follow=列車一覧のダブルクリックと同じ追従)");
    app.add_option("--save-layout", result.saveLayoutPath,
                   "スモーク終了時に現在のレイアウトを .rsl として保存する");
    app.add_option("--layout-digest", result.layoutDigestPath,
                   "スモーク終了時に構造レイアウトダイジェストを書き出す");
    app.add_option("--switch", result.switchOverrides,
                   "--openpluginと併用: 読込後にユーザースイッチの値を上書きする。"
                   "\"名前=値\"または\"添字=値\"(添字は定義順の0始まり)。複数指定可");
    app.add_option("--setting", result.settingOverrides,
                   "起動時の描画設定を上書きする(key=value)。複数指定可。設定ファイルには保存しない");
    app.add_option("--language", result.languageCode,
                   "起動時の表示言語を上書きする(ja・en)。設定ファイルには保存しない");
    app.add_option("--switch-flip-smoke", result.switchFlipSmokeFrames,
                   "--openlayoutと併用: N フレーム描画する間にスロット経路のSceneryエンティティの"
                   "スイッチ値を複数回変更し、スイッチ変更→スロット再利用経路をヘッドレスで"
                   "回帰検証して終了");
    app.add_option("--scene-cycle-smoke", result.sceneCycleSmokeSwitches,
                   "--openlayoutと併用: 読込が落ち着いたあとSceneを順にN回切り替え、切替1回ごとの"
                   "呼び出しとSyncの所要時間を出して終了する(複数Sceneのレイアウト用)");
    app.add_option("--capture-png", result.capturePngPath,
                   "--smoke Nと併用: 最終フレームのバックバッファをこのパスへPNG保存して終了"
                   "(静的レンダリング目視確認の委譲用、対話操作の確認は不可)");
    app.add_option("--camera", result.cameraOverride,
                   "カメラを固定する(`yaw,pitch,distance[,tx,ty,tz]`、角度はradian)。"
                   "--capture-pngで寄りの構図を撮るとき用");
    app.add_option("--camera-orbit", result.cameraOrbitRadPerSecond,
                   "カメラのヨーを毎秒この角度(radian)で回し、ピッチを小さく上下させる。"
                   "--profile-framesでカメラを動かしながら測るとき用");
    app.add_flag("--hide-ui", result.hideUi,
                 "起動時から通常のUIを隠す(F11と同じ。F11で戻せる)。読込中・確認ダイアログ・名前を付けて保存は表示する");
    app.add_flag("--tuning-hot-reload", result.tuningHotReload,
                 "render_tuning.json を保存したら調整値を読み直す(Debugビルドは常に行う)");
    app.add_option("--log-level", result.logLevel,
                   "ログ出力レベル(trace/debug/info/warn/error/critical/off)。"
                   "未指定時は環境変数RS_LOG_LEVEL、それも無ければ既定infoを使う");
    app.add_flag("--rmlui-proto", result.rmluiProto,
                 "RmlUiのウィジェット・配色確認用ギャラリーを表示する");
    app.add_flag("--rmlui-workspace", result.rmluiWorkspace,
                 "固定ワークスペースを表示する(引数なしの既定と同じ。互換のため残している)");

    std::vector<char*> cargv;
    cargv.reserve(args.size());
    for (std::string& s : args) cargv.push_back(const_cast<char*>(s.c_str()));
    try {
        app.parse(static_cast<int>(cargv.size()), cargv.data());
    } catch (const CLI::ParseError& e) {
        result.shouldExit = true;
        result.exitCode = app.exit(e);
        return result;
    }

    // --openlayoutは";"区切りで複数のレイアウトを受け取る。起動時に開くのは先頭だけ。
    if (!result.openLayoutPath.empty()) {
        size_t begin = 0;
        while (begin <= result.openLayoutPath.size()) {
            size_t end = result.openLayoutPath.find(';', begin);
            if (end == std::string::npos) end = result.openLayoutPath.size();
            if (end > begin) result.openLayoutPaths.push_back(result.openLayoutPath.substr(begin, end - begin));
            begin = end + 1;
        }
        if (!result.openLayoutPaths.empty()) result.openLayoutPath = result.openLayoutPaths.front();
    }
    // 位置引数は1つのファイルなので、";"で分けない(分けた後に振り分ける)。
    DispatchInputPath(result);

    // 計測のオプションの組み合わせ。起動するだけの計測は、刻みと終わる時期を自分で決めるので、
    // スモーク(同じく自分で決める)とは一緒に使えない。
    const auto reject = [&result](const std::string& message) {
        std::fprintf(stderr, "%s\n", message.c_str());
        result.shouldExit = true;
        result.exitCode = 2;
    };
    const bool otherSmoke = result.smokeFrames > 0 || result.switchFlipSmokeFrames > 0 || result.sceneCycleSmokeSwitches > 0;
    if (result.profileFrames < 0) {
        reject("--profile-frames には1以上のフレーム数を指定してください");
    } else if (result.profileFrames > 0 && result.openLayoutPaths.empty()) {
        reject("--profile-frames には --openlayout でレイアウトを指定してください");
    } else if (result.profileFrames > 0 && otherSmoke) {
        reject("--profile-frames はスモーク(--smoke など)と一緒には使えません");
    } else if ((result.profileFromLoad || result.profileFixedStep) && result.profileFrames <= 0) {
        reject("--profile-from-load・--profile-fixed-step は --profile-frames と一緒に指定してください");
    }
    if (!result.languageCode.empty() && !result.shouldExit) {
        Language language = Language::Japanese;
        if (FindLanguageByKey(result.languageCode, language)) {
            result.language = language;
        } else {
            reject("--language には ja か en を指定してください");
        }
    }
    if (!result.screenName.empty() && !result.shouldExit) {
        result.startupScreen = rs::app::workspace::ParseStartupScreen(result.screenName);
        if (!result.startupScreen.has_value()) {
            reject("--screen の画面名が違います(" + rs::app::workspace::StartupScreenNameList() + ")");
        }
    }
    if (!result.trainViewName.empty() && !result.shouldExit) {
        if (result.trainViewName == "cabin") {
            result.startupTrainView = AppCommandLine::StartupTrainView::Cabin;
        } else if (result.trainViewName == "follow") {
            result.startupTrainView = AppCommandLine::StartupTrainView::Follow;
        } else {
            reject("--train-view には cabin か follow を指定してください");
        }
    }
    if (result.shouldExit) return result;

    // UIの既定はRmlUi。プラグインビューワー(位置引数のtxt)はビューアーの画面、それ以外はワークスペース。
    // --rmlui-protoのときは確認画面を優先する。
    if (!result.rmluiProto) {
        result.rmluiViewer = !result.viewerTxtPath.empty();
        result.rmluiWorkspace = !result.rmluiViewer;
    }
    return result;
}

} // namespace rs::app
