#include "MissingPluginViewModel.h"

#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>

#include <magic_enum/magic_enum.hpp>
#include <utility>

#include "../plugin_session/DefaultPluginCatalog.h"
#include "../workspace/CatalogCheck.h"

namespace rs::app {
namespace {

using rs::legacy_pi::PluginType;

// 場所の種類ごとの違い。列挙順に1行ずつ並べる。
struct SiteViewTraits {
    PluginReferenceSite site;
    const char* kindKey;    // 種類名の翻訳キー
    PluginType folderType;  // フォルダ選択を最初に開く、ルート直下の種類フォルダ(kDefaultPluginKindsの行)
    const char* removeLabelKey;
    const char* removeConfirmKey;
    const char* removedNoticeKey;
};

constexpr SiteViewTraits kSiteViewTraits[] = {
    {PluginReferenceSite::SceneryEntity, "missing_plugin.site.scenery", PluginType::Struct,
     "missing_plugin.delete", "missing_plugin.delete_confirm", "missing_plugin.notice.deleted"},
    {PluginReferenceSite::CarEntity, "missing_plugin.site.car", PluginType::Train,
     "missing_plugin.delete", "missing_plugin.delete_confirm", "missing_plugin.notice.deleted"},
    {PluginReferenceSite::TrackSection, "missing_plugin.site.track_section", PluginType::Rail,
     "missing_plugin.detach", "missing_plugin.detach_confirm", "missing_plugin.notice.detached"},
    {PluginReferenceSite::Signal, "missing_plugin.site.signal", PluginType::Station,
     "missing_plugin.delete", "missing_plugin.delete_confirm", "missing_plugin.notice.deleted"},
    {PluginReferenceSite::PlacedIndividual, "missing_plugin.site.placed_individual", PluginType::Pole,
     "missing_plugin.delete", "missing_plugin.delete_confirm", "missing_plugin.notice.deleted"},
    {PluginReferenceSite::WireLine, "missing_plugin.site.wire_line", PluginType::Line,
     "missing_plugin.delete", "missing_plugin.delete_confirm", "missing_plugin.notice.deleted"},
    {PluginReferenceSite::FormationCar, "missing_plugin.site.formation_car", PluginType::Train,
     "missing_plugin.delete", "missing_plugin.delete_confirm", "missing_plugin.notice.deleted"},
    {PluginReferenceSite::Environment, "missing_plugin.site.environment", PluginType::Env,
     "missing_plugin.delete", "missing_plugin.delete_confirm", "missing_plugin.notice.deleted"},
};

static_assert(std::size(kSiteViewTraits) == magic_enum::enum_count<PluginReferenceSite>(),
              "kSiteViewTraitsの行数がPluginReferenceSiteと一致しない");
static_assert(workspace::IsCatalogInEnumOrder(kSiteViewTraits, &SiteViewTraits::site),
              "kSiteViewTraitsの並びがPluginReferenceSiteの列挙順と一致しない");

const SiteViewTraits& TraitsOf(PluginReferenceSite site) {
    return kSiteViewTraits[workspace::EnumIndex(site)];
}

const char* NoticeKey(MissingPluginReplaceStatus status, std::optional<PluginReferenceSite> deletedSite) {
    switch (status) {
    case MissingPluginReplaceStatus::Ok:
        return deletedSite.has_value() ? TraitsOf(*deletedSite).removedNoticeKey : "missing_plugin.notice.replaced";
    case MissingPluginReplaceStatus::NothingToReplace: return "missing_plugin.notice.nothing_to_replace";
    case MissingPluginReplaceStatus::SameAsSource: return "missing_plugin.notice.same_as_source";
    case MissingPluginReplaceStatus::LoadFailed: return "missing_plugin.notice.load_failed";
    case MissingPluginReplaceStatus::TypeMismatch: return "missing_plugin.notice.type_mismatch";
    case MissingPluginReplaceStatus::EnvOutsideRoots: return "missing_plugin.notice.env_outside_roots";
    case MissingPluginReplaceStatus::NotDeletable: return "missing_plugin.notice.not_deletable";
    }
    return "missing_plugin.notice.load_failed";
}

}  // namespace

std::string ExpandMissingPluginText(const std::string& text, std::size_t count, const std::string& detail) {
    return ExpandLocalizedText(text, {{"{count}", std::to_string(count)}, {"{detail}", detail}});
}

std::string MissingPluginKindName(PluginReferenceSite site, const Localization& localization) {
    return localization.Text(TraitsOf(site).kindKey);
}

std::vector<MissingPluginRowView> BuildMissingPluginRows(const std::vector<MissingPluginEntry>& entries,
                                                         const Localization& localization) {
    const std::string usageFormat = localization.Text("missing_plugin.usage");
    std::vector<MissingPluginRowView> rows;
    rows.reserve(entries.size());
    for (const MissingPluginEntry& entry : entries) {
        MissingPluginRowView row;
        row.name = PluginFolderLeafName(entry.folderUtf8);
        // 名前が取れない表記(区切りだけなど)でも、行が空にならないようにパスをそのまま見せる。
        if (row.name.empty()) row.name = entry.folderUtf8;
        row.path = entry.folderUtf8;
        row.kind = MissingPluginKindName(entry.site, localization);
        row.usage = ExpandMissingPluginText(usageFormat, entry.usageCount, {});
        row.removeLabel = localization.Text(TraitsOf(entry.site).removeLabelKey);
        row.deletable = entry.site != PluginReferenceSite::Environment;
        rows.push_back(std::move(row));
    }
    return rows;
}

MissingPluginTexts BuildMissingPluginTexts(const Localization& localization) {
    MissingPluginTexts texts;
    texts.title = localization.Text("load_problem.title");
    texts.badgeTitle = localization.Text("load_problem.badge_title");
    texts.addRoot = localization.Text("missing_plugin.add_root");
    texts.rescan = localization.Text("missing_plugin.rescan");
    texts.replace = localization.Text("missing_plugin.replace");
    texts.copy = localization.Text("layout.warning.copy");
    texts.confirm = localization.Text("load_problem.confirm");
    return texts;
}

LoadProblemTabLabels BuildLoadProblemTabLabels(std::size_t missingCount, std::size_t appearanceCount,
                                               std::size_t otherCount, const Localization& localization) {
    return {ExpandMissingPluginText(localization.Text("load_problem.tab_missing"), missingCount, {}),
            ExpandMissingPluginText(localization.Text("load_problem.tab_appearance"), appearanceCount, {}),
            ExpandMissingPluginText(localization.Text("load_problem.tab_other"), otherCount, {}),
            missingCount > 0,
            appearanceCount > 0,
            otherCount > 0};
}

std::size_t MissingPluginBadgeCount(const std::vector<MissingPluginEntry>& entries) {
    return entries.size();
}

MissingPluginNotice BuildMissingPluginNotice(const MissingPluginReplaceResult& result,
                                             std::optional<PluginReferenceSite> deletedSite,
                                             const Localization& localization) {
    MissingPluginNotice notice;
    notice.warning = !result.Ok();
    notice.text = ExpandMissingPluginText(localization.Text(NoticeKey(result.status, deletedSite)),
                                          result.replacedCount, localization.Text(result.detail));
    return notice;
}

MissingPluginDeleteConfirmation BuildMissingPluginDeleteConfirmation(PluginReferenceSite site, std::size_t count,
                                                                     const std::string& name,
                                                                     const Localization& localization) {
    const SiteViewTraits& traits = TraitsOf(site);
    return {ExpandMissingPluginText(localization.Text(traits.removeConfirmKey), count, name),
            localization.Text(traits.removeLabelKey)};
}

std::string MissingPluginPickerStartFolder(PluginReferenceSite site, const std::vector<std::string>& roots,
                                           const PluginExistsFn& folderExists) {
    if (roots.empty()) return {};
    const std::size_t typeIndex = static_cast<std::size_t>(TraitsOf(site).folderType);
    const std::string kindFolder = kDefaultPluginKinds[typeIndex - 1].folderName;
    for (const std::string& root : roots) {
        std::string candidate = root;
        while (!candidate.empty() && (candidate.back() == '/' || candidate.back() == '\\')) candidate.pop_back();
        candidate += "/" + kindFolder;
        if (folderExists(candidate)) return candidate;
    }
    return roots.front();
}

}  // namespace rs::app
