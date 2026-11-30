#include "TemplateImageStore.h"

#include <bit>
#include <charconv>
#include <filesystem>
#include <functional>
#include <string_view>
#include <system_error>

#include "../../platform/text/Encoding.h"
#include "../plugin_session/RailwayPluginSetResolve.h"
#include "../plugin_session/TrainGroupTemplateParse.h"
#include "LayingSetPreviewStore.h"
#include "../../plugins/layout/SceneryTemplateParse.h"

namespace rs::app::plugin_browser {
namespace {

constexpr std::string_view kImagePrefix = "tmimg:";

void Mix(std::uint64_t& seed, std::uint64_t value) {
    seed ^= value + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
}

// 編成テンプレートが参照する車両のフォルダ(更新時刻を調べる対象)。
std::vector<std::string> TrainDependencyFolders(const TrainGroupTemplateParseResult& parsed) {
    std::vector<std::string> folders;
    for (const FormationCarSpec& spec : parsed.cars) {
        std::string folder = ResolveTrainCarFolder(parsed.installRootUtf8, spec);
        if (!folder.empty()) folders.push_back(std::move(folder));
    }
    return folders;
}

TemplateImageKey MakeKeyFromFolders(const TemplateImageSource& source, const std::vector<std::string>& folders) {
    // プラグインの定義ファイルの更新時刻・読込結果の世代は、敷設セットの合成と同じ作り方を共用する。
    std::uint64_t key = MakeLayingPreviewKey(folders);
    Mix(key, static_cast<std::uint64_t>(source.kind));
    Mix(key, std::hash<std::string>()(source.pathUtf8));
    std::error_code error;
    const std::filesystem::file_time_type writeTime =
        std::filesystem::last_write_time(rs::platform_text::Utf8ToWide(source.pathUtf8), error);
    Mix(key, error ? 0u : static_cast<std::uint64_t>(writeTime.time_since_epoch().count()));
    return key;
}

} // namespace

TemplateImageKey MakeTemplateImageKey(const TemplateImageSource& source) {
    if (source.kind == TemplateImageKind::Scenery) {
        return MakeSceneryTemplateImageKey(source,
            rs::legacy_layout::ParseSceneryTemplateFile(source.pathUtf8, source.Roots()));
    }
    if (source.kind == TemplateImageKind::Rail) {
        const RailwayPluginSetResolveResult resolved = ResolveRailwayPluginSetFile(source.pathUtf8, source.rootUtf8);
        TemplateImageKey key = MakeKeyFromFolders(source, resolved.folders);
        // 本数と線間隔で画像が変わるので、キーにも混ぜる(前に撮った単線の画像を使い回さない)。
        Mix(key, static_cast<std::uint64_t>(resolved.track.LayingTrackCount()));
        Mix(key, std::bit_cast<std::uint32_t>(resolved.track.trackInterval));
        return key;
    }
    return MakeTrainTemplateImageKey(source, ParseTrainGroupTemplateFile(source.pathUtf8, source.rootUtf8));
}

TemplateImageKey MakeTrainTemplateImageKey(const TemplateImageSource& source,
                                           const TrainGroupTemplateParseResult& parsed) {
    return MakeKeyFromFolders(source, TrainDependencyFolders(parsed));
}

TemplateImageKey MakeSceneryTemplateImageKey(const TemplateImageSource& source,
                                             const rs::legacy_layout::SceneryTemplateParseResult& parsed) {
    return MakeKeyFromFolders(source, rs::legacy_layout::SceneryTemplateDependencyFolders(parsed));
}

std::string MakeTemplateImageName(TemplateImageKey key) {
    return std::string(kImagePrefix) + std::to_string(key);
}

std::optional<TemplateImageKey> ParseTemplateImageName(const std::string& name) {
    const std::string_view view(name);
    if (!view.starts_with(kImagePrefix)) return std::nullopt;
    const std::string_view digits = view.substr(kImagePrefix.size());
    TemplateImageKey key = 0;
    const std::from_chars_result result = std::from_chars(digits.data(), digits.data() + digits.size(), key);
    if (result.ec != std::errc() || result.ptr != digits.data() + digits.size()) return std::nullopt;
    return key;
}

void TemplateImageStore::Request(const std::vector<WantedTemplateImage>& wanted, IPluginImagePoster& poster) {
    for (const WantedTemplateImage& item : wanted) {
        if (pending_.size() >= kMaxPendingTemplateImages) return;
        if (pending_.contains(item.key) || failed_.contains(item.key) || Find(item.key) != nullptr) continue;

        PluginImageRequest request;
        request.kind = kTemplateImageTraits[static_cast<std::size_t>(item.source.kind)].imageKind;
        request.templatePathUtf8 = item.source.pathUtf8;
        request.templateRootUtf8 = item.source.rootUtf8;
        request.templatePluginRoots = item.source.Roots();
        request.templateKey = item.key;
        pending_.insert(item.key);
        poster.Post(std::move(request), kTemplateImagePriority);
    }
}

void TemplateImageStore::Accept(const PluginImageResult& result) {
    pending_.erase(result.templateKey);
    if (!result.ok || !result.image.ok) {
        failed_.insert(result.templateKey);
        return;
    }
    for (std::list<Cached>::iterator it = lru_.begin(); it != lru_.end(); ++it) {
        if (it->key == result.templateKey) {
            lru_.erase(it);
            break;
        }
    }
    lru_.push_front(Cached{result.templateKey, result.image});
    while (lru_.size() > maxCached_) lru_.pop_back();
}

const rs::render::ImageData* TemplateImageStore::Find(TemplateImageKey key) const {
    for (const Cached& cached : lru_) {
        if (cached.key == key) return &cached.image;
    }
    return nullptr;
}

const rs::render::ImageData* TemplateImageStore::FindByName(const std::string& name) const {
    const std::optional<TemplateImageKey> key = ParseTemplateImageName(name);
    return key.has_value() ? Find(*key) : nullptr;
}

} // namespace rs::app::plugin_browser
