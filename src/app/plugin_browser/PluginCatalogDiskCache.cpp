#include "PluginCatalogDiskCache.h"

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <system_error>

#include <magic_enum/magic_enum.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

#include "../../platform/EnvironmentVariable.h"
#include "../../platform/file/AtomicFileWrite.h"
#include "../../platform/file/FileRead.h"
#include "../../platform/file/UserDataDirectory.h"
#include "../../platform/text/Encoding.h"

namespace rs::app::plugin_browser {

namespace {

namespace fs = std::filesystem;
using nlohmann::json;

// PluginScanResult・PluginHeaderReadResult・PluginHeaderStampの項目や、ヘッダの解析
// (RS1の変換・BuildPluginHeader)を変えたら上げる。古いキャッシュは読まずに捨てる。
constexpr int kFormatVersion = 3;
constexpr char kFileName[] = "plugin_catalog_cache.json";
constexpr char kDisableEnvironmentVariable[] = "RS_PLUGIN_CATALOG_CACHE";
constexpr char kDisableValue[] = "off";

json StampToJson(const rs::legacy_plugin::PluginHeaderStamp& stamp) {
    return json{{"def", stamp.definitionPathUtf8}, {"defTime", stamp.definitionWriteTime},
                {"defSize", stamp.definitionSize}, {"sideTime", stamp.sidecarWriteTime},
                {"sideSize", stamp.sidecarSize}, {"icon", stamp.iconFound},
                {"trainTime", stamp.trainSidecarWriteTime}, {"trainSize", stamp.trainSidecarSize},
                {"paired", stamp.pairedTextures}, {"modelDirs", stamp.modelFolderStamps}};
}

rs::legacy_plugin::PluginHeaderStamp StampFromJson(const json& item) {
    rs::legacy_plugin::PluginHeaderStamp stamp;
    stamp.definitionPathUtf8 = item.at("def").get<std::string>();
    stamp.definitionWriteTime = item.at("defTime").get<std::int64_t>();
    stamp.definitionSize = item.at("defSize").get<std::uint64_t>();
    stamp.sidecarWriteTime = item.at("sideTime").get<std::int64_t>();
    stamp.sidecarSize = item.at("sideSize").get<std::uint64_t>();
    stamp.iconFound = item.at("icon").get<bool>();
    stamp.trainSidecarWriteTime = item.at("trainTime").get<std::int64_t>();
    stamp.trainSidecarSize = item.at("trainSize").get<std::uint64_t>();
    stamp.pairedTextures = item.at("paired").get<std::vector<std::string>>();
    stamp.modelFolderStamps = item.at("modelDirs").get<std::vector<std::string>>();
    return stamp;
}

json ResultToJson(const PluginScanResult& result) {
    const rs::legacy_plugin::PluginHeaderReadResult& read = result.header;
    const rs::legacy_pi::PluginHeader& header = read.header;
    const rs::legacy_plugin::PluginCatalogFacts& facts = read.facts;
    return json{{"folder", result.folderUtf8},
                {"key", result.relativeKey},
                {"root", result.rootIndex},
                {"kind", magic_enum::enum_name(result.kind)},
                {"ok", read.ok},
                {"noDef", read.noDefinition},
                {"defPath", read.definitionPathUtf8},
                {"iconPath", read.iconPathUtf8},
                {"signal", read.hasSignal},
                {"facts", {{"gauge", facts.gaugeMm}, {"spanning", facts.spanningTracks},
                           {"supported", facts.supportedTracks}, {"stoppable", facts.stoppable},
                           {"sound", facts.sound}, {"cabin", facts.cabin}, {"pbr", facts.pbr},
                           {"sidecar", facts.sidecar}, {"bases", facts.pairedTextureBases},
                           {"modelFolders", facts.modelFolders}}},
                {"version", header.railSimVersion},
                {"type", magic_enum::enum_name(header.type)},
                {"typeRaw", header.typeRaw},
                {"name", header.name},
                {"author", header.author},
                {"iconTexture", header.iconTexture},
                {"iconRect", std::vector<float>(std::begin(header.iconRect), std::end(header.iconRect))},
                {"description", header.description},
                {"stamp", StampToJson(result.stamp)}};
}

std::optional<PluginScanResult> ResultFromJson(const json& item) {
    PluginScanResult result;
    const std::optional<BrowserKind> kind = magic_enum::enum_cast<BrowserKind>(item.at("kind").get<std::string>());
    const std::optional<rs::legacy_pi::PluginType> type =
        magic_enum::enum_cast<rs::legacy_pi::PluginType>(item.at("type").get<std::string>());
    const std::vector<float> iconRect = item.at("iconRect").get<std::vector<float>>();
    if (!kind.has_value() || !type.has_value() || iconRect.size() != std::size(result.header.header.iconRect))
        return std::nullopt;
    result.folderUtf8 = item.at("folder").get<std::string>();
    result.relativeKey = item.at("key").get<std::string>();
    result.rootIndex = item.at("root").get<std::size_t>();
    result.kind = *kind;
    rs::legacy_plugin::PluginHeaderReadResult& read = result.header;
    read.ok = item.at("ok").get<bool>();
    read.noDefinition = item.at("noDef").get<bool>();
    read.definitionPathUtf8 = item.at("defPath").get<std::string>();
    read.iconPathUtf8 = item.at("iconPath").get<std::string>();
    read.hasSignal = item.at("signal").get<bool>();
    const json& facts = item.at("facts");
    read.facts = {facts.at("gauge").get<int>(), facts.at("spanning").get<int>(), facts.at("supported").get<int>(),
                  facts.at("stoppable").get<bool>(), facts.at("sound").get<bool>(), facts.at("cabin").get<bool>(),
                  facts.at("pbr").get<bool>(), facts.at("sidecar").get<bool>(),
                  facts.at("bases").get<std::vector<std::string>>(),
                  facts.at("modelFolders").get<std::vector<std::string>>()};
    rs::legacy_pi::PluginHeader& header = read.header;
    header.railSimVersion = item.at("version").get<std::string>();
    header.type = *type;
    header.typeRaw = item.at("typeRaw").get<std::string>();
    header.name = item.at("name").get<std::string>();
    header.author = item.at("author").get<std::string>();
    header.iconTexture = item.at("iconTexture").get<std::string>();
    std::copy(iconRect.begin(), iconRect.end(), std::begin(header.iconRect));
    header.description = item.at("description").get<std::string>();
    result.stamp = StampFromJson(item.at("stamp"));
    return result;
}

} // namespace

fs::path DefaultPluginScanCachePath() {
    const char* value = rs::platform::ReadEnvironmentVariable(kDisableEnvironmentVariable);
    if (value != nullptr && std::string_view(value) == kDisableValue) return {};
    return rs::platform_file::UserDataDirectory() / kFileName;
}

std::string EncodePluginScanCache(const std::vector<std::string>& rootsUtf8, const PluginScanCache& cache) {
    json folders = json::array();
    for (const std::pair<const std::string, PluginScanResult>& item : cache) folders.push_back(ResultToJson(item.second));
    const json root{{"version", kFormatVersion}, {"roots", rootsUtf8}, {"folders", std::move(folders)}};
    // 説明文などに不正なUTF-8があっても書けるように、置き換えて出す。
    return root.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::optional<PluginScanCache> DecodePluginScanCache(std::string_view text, const std::vector<std::string>& rootsUtf8) {
    const json root = json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) return std::nullopt;
    try {
        if (root.at("version").get<int>() != kFormatVersion) return std::nullopt;
        if (root.at("roots").get<std::vector<std::string>>() != rootsUtf8) return std::nullopt;
        PluginScanCache cache;
        for (const json& item : root.at("folders")) {
            std::optional<PluginScanResult> result = ResultFromJson(item);
            if (!result.has_value() || result->rootIndex >= rootsUtf8.size()) return std::nullopt;
            std::string key = result->folderUtf8;
            cache.emplace(std::move(key), std::move(*result));
        }
        return cache;
    } catch (const json::exception&) {
        return std::nullopt;
    }
}

std::shared_ptr<const PluginScanCache> LoadPluginScanCache(const fs::path& path,
                                                           const std::vector<std::string>& rootsUtf8) {
    if (path.empty()) return nullptr;
    const std::optional<std::string> text = rs::platform_file::ReadFileText(path);
    if (!text.has_value()) return nullptr;
    std::optional<PluginScanCache> cache = DecodePluginScanCache(*text, rootsUtf8);
    if (!cache.has_value()) {
        spdlog::info("[catalog] ディスクのキャッシュが今の設定と合わないため、使いません");
        return nullptr;
    }
    return std::make_shared<const PluginScanCache>(std::move(*cache));
}

void SavePluginScanCache(const fs::path& path, const std::vector<std::string>& rootsUtf8,
                         const PluginScanCache& cache) {
    if (path.empty()) return;
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::string error;
    if (!rs::platform_file::WriteFileAtomically(path, EncodePluginScanCache(rootsUtf8, cache), error)) {
        spdlog::warn("[catalog] ディスクのキャッシュを書けませんでした: {} ({})",
                     rs::platform_text::WideToUtf8(path.wstring()), error);
    }
}

} // namespace rs::app::plugin_browser
