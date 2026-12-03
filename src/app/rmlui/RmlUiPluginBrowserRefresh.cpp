#include "RmlUiPluginBrowserView.h"

#include <format>
#include <algorithm>
#include <optional>
#include <string>
#include <vector>
#include <set>
#include <spdlog/spdlog.h>

#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/ElementDocument.h>

#include "RmlUiBrowserHoverText.h"
#include "RmlUiDataEventArgs.h"
#include "RmlUiPluginBrowserInternal.h"
#include "RmlUiPluginBrowserModel.h"
#include "RmlUiUpdateVariable.h"
#include "../action/PluginBrowserCardSizeAction.h"
#include "../action/PluginFavoriteAction.h"
#include "../plugin_browser/PluginBrowserService.h"
#include "../plugin_browser/TemplateProfileCatalog.h"
#include "../settings/UserSettings.h"
#include "../locale/Localization.h"

namespace rs::app::rmlui {
namespace {

using rs::app::plugin_browser::BrowserCardAction;
using rs::app::plugin_browser::BrowserProfileTraits;
using rs::app::plugin_browser::BrowserTab;
using rs::app::plugin_browser::BrowserWindow;
using rs::app::plugin_browser::EntryId;
using rs::app::plugin_browser::PluginBrowserState;
using rs::app::plugin_browser::PluginCatalogEntry;

constexpr const char* kStatusNoRoots = "browser.status.no_roots";
constexpr const char* kStatusNoTabs = "browser.status.no_tabs";
constexpr const char* kStatusNoFavorites = "browser.status.no_favorites";
constexpr const char* kStatusNoFavoritesMatch = "browser.status.no_favorites_match";
constexpr const char* kStatusNoFilterMatch = "browser.status.no_filter_match";
constexpr const char* kStatusNoMatch = "browser.status.no_match";
constexpr const char* kStatusEmptyFolder = "browser.status.empty_folder";
constexpr const char* kStatusEmptyKind = "browser.status.empty_kind";
constexpr const char* kStatusNoTemplates = "browser.status.no_templates";

std::string PxText(float pixels) { return std::format("{:.2f}px", pixels); }
std::string DpText(float dp) { return std::format("{:.1f}dp", dp); }

const char* EmptyReason(const PluginBrowserState& state) {
    if (plugin_browser::GetBrowserProfile(state.Profile()).tabCount == 0) return kStatusNoTabs;
    const bool searching = !state.Search().empty();
    const bool hasSetProfile = plugin_browser::GetBrowserProfile(state.Profile()).cardAction == BrowserCardAction::ToggleSet;
    if (plugin_browser::UsableFilters(state.Filters(), hasSetProfile) != 0 || !state.ValueFilters().empty()) return kStatusNoFilterMatch;
    if (state.CurrentTab().favorites) return searching ? kStatusNoFavoritesMatch : kStatusNoFavorites;
    if (searching) return kStatusNoMatch;
    if (state.CurrentTab().templates) return kStatusNoTemplates;
    return state.ShowsHierarchy() && !state.Path().empty() ? kStatusEmptyFolder : kStatusEmptyKind;
}

} // namespace

void RmlUiPluginBrowserView::BeginTemplateDraft(plugin_browser::BrowserKind kind) {
    if (service_ == nullptr) return;
    PluginBrowserState& state = service_->State();
    state.SelectTab(BrowserTab::Templates(kind));
    state.NavigateToDepth(0);
    state.SetSearch({});
    state.ClearFilters();
    UpdateVariable(modelHandle_, "browserSearch", model_->search, Rml::String());
    CloseFilterPanel();
    service_->Templates().Reload();
    templateDraft_ = true;
    templateDraftKind_ = kind;
    savedTemplateName_.clear();
    scrollToTopPending_ = true;
}

void RmlUiPluginBrowserView::EndTemplateDraft() {
    templateDraft_ = false;
    scrollToTopPending_ = true;
}

void RmlUiPluginBrowserView::ShowSavedTemplate(const std::string& name) {
    savedTemplateName_ = name;
    scrollToTopPending_ = true;
}

void RmlUiPluginBrowserView::RefreshSort() {
    const PluginBrowserState& state = service_->State();
    const plugin_browser::BrowserSortTraits& sort = plugin_browser::GetBrowserSort(state.SortOrder());
    UpdateVariable(modelHandle_, kSortByAuthorKey, model_->sortByAuthor, sort.byAuthor);
    UpdateVariable(modelHandle_, kSortDescendingKey, model_->sortDescending, sort.descending);
}

void RmlUiPluginBrowserView::OnToggleFilter(const Rml::VariantList& arguments) {
    if (service_ == nullptr) return;
    const Rml::String key = FirstEventArgument<Rml::String>(arguments, Rml::String());
    if (const std::optional<plugin_browser::BrowserFilterValue> value = plugin_browser::ParseFilterValue(key)) {
        service_->State().ToggleFilter(*value);
    } else {
        const std::optional<plugin_browser::BrowserFilter> filter = plugin_browser::FindBrowserFilterByKey(key);
        if (!filter.has_value()) {
            spdlog::warn("[rmlui] toggle_browser_filterの引数が未知です");
            return;
        }
        service_->State().ToggleFilter(*filter);
    }
    scrollToTopPending_ = true;
    hoveredEntry_.reset();
}

void RmlUiPluginBrowserView::RefreshFilter(bool hasSetProfile) {
    const PluginBrowserState& state = service_->State();
    Rml::Vector<BrowserFilterOptionModel> options;
    for (const plugin_browser::BrowserFilterTraits& filter : plugin_browser::kBrowserFilters) {
        options.push_back({filter.key, localization_->Text(filter.label), (state.Filters() & plugin_browser::FilterBit(filter.filter)) != 0,
                           hasSetProfile || !filter.needsSetProfile});
    }
    for (const plugin_browser::BrowserFilterAxisTraits& axis : plugin_browser::kBrowserFilterAxes) {
        if (!plugin_browser::FilterAxisAvailable(axis, state.FilterKinds())) continue;
        std::set<int> values;
        if (axis.number == nullptr) values = {0, 1};
        else for (const PluginCatalogEntry& entry : service_->Catalog().Entries()) {
            if ((axis.kinds & state.FilterKinds() & plugin_browser::KindBit(entry.kind)) == 0) continue;
            const int value = plugin_browser::FilterAxisValue(axis, entry, false);
            if (value > 0) values.insert(value);
        }
        for (int value : values) {
            const plugin_browser::BrowserFilterValue filter{axis.axis, value};
            const std::string label = axis.number != nullptr
                ? std::to_string(value) + (std::string_view(axis.unit) == "mm" ? axis.unit : localization_->Text(axis.unit))
                : localization_->Text(value != 0 ? axis.yes : axis.no);
            options.push_back({plugin_browser::FilterValueKey(filter), localization_->Text(axis.label) + ": " + label,
                               std::ranges::find(state.ValueFilters(), filter) != state.ValueFilters().end(), true});
        }
    }
    UpdateVariable(modelHandle_, kFilterOptionsKey, model_->filterOptions, options);
    const bool active = state.SortOrder() != plugin_browser::kDefaultBrowserSortOrder ||
                        plugin_browser::UsableFilters(state.Filters(), hasSetProfile) != 0 || !state.ValueFilters().empty();
    UpdateVariable(modelHandle_, kFilterActiveKey, model_->filterActive, active);
}

void RmlUiPluginBrowserView::RefreshTabs() {
    const PluginBrowserState& state = service_->State();
    Rml::Vector<BrowserTabModel> tabs;
    for (const BrowserTab& tab : state.Tabs()) {
        tabs.push_back({BrowserTabKey(tab), localization_->Text(PluginBrowserState::TabLabel(tab)), tab == state.CurrentTab()});
    }
    UpdateVariable(modelHandle_, kTabsKey, model_->tabs, tabs);
}

void RmlUiPluginBrowserView::RefreshCards(Rml::ElementDocument& document) {
    const PluginBrowserState& state = service_->State();
    const BrowserProfileTraits& traits = plugin_browser::GetBrowserProfile(state.Profile());
    std::vector<EntryId> items = state.Items();
    std::vector<std::size_t> depths = state.ItemDepths();
    std::optional<EntryId> savedItem;
    if (state.CurrentTab() != BrowserTab::Templates(templateDraftKind_) || !state.Search().empty()) savedTemplateName_.clear();
    if (!savedTemplateName_.empty()) {
        const auto found = std::ranges::find_if(items, [&](EntryId id) {
            const plugin_browser::BrowserTemplateCard* card = state.TemplateCard(id);
            return card != nullptr && card->entry.name == savedTemplateName_;
        });
        if (found != items.end()) {
            depths.erase(depths.begin() + std::distance(items.begin(), found));
            depths.insert(depths.begin(), 0);
            savedItem = *found;
            items.erase(found);
            items.insert(items.begin(), *savedItem);
        }
    }
    // 仮カードにも測定と仮想スクロールの1項目を割り当てる。画像の要求はフォルダと同じく不要。
    if (templateDraft_) {
        items.insert(items.begin(), plugin_browser::kFolderItemFlag);
        depths.insert(depths.begin(), 0);
    }
    const plugin_browser::BrowserCardSizeTraits& sizeTraits =
        plugin_browser::GetBrowserCardSize(PluginBrowserCardSizeAction(*userSettings_).Size());
    const BrowserGridFrame frame = gridDriver_.Update(document, items, sizeTraits, scrollToTopPending_, state.ListView());
    const plugin_browser::BrowserTuning& tuning = plugin_browser::BrowserTuning::Embedded();
    UpdateVariable(modelHandle_, "browserListRowHeight", model_->listRowHeight, DpText(tuning.listRowHeightDp));
    UpdateVariable(modelHandle_, "browserListIconSize", model_->listIconSize, DpText(tuning.listIconSizeDp));
    scrollToTopPending_ = false;
    const BrowserWindow& window = frame.window;
    UpdateVariable(modelHandle_, "browserTemplateDraftVisible", model_->templateDraftVisible,
                   templateDraft_ && window.build.first == 0);
    UpdateVariable(modelHandle_, kCardWidthKey, model_->cardWidth, PxText(frame.layout.cardWidth));
    UpdateVariable(modelHandle_, kThumbHeightKey, model_->thumbHeight, PxText(frame.layout.thumbHeight));
    UpdateVariable(modelHandle_, kNameFontSizeKey, model_->nameFontSize, DpText(sizeTraits.nameFontDp));
    UpdateVariable(modelHandle_, kAuthorFontSizeKey, model_->authorFontSize, DpText(sizeTraits.authorFontDp));
    images_.Update(*service_, items, window);
    const bool tracksSet = traits.cardAction == BrowserCardAction::ToggleSet;
    const PluginFavoriteAction favorites(*userSettings_);
    Rml::Vector<BrowserCardModel> cards;
    Rml::Vector<BrowserCardModel> savedCards;
    for (std::size_t i = window.build.first; i < window.build.last; ++i) {
        if (templateDraft_ && i == 0) continue;
        if (plugin_browser::IsFolderItem(items[i])) {
            const std::size_t folderIndex = plugin_browser::FolderIndexOf(items[i]);
            const plugin_browser::PluginTreeFolder& folder = state.Folders()[folderIndex];
            BrowserCardModel card;
            card.id = -2 - static_cast<int>(folderIndex);
            card.name = folder.name;
            card.count = ExpandLocalizedText(localization_->Text("browser.folder.count"), {{"{count}", std::to_string(folder.count)}});
            card.isFolder = true;
            card.draggable = false;
            card.collapsed = folder.collapsed;
            card.indent = DpText(static_cast<float>(depths[i]) * tuning.listIndentDp);
            cards.push_back(std::move(card));
            continue;
        }
        const EntryId id = items[i];
        const PluginCatalogEntry& entry = state.Entry(service_->Catalog(), id);
        const bool inSet = tracksSet && membership_.Contains(id, entry);
        cards.push_back(ToBrowserCardModel(id, entry, favorites.IsFavorite(entry.relativeKey), inSet,
                                            images_.SourceFor(*service_, id)));
        cards.back().indent = DpText(static_cast<float>(depths[i]) * tuning.listIndentDp);
        cards.back().selected = !selected_.Folder().empty() && entry.folderUtf8 == selected_.Folder();
        if (const plugin_browser::BrowserTemplateCard* card = state.TemplateCard(id)) {
            cards.back().isTemplate = true;
            const plugin_browser::TemplateProfileTraits* templateTraits = plugin_browser::GetTemplateProfile(entry.kind);
            cards.back().draggable = templateTraits != nullptr && templateTraits->draggable;
            cards.back().selected = !selected_.Folder().empty() && selected_.Folder() == card->source.pathUtf8;
            if (templateTraits != nullptr && card->info.has_value() && card->info->hasSummary) {
                cards.back().count = ExpandLocalizedText(localization_->Text(templateTraits->countSuffix),
                    {{"{count}", std::to_string(card->info->carCount)}});
                cards.back().missing = card->info->missingCount > 0;
            }
        }
        if (savedItem == id) {
            savedCards.push_back(std::move(cards.back()));
            cards.pop_back();
        }
    }
    UpdateVariable(modelHandle_, kBrowserCardsKey, model_->cards, cards);
    UpdateVariable(modelHandle_, "browserSavedCards", model_->savedCards, savedCards);
    plugin_browser::CardRange folderRange = window.build;
    if (templateDraft_ || savedItem.has_value()) {
        folderRange.first -= std::min(folderRange.first, std::size_t{1});
        folderRange.last -= std::min(folderRange.last, std::size_t{1});
    }
    folder_.Refresh(modelHandle_, *model_, folderRange);
    UpdateVariable(modelHandle_, kTopSpaceKey, model_->topSpace, PxText(window.topSpace));
    UpdateVariable(modelHandle_, kBottomSpaceKey, model_->bottomSpace, PxText(window.bottomSpace));
}

void RmlUiPluginBrowserView::RefreshDetail() {
    Rml::Vector<BrowserDetailModel> detail;
    if (!detailRelativeKey_.empty()) {
        const plugin_browser::PluginCatalog& catalog = service_->Catalog();
        const std::optional<std::size_t> id = catalog.FindByRelativeKey(detailRelativeKey_);
        if (id.has_value()) {
            const PluginCatalogEntry& entry = catalog.Entries()[*id];
            detail.push_back({ExpandLocalizedText(localization_->Text("browser.detail.active"), {{"{path}", entry.folderUtf8}})});
            for (const std::string& shadowed : entry.shadowedFoldersUtf8) detail.push_back({ExpandLocalizedText(localization_->Text("browser.detail.shadowed"), {{"{path}", shadowed}})});
        }
    }
    UpdateVariable(modelHandle_, kDetailKey, model_->detail, detail);
}

void RmlUiPluginBrowserView::RefreshHover() {
    BrowserHoverText text;
    if (hoveredEntry_.has_value() && (*hoveredEntry_ < service_->Catalog().Entries().size() ||
                                    service_->State().TemplateCard(*hoveredEntry_) != nullptr))
        text = BuildBrowserHoverText(service_->State().Entry(service_->Catalog(), *hoveredEntry_));
    UpdateVariable(modelHandle_, kHoverNameKey, model_->hoverName, text.name);
    UpdateVariable(modelHandle_, kHoverDetailKey, model_->hoverDetail, text.detail);
}

void RmlUiPluginBrowserView::RefreshStatus() {
    Rml::String status;
    bool scanning = false;
    if (!operationError_.empty()) status = localization_->Text(operationError_);
    else if (service_->Started() && service_->Roots().empty()) status = localization_->Text(kStatusNoRoots);
    else if (service_->Scanning()) {
        scanning = true;
        status = ExpandLocalizedText(localization_->Text("browser.status.scanning"), {{"{count}", std::to_string(service_->Catalog().Entries().size())}});
    }
    else if (service_->State().Items().empty()) status = localization_->Text(EmptyReason(service_->State()));
    UpdateVariable(modelHandle_, kStatusKey, model_->status, status);
    UpdateVariable(modelHandle_, kScanningKey, model_->scanning, scanning);
}

} // namespace rs::app::rmlui
