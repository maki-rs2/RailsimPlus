#include "LogSetup.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

#include <memory>
#include <string>

#include "../../platform/EnvironmentVariable.h"

namespace rs::app {

void ConfigureLogging(const std::string& logLevel) {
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
