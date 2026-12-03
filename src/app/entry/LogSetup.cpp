#include "LogSetup.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include <spdlog/sinks/ostream_sink.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>

#include "../../platform/EnvironmentVariable.h"
#include "../../platform/file/UserDataDirectory.h"

namespace rs::app {

namespace {

// 起動の記録を残すファイルと、1つ前の起動の記録。
constexpr const char* kUserLogFileName = "RailsimPlus.log";
constexpr const char* kPreviousUserLogFileName = "RailsimPlus.log.old";

// 起動の記録の書き込み先。ユーザー名が日本語でもファイルを開けるよう、広い文字のパスを受け取れる ofstream を
// spdlog の ostream シンクへ渡す(basic_file_sink は文字列のパスを ANSI として開くため使わない)。
std::ofstream& UserLogStream() {
    // 終了時の静的オブジェクトの破棄で、シンクが閉じたストリームへ書かないよう、意図的に破棄しない。
    static std::ofstream& stream = *new std::ofstream();
    return stream;
}

// 前回の記録を .old へ回す。回せなかったとき(別のプロセスが開いているなど)は false を返し、記録は消さない。
bool RotateUserLog(const std::filesystem::path& logPath, const std::filesystem::path& previousPath) {
    std::error_code ec;
    if (!std::filesystem::exists(logPath, ec) || ec) return true;
    std::filesystem::rename(logPath, previousPath, ec);
    return !ec;
}

// ユーザーのデータフォルダの logs 配下へ、起動の記録を常に書く。ここは main の例外処理より前に走るため、
// 例外を外へ出さず、失敗してもログなしで起動を続ける。
void AttachUserLogFile() {
    try {
        const std::filesystem::path directory = rs::platform_file::UserDataDirectory() / "logs";
        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        if (ec) {
            spdlog::warn("[startup] ログのフォルダを作れなかったため、ファイルへは書きません(code {})", ec.value());
            return;
        }
        const std::filesystem::path logPath = directory / kUserLogFileName;
        const bool rotated = RotateUserLog(logPath, directory / kPreviousUserLogFileName);
        // 回せなかったときは、前回の記録を消さないよう追記で開く。
        // 改行は spdlog が付けるため、変換されないようバイナリモードで開く。
        UserLogStream().open(logPath, (rotated ? std::ios::trunc : std::ios::app) | std::ios::out | std::ios::binary);
        if (!UserLogStream().is_open()) {
            spdlog::warn("[startup] ログのファイルを開けなかったため、ファイルへは書きません");
            return;
        }
        std::shared_ptr<spdlog::sinks::ostream_sink_mt> sink =
            std::make_shared<spdlog::sinks::ostream_sink_mt>(UserLogStream(), true);
        sink->set_pattern("[%l] %v");
        spdlog::default_logger()->sinks().push_back(std::move(sink));
        if (!rotated) spdlog::warn("[startup] 前回のログを回せなかったため、続けて追記します");
    } catch (const std::exception& e) {
        spdlog::warn("[startup] ログのファイルを用意できませんでした: {}", e.what());
    }
}

} // namespace

void ConfigureLogging(const std::string& logLevel, bool writeUserLog) {
    // レベルを色付きで前置する(メッセージ本文にモジュールタグ [mesh] 等を残す)。
    spdlog::set_pattern("[%^%l%$] %v");

    std::string levelStr = logLevel;
    if (levelStr.empty()) {
        if (const char* env = rs::platform::ReadEnvironmentVariable("RS_LOG_LEVEL")) levelStr = env;
    }
    // 常時onの内訳/件数ログはdebugなので、既定はinfoにして必要なときだけ引き上げる。
    spdlog::level::level_enum effectiveLevel = spdlog::level::info;
    if (levelStr.empty() &&
        rs::platform::ReadEnvironmentVariable("RS_PROFILE_LOAD") != nullptr) {
        effectiveLevel = spdlog::level::debug;
    }
    if (!levelStr.empty()) {
        const spdlog::level::level_enum parsed = spdlog::level::from_str(levelStr);
        // spdlog::level::from_strは不明な文字列をoffへ倒すため、"off"自体の指定と
        // 区別できない場合は既定infoへフォールバックして警告する。
        if (parsed == spdlog::level::off && levelStr != "off") {
            spdlog::warn("[startup] --log-level/RS_LOG_LEVELの値が不正なため、infoを使います: '{}'",
                         levelStr);
        } else {
            effectiveLevel = parsed;
        }
    }
    spdlog::set_level(effectiveLevel);
    spdlog::flush_on(effectiveLevel);
    if (writeUserLog) AttachUserLogFile();
    // RS_LOG_FILEにパスがあれば、同じ内容をそのファイルへも書く(調査でログを渡すとき用。起動のたび作り直す)。
    if (const char* logFile = rs::platform::ReadEnvironmentVariable("RS_LOG_FILE")) {
        try {
            std::shared_ptr<spdlog::sinks::basic_file_sink_mt> fileSink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logFile, true);
            fileSink->set_pattern("[%l] %v");
            spdlog::default_logger()->sinks().push_back(std::move(fileSink));
        } catch (const spdlog::spdlog_ex& e) {
            spdlog::warn("[startup] RS_LOG_FILEを開けませんでした: {}", e.what());
        }
    }
}

} // namespace rs::app
