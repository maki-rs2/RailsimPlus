//
// UserSettings.cpp - ユーザープロファイル設定のJSON永続化。
//
#include "UserSettings.h"

#include <cstdlib>
#include <cerrno>
#include <fstream>
#include <limits>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "../../platform/file/AtomicFileWrite.h"
#include "../../platform/file/ErrorCode.h"
#include "../../platform/file/DirectoryWritable.h"
#include "../../platform/file/ExecutableDirectory.h"
#include "../../platform/file/UserDataDirectory.h"
#include "../../platform/text/Encoding.h"
#include "../../render/postprocess/AoQuality.h"
#include "../../render/shadow/ShadowDistance.h"
#include "../../render/shadow/ShadowQuality.h"
#include "../../render/sky/CloudQuality.h"
#include "FpsLimitChoices.h"
#include "../action/ToastQueue.h"

namespace rs::app {
namespace {

constexpr wchar_t kSettingsFileName[] = L"settings.dat";

// 自動復元の間隔の上限(1日)。
constexpr int kMaxAutoRecoverIntervalMinutes = 24 * 60;

Language LanguageFromName(const std::string& name) {
    if (name == "ja") return Language::Japanese;
    return Language::English;
}

// document[key] が真偽値のときだけ target に読む。型が違うとき・キーが無いときは target を変えない。
void ReadBool(const nlohmann::json& document, const char* key, bool& target) {
    const nlohmann::json::const_iterator found = document.find(key);
    if (found != document.end() && found->is_boolean()) target = found->get<bool>();
}

// document[key] が文字列のときだけ target に読む。
void ReadString(const nlohmann::json& document, const char* key, std::string& target) {
    const nlohmann::json::const_iterator found = document.find(key);
    if (found != document.end() && found->is_string()) target = found->get<std::string>();
}

// document[key] が配列のとき、その中の文字列だけを target の末尾へ足す(文字列でない要素は捨てる)。
void ReadStringArray(const nlohmann::json& document, const char* key, std::vector<std::string>& target) {
    const nlohmann::json::const_iterator found = document.find(key);
    if (found == document.end() || !found->is_array()) return;
    for (const nlohmann::json& element : *found) {
        if (element.is_string()) target.push_back(element.get<std::string>());
    }
}

// document[key] が数値のとき、音量の範囲へ丸めて target に読む。
void ReadVolume(const nlohmann::json& document, const char* key, float& target) {
    const nlohmann::json::const_iterator found = document.find(key);
    if (found != document.end() && found->is_number()) {
        target = UserSettingsData::ClampAudioVolume(found->get<float>());
    }
}

// 読み書きで同じキー名・同じ扱いの項目。読み込みと保存の両方がこの表から回る。
struct BoolSetting {
    const char* key;
    bool UserSettingsData::*member;
};
struct StringSetting {
    const char* key;
    std::string UserSettingsData::*member;
};
struct StringListSetting {
    const char* key;
    std::vector<std::string> UserSettingsData::*member;
};
struct VolumeSetting {
    const char* key;
    float UserSettingsData::*member;
};

constexpr BoolSetting kBoolSettings[] = {
    {"browserListView", &UserSettingsData::browserListView},
    {"updateCheckEnabled", &UserSettingsData::updateCheckEnabled},
    {"autoRecoverEnabled", &UserSettingsData::autoRecoverEnabled},
    {"atmosphericPerspective", &UserSettingsData::atmosphericPerspective},
    {"heightFog", &UserSettingsData::heightFog},
    {"sunLensFlare", &UserSettingsData::sunLensFlare},
    {"sunWhiteout", &UserSettingsData::sunWhiteout},
    {"miscLensFlare", &UserSettingsData::miscLensFlare},
    {"miscParticle", &UserSettingsData::miscParticle},
    {"localLights", &UserSettingsData::localLights},
    {"pinkMissingTexture", &UserSettingsData::pinkMissingTexture},
    {"bloom", &UserSettingsData::bloom},
    {"motionBlur", &UserSettingsData::motionBlur},
    {"volumetricFog", &UserSettingsData::volumetricFog},
    {"cameraFinderGrid", &UserSettingsData::cameraFinderGrid},
    {"cameraFinderHorizon", &UserSettingsData::cameraFinderHorizon},
    {"vsync", &UserSettingsData::vsync},
    {"fullscreen", &UserSettingsData::fullscreen},
};

// 読めない名前は使う側で既定になるので、文字列のまま持つ。
constexpr StringSetting kStringSettings[] = {
    {"dismissedUpdateVersion", &UserSettingsData::dismissedUpdateVersion},
    {"uiTheme", &UserSettingsData::uiTheme},
    {"layoutSaveDirectory", &UserSettingsData::layoutSaveDirectory},
    {"photoSaveDirectory", &UserSettingsData::photoSaveDirectory},
    {"audioOutputDeviceName", &UserSettingsData::audioOutputDeviceName},
    {"tonemap", &UserSettingsData::tonemapMode},
};

constexpr StringListSetting kStringListSettings[] = {
    {"pluginRoots", &UserSettingsData::pluginRoots},
    {"favoritePlugins", &UserSettingsData::favoritePlugins},
    {"recentLayouts", &UserSettingsData::recentLayouts},
};

constexpr VolumeSetting kVolumeSettings[] = {
    {"audioMasterVolume", &UserSettingsData::audioMasterVolume},
    {"audioTrainVolume", &UserSettingsData::audioTrainVolume},
    {"audioEnvironmentVolume", &UserSettingsData::audioEnvironmentVolume},
    {"audioEffectsVolume", &UserSettingsData::audioEffectsVolume},
};

// 表の項目を document から data へ読む。型違い・キー無しの項目は data のまま。
void ReadTableSettings(const nlohmann::json& document, UserSettingsData& data) {
    for (const BoolSetting& item : kBoolSettings) ReadBool(document, item.key, data.*item.member);
    for (const StringSetting& item : kStringSettings) ReadString(document, item.key, data.*item.member);
    for (const StringListSetting& item : kStringListSettings) {
        ReadStringArray(document, item.key, data.*item.member);
    }
    for (const VolumeSetting& item : kVolumeSettings) ReadVolume(document, item.key, data.*item.member);
}

// 表の項目を今の値で known へ書く。音量は範囲へ丸める。
void WriteTableSettings(nlohmann::json& known, const UserSettingsData& data) {
    for (const BoolSetting& item : kBoolSettings) known[item.key] = data.*item.member;
    for (const StringSetting& item : kStringSettings) known[item.key] = data.*item.member;
    for (const StringListSetting& item : kStringListSettings) known[item.key] = data.*item.member;
    for (const VolumeSetting& item : kVolumeSettings) {
        known[item.key] = UserSettingsData::ClampAudioVolume(data.*item.member);
    }
}

// 表に無い項目のうち、更新確認の時刻・言語・既定のプラグイン・ブラウザのカード大きさを読む。
void ReadGeneralSettings(const nlohmann::json& document, UserSettingsData& data) {
    const auto lastUpdateCheckTime = document.find("lastUpdateCheckTime");
    if (lastUpdateCheckTime != document.end() && lastUpdateCheckTime->is_number_integer() &&
        (!lastUpdateCheckTime->is_number_unsigned() ||
         lastUpdateCheckTime->get<std::uint64_t>() <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))) {
        data.lastUpdateCheckTime = std::max(std::int64_t{0}, lastUpdateCheckTime->get<std::int64_t>());
    }
    const nlohmann::json::const_iterator language = document.find("language");
    if (language != document.end() && language->is_string()) {
        data.language = LanguageFromName(language->get<std::string>());
    }
    const nlohmann::json::const_iterator defaultPlugins = document.find("defaultPlugins");
    if (defaultPlugins != document.end() && defaultPlugins->is_object()) {
        for (const auto& [kind, relativePath] : defaultPlugins->items()) {
            if (relativePath.is_string()) data.defaultPlugins[kind] = relativePath.get<std::string>();
        }
    }
    const nlohmann::json::const_iterator browserCardSize = document.find("browserCardSize");
    if (browserCardSize != document.end() && browserCardSize->is_string()) {
        // 読めない値は既定(中)のまま。
        data.browserCardSize = plugin_browser::FindBrowserCardSizeByKey(browserCardSize->get<std::string>())
                                   .value_or(plugin_browser::kDefaultBrowserCardSize);
    }
}

// 自動復元の間隔を読む。
void ReadAudioSettings(const nlohmann::json& document, UserSettingsData& data) {
    const nlohmann::json::const_iterator autoRecoverIntervalMinutes =
        document.find("autoRecoverIntervalMinutes");
    if (autoRecoverIntervalMinutes != document.end() && autoRecoverIntervalMinutes->is_number_integer()) {
        const int value = autoRecoverIntervalMinutes->get<int>();
        if (value > 0 && value <= kMaxAutoRecoverIntervalMinutes) data.autoRecoverIntervalMinutes = value;
    }
}

// 表に無い項目のうち、描画品質・操作方式・キー割当・fps上限を読む。
void ReadGraphicsSettings(const nlohmann::json& document, UserSettingsData& data) {
    std::string cloudQuality;
    ReadString(document, "cloudQuality", cloudQuality);
    data.cloudQuality = rs::render::CloudQualityKey(rs::render::CloudQualityFromKey(cloudQuality));
    const nlohmann::json::const_iterator shadowQuality = document.find("shadowQuality");
    if (shadowQuality != document.end() && shadowQuality->is_string()) {
        // 読めない値は既定(低)へそろえる。
        data.shadowQuality = rs::render::ShadowQualityKey(
            rs::render::ShadowQualityFromKey(shadowQuality->get<std::string>()));
    }
    const nlohmann::json::const_iterator shadowDistance = document.find("shadowDistance");
    if (shadowDistance != document.end() && shadowDistance->is_string()) {
        // 読めない値は既定(標準)へそろえる。
        data.shadowDistance = rs::render::ShadowDistanceKey(
            rs::render::ShadowDistanceFromKey(shadowDistance->get<std::string>()));
    }
    const nlohmann::json::const_iterator viewOperation = document.find("viewOperation");
    if (viewOperation != document.end() && viewOperation->is_string()) {
        // 読めない値は既定(WASD)へそろえる。
        data.viewOperation = ViewOperationModeFromKey(viewOperation->get<std::string>());
    }
    const nlohmann::json::const_iterator cameraFollowRotation = document.find("cameraFollowRotation");
    if (cameraFollowRotation != document.end() && cameraFollowRotation->is_string()) {
        data.cameraFollowRotation = CameraFollowRotationModeFromKey(cameraFollowRotation->get<std::string>());
    }
    const nlohmann::json::const_iterator ambientOcclusion = document.find("ambientOcclusion");
    if (ambientOcclusion != document.end() && ambientOcclusion->is_string()) {
        // 読めない値は既定(中)へそろえる。
        data.ambientOcclusion = rs::render::AoQualityKey(
            rs::render::AoQualityFromKey(ambientOcclusion->get<std::string>()));
    }
    const nlohmann::json::const_iterator antiAliasing = document.find("aa");
    if (antiAliasing != document.end() && antiAliasing->is_string()) {
        // 読めない値は既定(FXAA)へそろえる。
        data.antiAliasing = rs::render::AntiAliasingKey(
            rs::render::AntiAliasingFromKey(antiAliasing->get<std::string>()));
    }
    ReadString(document, "keyBindings", data.keyBindings); // 行ごとの検証は割当表の組み立て側
    const nlohmann::json::const_iterator fpsLimit = document.find("fpsLimit");
    if (fpsLimit != document.end() && fpsLimit->is_number_integer()) {
        // 選択肢に無い値は無制限へそろえる。
        data.fpsLimit = NormalizeFpsLimit(fpsLimit->get<int>());
    }
}


} // namespace

// 設定は、実行ファイルの隣に置いてフォルダごと持ち運べるようにする。次の場合は %LOCALAPPDATA% を使う:
// すでにそちらに設定がある(今までの利用者の設定を引き継ぐ)/ 実行ファイルの隣に書き込めない。
std::filesystem::path UserSettings::DefaultPath() {
    const std::filesystem::path executableDirectory = ExecutableDirectory();
    const std::filesystem::path portablePath = executableDirectory / kSettingsFileName;
    const std::filesystem::path userDataPath = rs::platform_file::UserDataDirectory() / kSettingsFileName;
    std::error_code error;
    if (std::filesystem::exists(portablePath, error)) return portablePath;
    if (std::filesystem::exists(userDataPath, error)) return userDataPath;
    if (rs::platform_file::IsDirectoryWritable(executableDirectory)) return portablePath;
    return userDataPath;
}

// 既定の保存先は、実行ファイルの隣の saves。アプリのフォルダごと持ち運べるようにする。
std::filesystem::path UserSettings::DefaultLayoutSaveDirectory() {
    return ExecutableDirectory() / L"saves";
}

std::filesystem::path UserSettings::DefaultPhotoSaveDirectory() {
    return ExecutableDirectory() / L"screenshots";
}

std::filesystem::path UserSettings::ExecutableDirectory() {
    return rs::platform_file::ExecutableDirectory();
}

UserSettingsData UserSettings::Load(const std::filesystem::path& path) {
    UserSettingsData data;
    data.sourcePath = path;
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        std::error_code openError(errno, std::generic_category());
#ifdef _WIN32
        unsigned long systemError = 0;
        if (_get_doserrno(&systemError) == 0 && systemError != 0)
            openError = std::error_code(static_cast<int>(systemError), std::system_category());
#endif
        std::error_code statusError;
        if (std::filesystem::exists(path, statusError) || statusError) {
            const std::error_code error = statusError ? statusError : openError;
            data.loadFailure = ErrorDetail{"error.operation.read", rs::platform_text::WideToUtf8(path.wstring()),
                rs::platform_file::HResultFromErrorCode(error), "category=" + std::string(error.category().name()), {}};
        }
        return data;
    }

    try {
        const nlohmann::json document = nlohmann::json::parse(stream);
        if (!document.is_object()) {
            data.loadFailure = ErrorDetail{{}, {}, 0,
                rs::platform_text::WideToUtf8(path.wstring()) + ", type=" + document.type_name(), "settings.detail.invalid"};
            return data;
        }
        data.loadedDocument = document;
        ReadTableSettings(document, data);
        ReadGeneralSettings(document, data);
        ReadAudioSettings(document, data);
        ReadGraphicsSettings(document, data);
    } catch (const nlohmann::json::exception& exception) {
        // 既定値で起動し、次の保存で上書きされないよう壊れたファイルを退避する。
        stream.close();
        std::filesystem::path backup = path;
        backup += ".broken";
        std::error_code copyError;
        std::filesystem::copy_file(path, backup, std::filesystem::copy_options::overwrite_existing, copyError);
        spdlog::warn("[settings] ユーザー設定'{}'の読込に失敗しました: {}(backup: {})",
                     rs::platform_text::WideToUtf8(path.wstring()), exception.what(),
                     copyError ? std::string("failed") : rs::platform_text::WideToUtf8(backup.wstring()));
        UserSettingsData defaults;
        defaults.sourcePath = path;
        defaults.loadFailure = ErrorDetail{{}, {}, 0,
            rs::platform_text::WideToUtf8(path.wstring()) + ", json_error=" + std::to_string(exception.id),
            "settings.detail.invalid"};
        return defaults;
    }
    return data;
}

bool UserSettings::Save(const std::filesystem::path& path, const UserSettingsData& data) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
        data.saveFailure = FileWriteErrorDetail({false, rs::platform_file::FileWriteOperation::DirectoryCreate,
            path.parent_path(), {}, error, 0});
        spdlog::warn("[settings] ユーザー設定のフォルダ'{}'を作成できませんでした: {}",
                     rs::platform_text::WideToUtf8(path.parent_path().wstring()), error.message());
        return false;
    }

    nlohmann::json known = {{"language", LanguageCode(data.language)},
                            {"defaultPlugins", data.defaultPlugins},
                            {"browserCardSize", plugin_browser::GetBrowserCardSize(data.browserCardSize).key},
                            {"autoRecoverIntervalMinutes",
                             std::clamp(data.autoRecoverIntervalMinutes, 1, kMaxAutoRecoverIntervalMinutes)},
                            {"lastUpdateCheckTime", data.lastUpdateCheckTime},
                            {"shadowQuality", data.shadowQuality},
                            {"cloudQuality", rs::render::CloudQualityKey(rs::render::CloudQualityFromKey(data.cloudQuality))},
                            {"shadowDistance", data.shadowDistance},
                            {"viewOperation", ViewOperationModeKey(data.viewOperation)},
                            {"cameraFollowRotation", CameraFollowRotationModeKey(data.cameraFollowRotation)},
                            {"aa", data.antiAliasing},
                            {"ambientOcclusion", data.ambientOcclusion},
                            {"fpsLimit", NormalizeFpsLimit(data.fpsLimit)}};
    WriteTableSettings(known, data);
    // 知らないキーは読み込んだときのまま残し、知っているキーだけを今の値で上書きする。
    nlohmann::json document = data.loadedDocument.is_object() ? data.loadedDocument : nlohmann::json::object();
    document.update(known);
    // 既定のままなら項目を書かない(読み込んだ文書に残っていた古い値も消す)。
    if (data.keyBindings.empty()) document.erase("keyBindings");
    else document["keyBindings"] = data.keyBindings;
    const rs::platform_file::AtomicFileWriteResult written = rs::platform_file::WriteFileAtomically(path, document.dump(2));
    if (!written.ok) {
        data.saveFailure = FileWriteErrorDetail(written);
        spdlog::warn("[settings] ユーザー設定'{}'の保存に失敗しました: {}",
                     rs::platform_text::WideToUtf8(path.wstring()), written.Diagnostic());
        return false;
    }
    return true;
}

rs::render::LensFlareSwitches LensFlareSwitchesFrom(const UserSettingsData& data) {
    return {data.sunLensFlare, data.sunWhiteout, data.miscLensFlare};
}

rs::render::PostProcessSettings PostProcessSettingsFrom(const UserSettingsData& data) {
    rs::render::PostProcessSettings settings;
    settings.bloom = data.bloom;
    settings.motionBlur = data.motionBlur;
    settings.volumetricFog = data.volumetricFog;
    settings.aa = rs::render::AntiAliasingFromKey(data.antiAliasing);
    return settings;
}

bool SaveUserSettingsOrWarn(const UserSettingsData& data, const char* failureMessage) {
    const bool saved = UserSettings::Save(data.sourcePath, data);
    if (!saved) spdlog::warn("[settings] {}", failureMessage);
    return saved;
}

void ReportUserSettingsWarnings(UserSettingsData& data, ToastQueue& queue, const Localization& localization) {
    struct WarningRow { std::optional<ErrorDetail>& failure; const char* key; };
    const WarningRow warnings[] = {{data.loadFailure, "settings.load_failed"}, {data.saveFailure, "settings.save_failed"}};
    for (const WarningRow& warning : warnings) {
        if (!warning.failure) continue;
        ToastPostOptions options;
        options.key = warning.key;
        options.detail = FormatErrorDetail(*warning.failure, localization);
        queue.UpsertKeyed(ToastSeverity::Warning, localization.Text(warning.key), std::move(options));
        warning.failure.reset();
    }
}

} // namespace rs::app
