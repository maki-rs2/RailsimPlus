#include "RuntimeSettingOverrides.h"

#include <string_view>

#include <spdlog/spdlog.h>

#include "../../render/postprocess/PostProcessPlan.h"
#include "../../render/postprocess/TonemapMath.h"
#include "../../render/sky/CloudQuality.h"

namespace rs::app {

namespace {

// 真偽値で指定できる項目。キー名と、上書きの値を入れるメンバーの対。
struct BoolOverrideEntry {
    std::string_view key;
    std::optional<bool> RuntimeSettingOverrides::*member;
};

constexpr BoolOverrideEntry kBoolOverrides[] = {
    {"atmosphericPerspective", &RuntimeSettingOverrides::atmosphericPerspective},
    {"heightFog", &RuntimeSettingOverrides::heightFog},
    {"motionBlur", &RuntimeSettingOverrides::motionBlur},
    {"volumetricFog", &RuntimeSettingOverrides::volumetricFog},
    {"vsync", &RuntimeSettingOverrides::vsync},
};

bool IsAntiAliasingKey(std::string_view value) {
    for (const rs::render::AntiAliasingChoice& choice : rs::render::kAntiAliasingChoices) {
        if (value == choice.key) return true;
    }
    return false;
}

} // namespace

RuntimeSettingOverrides ParseRuntimeSettingOverrides(const std::vector<std::string>& arguments) {
    RuntimeSettingOverrides result;
    for (const std::string& argument : arguments) {
        const std::size_t separator = argument.find('=');
        if (separator == std::string::npos || separator == 0 || separator + 1 >= argument.size()) {
            spdlog::warn("[startup] --settingはkey=valueの形で指定します: '{}'", argument);
            continue;
        }
        const std::string_view key(argument.data(), separator);
        const std::string_view value(argument.data() + separator + 1, argument.size() - separator - 1);
        const auto invalid = [&]() { spdlog::warn("[startup] --setting '{}'が不正なため、無視します", argument); };
        const auto parseBool = [&]() -> std::optional<bool> {
            if (value == "true" || value == "on" || value == "1") return true;
            if (value == "false" || value == "off" || value == "0") return false;
            return std::nullopt;
        };
        if (key == "aa") {
            if (IsAntiAliasingKey(value)) result.antiAliasing = std::string(value);
            else invalid();
        } else if (key == "tonemap") {
            bool found = false;
            for (int i = 0; i < static_cast<int>(rs::render::kTonemapModeCount); ++i) {
                const rs::render::TonemapMode mode = static_cast<rs::render::TonemapMode>(i);
                if (value == rs::render::TonemapModeName(mode)) {
                    result.tonemap = std::string(value);
                    found = true;
                    break;
                }
            }
            if (!found) invalid();
        } else if (key == "cloudQuality") {
            bool found = false;
            for (const rs::render::CloudQualitySpec& spec : rs::render::kCloudQualities) {
                if (value == spec.key) {
                    result.cloudQuality = std::string(value);
                    found = true;
                }
            }
            if (!found) invalid();
        } else if (key == "skyMode") {
            if (value == "plugin") result.pluginSkyPreferred = true;
            else if (value == "standard") result.pluginSkyPreferred = false;
            else invalid();
        } else {
            const BoolOverrideEntry* boolEntry = nullptr;
            for (const BoolOverrideEntry& entry : kBoolOverrides) {
                if (entry.key == key) boolEntry = &entry;
            }
            if (boolEntry == nullptr) {
                spdlog::warn("[startup] --settingのキー'{}'が不明なため、無視します", key);
                continue;
            }
            const std::optional<bool> enabled = parseBool();
            if (enabled.has_value()) result.*(boolEntry->member) = *enabled;
            else invalid();
        }
    }
    return result;
}

} // namespace rs::app
