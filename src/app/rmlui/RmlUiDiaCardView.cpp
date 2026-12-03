#include "RmlUiDiaCardView.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <unordered_map>
#include <optional>
#include <utility>
#include <vector>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/DataStructHandle.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/Property.h>
#include <RmlUi/Core/ID.h>

#include "RmlUiAnchoredArea.h"
#include "RmlUiAnchoredElementPlacement.h"
#include "RmlUiDataEventArgs.h"
#include "RmlUiUpdateVariable.h"
#include "../action/DiaPanelBranchBuilder.h"
#include "../locale/Localization.h"
#include "../ui/OverlayLineTuning.h"
#include "../../core/DebugDraw.h"
#include "../../editor/tool/Editor.h"
#include "../../world/alignment/GuidJson.h"
#include "../../world/alignment/PlatformRegistry.h"
#include "../../world/alignment/TrackGraph.h"
#include "../../world/alignment/TrackTraversal.h"

namespace rs::app::rmlui {

struct DiaCardModel {
    Rml::String id;
    Rml::String name;
    Rml::String title;
    bool selected = false;
    Rml::String left = "0px";
    Rml::String top = "0px";
    int count = 0;
    bool linked = false;
    Rml::String linkLeft = "0px", linkTop = "0px", linkWidth = "0px", linkTransform;
    bool operator==(const DiaCardModel&) const = default;
};

struct DiaCardsModel {
    Rml::Vector<DiaCardModel> cards;
    bool groupShown = false;
    Rml::String groupLeft = "0px";
    Rml::String groupTop = "0px";
};

namespace {

using workspace::DiaCardCandidate;
using workspace::DiaCardKind;

constexpr const char* kCardsKey = "diaCards";
constexpr const char* kEditingIdKey = "diaCardEditingId";
constexpr const char* kEditingInputSelector = ".dia-card.is-editing .dia-card-name-input";
constexpr const char* kCardSelector = ".dia-card";
constexpr const char* kCardIdAttribute = "data-card-id";

// 同時に出すカードの上限(画面の中心に近い順)。
constexpr std::size_t kMaxCards = 64;

// 番線の中ほど(真ん中のレールの中点)。レールが解決できなければnullopt。
std::optional<rs::core::Vec3> PlatformAnchorPoint(const rs::world::TrackGraph& graph,
                                                  const rs::world::PlatformStopInfo& platform) {
    if (platform.railEdges.empty()) return std::nullopt;
    const auto edge = graph.edges.find(platform.railEdges[platform.railEdges.size() / 2]);
    if (edge == graph.edges.end()) return std::nullopt;
    return rs::world::EvaluateAt(edge->second, rs::world::EdgeLength(edge->second) * 0.5, +1).pos;
}

const char* TitleKeyOf(DiaCardKind kind) {
    return workspace::GetDiaCardTraits(kind).title;
}

} // namespace

RmlUiDiaCardView::RmlUiDiaCardView()
    : inlineRename_(kEditingIdKey, kEditingInputSelector), model_(std::make_unique<DiaCardsModel>()) {}
RmlUiDiaCardView::~RmlUiDiaCardView() = default;

void RmlUiDiaCardView::Attach(OpenCard open, RenameCard rename, GroupCards group) {
    open_ = std::move(open);
    rename_ = std::move(rename);
    group_ = std::move(group);
}

void RmlUiDiaCardView::RegisterModel(Rml::DataModelConstructor& constructor) {
    if (Rml::StructHandle<DiaCardModel> handle = constructor.RegisterStruct<DiaCardModel>()) {
        handle.RegisterMember("id", &DiaCardModel::id);
        handle.RegisterMember("name", &DiaCardModel::name);
        handle.RegisterMember("title", &DiaCardModel::title);
        handle.RegisterMember("selected", &DiaCardModel::selected);
        handle.RegisterMember("left", &DiaCardModel::left);
        handle.RegisterMember("top", &DiaCardModel::top);
        handle.RegisterMember("count", &DiaCardModel::count);
        handle.RegisterMember("linked", &DiaCardModel::linked);
        handle.RegisterMember("linkLeft", &DiaCardModel::linkLeft);
        handle.RegisterMember("linkTop", &DiaCardModel::linkTop);
        handle.RegisterMember("linkWidth", &DiaCardModel::linkWidth);
        handle.RegisterMember("linkTransform", &DiaCardModel::linkTransform);
    }
    constructor.RegisterArray<Rml::Vector<DiaCardModel>>();
    constructor.Bind(kCardsKey, &model_->cards);
    constructor.Bind("diaGroupShown", &model_->groupShown);
    constructor.Bind("diaGroupLeft", &model_->groupLeft);
    constructor.Bind("diaGroupTop", &model_->groupTop);
    constructor.BindEventCallback("group_dia_cards",
        [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) {
            event.StopPropagation();
            if (active_ && group_ && !selection_.platforms.empty()) group_(selection_.platforms);
        });
    inlineRename_.RegisterModel(constructor);
    constructor.BindEventCallback("open_dia_card",
        [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& arguments) {
            event.StopPropagation();
            OnOpen(FirstEventArgument<Rml::String>(arguments, Rml::String()));
        });
    constructor.BindEventCallback("begin_rename_dia_card",
        [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList& arguments) {
            event.StopPropagation();
            OnBeginRename(event, FirstEventArgument<Rml::String>(arguments, Rml::String()));
        });
    constructor.BindEventCallback("commit_dia_card_name",
        [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) { OnCommitName(event); });
    constructor.BindEventCallback("key_dia_card_name",
        [this](Rml::DataModelHandle, Rml::Event& event, const Rml::VariantList&) { inlineRename_.OnKey(event); });
    modelHandle_ = constructor.GetModelHandle();
}

const DiaCardCandidate* RmlUiDiaCardView::FindShown(const std::string& id) const {
    const std::optional<rs::world::Guid> guid = rs::world::GuidFromHex(id);
    if (!guid.has_value()) return nullptr;
    const auto found = std::find_if(shown_.begin(), shown_.end(),
                                    [&guid](const DiaCardCandidate& card) { return card.id == *guid; });
    return found == shown_.end() ? nullptr : &*found;
}

void RmlUiDiaCardView::OnOpen(const std::string& id) {
    // dblclickの直後のclickと入力中のクリックでは、開き直さない。
    if (inlineRename_.IsEditing(id)) return;
    if (const DiaCardCandidate* card = FindShown(id)) {
        // 開いている駅名カードをもう一度押したら閉じる。
        if (workspace::GetDiaCardTraits(card->kind).station) {
            if (!selection_.OpenStation(card->id)) selection_.CloseStation();
        } else if (card->stationId != selection_.expandedStation) selection_.CloseStation();
        if (open_) open_(card->kind, card->id);
    }
}

void RmlUiDiaCardView::OnBeginRename(Rml::Event& event, const std::string& id) {
    const DiaCardCandidate* const card = FindShown(id);
    Rml::Element* const element = event.GetCurrentElement();
    if (!rename_ || card == nullptr || element == nullptr || workspace::GetDiaCardTraits(card->kind).station) return;
    OnOpen(id);
    editingKind_ = card->kind;
    inlineRename_.Begin(id, card->id, card->name, element->GetOwnerDocument());
}

void RmlUiDiaCardView::OnCommitName(Rml::Event& event) {
    if (!rename_) return;
    const DiaCardKind kind = editingKind_;
    const std::optional<RmlUiInlineRename::Commit> commit = inlineRename_.OnCommit(event);
    // 空の名前は確定しない。変わっていないときは、取り消し履歴を作らない。
    if (!commit.has_value() || commit->name.empty()) return;
    const DiaCardCandidate* const card = FindShown(rs::world::GuidToHex(commit->target));
    if (card != nullptr && card->name == commit->name) return;
    rename_(kind, commit->target, commit->name);
}

bool RmlUiDiaCardView::TargetExists(const DiaCardKind& kind, const rs::world::Guid& id) const {
    if (editor_ == nullptr) return false;
    const auto node = editor_->graph.nodes.find(id);
    const bool exists[] = {rs::world::FindPlatformById(editor_->graph, id) != nullptr,
        node != editor_->graph.nodes.end() && node->second.IsPoint(),
        std::ranges::any_of(editor_->graph.stations, [&](const rs::world::StationInfo& station) { return station.id == id; })};
    return exists[static_cast<std::size_t>(kind)];
}

void RmlUiDiaCardView::Refresh(bool active, const rs::editor::Editor& editor, Rml::ElementDocument* document, double deltaSeconds) {
    if (!active || sceneGeneration_ != editor.SceneGeneration()) {
        selection_ = {};
        shown_.clear();
    }
    sceneGeneration_ = editor.SceneGeneration();
    std::erase_if(selection_.platforms, [&](const rs::world::Guid& id) {
        return rs::world::FindPlatformById(editor.graph, id) == nullptr;
    });
    active_ = active;
    editor_ = &editor;
    if (!TargetExists(DiaCardKind::Station, selection_.expandedStation)) selection_.CloseStation();
    selection_.stationExpansionSeconds += std::max(deltaSeconds, 0.0);
    document_ = document;
    MeasureCardRects();
    if (!active || (inlineRename_.Active() && !TargetExists(editingKind_, inlineRename_.Target()))) inlineRename_.End();
    inlineRename_.FocusPending(document);
    if (!active) {
        UpdateVariable(modelHandle_, "diaGroupShown", model_->groupShown, false);
        shown_.clear();
        if (!model_->cards.empty() && modelHandle_) {
            model_->cards.clear();
            modelHandle_.DirtyVariable(kCardsKey);
        }
    }
}

void RmlUiDiaCardView::MeasureCardRects() {
    selection_.cards.clear();
    if (!active_ || document_ == nullptr) return;
    Rml::ElementList elements;
    document_->QuerySelectorAll(elements, kCardSelector);
    for (Rml::Element* element : elements) {
        const DiaCardCandidate* const card = FindShown(element->GetAttribute<Rml::String>(kCardIdAttribute, Rml::String()));
        if (card == nullptr || !element->IsVisible() || element->GetOffsetWidth() <= 0.0f ||
            element->GetOffsetHeight() <= 0.0f) continue;
        const double left = element->GetAbsoluteLeft();
        const double top = element->GetAbsoluteTop();
        selection_.cards.push_back({card->kind, card->id, left, top,
            left + element->GetOffsetWidth(), top + element->GetOffsetHeight()});
        if (workspace::GetDiaCardTraits(card->kind).station) {
            Rml::Element* const badge = element->QuerySelector(".dia-station-count");
            const Rml::Property* const property = badge != nullptr ? badge->GetProperty(Rml::PropertyId::BackgroundColor) : nullptr;
            if (property != nullptr) {
                const Rml::Colourb color = property->Get<Rml::Colourb>();
                selection_.stationAccent = rs::core::PackRgba(color.red, color.green, color.blue, color.alpha);
            }
        }
    }
}

void RmlUiDiaCardView::UpdatePositions(const rs::core::Mat4& viewProj, double screenWidth, double screenHeight) {
    if (!modelHandle_ || !active_ || editor_ == nullptr || localization_ == nullptr) return;
    const rs::world::TrackGraph& graph = editor_->graph;
    const OverlayLineTuning& tuning = OverlayLineTuning::Embedded();
    std::vector<DiaCardCandidate> candidates;
    const auto add = [&](DiaCardKind kind, const rs::world::Guid& id, const std::string& name, bool selected,
                         const rs::core::Vec3& anchor) {
        candidates.push_back({kind, id, name, selected, ProjectAnchoredPoint(anchor, viewProj)});
    };
    for (const rs::world::PlatformStopInfo& platform : graph.platforms) {
        if (!platform.stoppable) continue;
        const std::optional<rs::core::Vec3> point = PlatformAnchorPoint(graph, platform);
        if (point.has_value()) {
            add(DiaCardKind::Platform, platform.id, platform.name,
                selection_.IsSelected(platform.id) || platform.id == editor_->selectedPlatform, *point);
            candidates.back().stationId = platform.stationId;
        }
    }
    for (const auto& [id, node] : graph.nodes) {
        if (!node.IsPoint()) continue;
        add(DiaCardKind::Point, id, dia_builder::PointDisplayName(node, *localization_), id == editor_->selectedNode,
            editor_->NodeRailTopPos(node));
    }
    shown_ = workspace::ChooseVisibleDiaCards(
        workspace::GroupDiaStationCards(std::move(candidates), graph, selection_.expandedStation), kMaxCards);

    const double dpRatio = document_ != nullptr && document_->GetContext() != nullptr
                               ? document_->GetContext()->GetDensityIndependentPixelRatio() : 1.0;
    const AnchoredElementSizes measured = MeasureAnchoredElementSizes(document_, kCardSelector, kCardIdAttribute);
    const AnchoredArea area = MeasureAnchoredArea(document_, screenWidth, screenHeight);
    Rml::Vector<DiaCardModel> cards;
    struct CardRect { double left, top, width, height; };
    std::unordered_map<rs::world::Guid, CardRect, rs::world::GuidHash> rects;
    cards.reserve(shown_.size());
    for (const DiaCardCandidate& candidate : shown_) {
        DiaCardModel card;
        card.id = rs::world::GuidToHex(candidate.id);
        card.name = candidate.name;
        card.title = localization_->Text(TitleKeyOf(candidate.kind));
        card.selected = candidate.selected;
        card.count = static_cast<int>(candidate.platformCount);
        const auto found = measured.find(card.id);
        const double width = found != measured.end() ? found->second.width : tuning.diaCardWidthDp * dpRatio;
        const double height = found != measured.end() ? found->second.height : tuning.diaCardHeightDp * dpRatio;
        const workspace::AnchoredElementPlacement placement = workspace::PlaceAnchoredElement(
            {candidate.clip, screenWidth, screenHeight, area.left, area.top, area.right, area.bottom,
             width, height,
             kAnchoredEdgeMarginDp * dpRatio, kAnchoredGapDp * dpRatio});
        PlaceAnchoredElementPosition(placement, card.left, card.top);
        rects.emplace(candidate.id, CardRect{placement.left, placement.top, width, height});
        cards.push_back(std::move(card));
    }
    const auto station = rects.find(selection_.expandedStation);
    if (station != rects.end()) {
        const double centerX = station->second.left + station->second.width * 0.5;
        const double centerY = station->second.top + station->second.height * 0.5;
        const double progress = selection_.StationExpansion(tuning.stationExpandSeconds);
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            const DiaCardCandidate& candidate = shown_[i];
            if (candidate.id == selection_.expandedStation || candidate.stationId != selection_.expandedStation) continue;
            const CardRect& rect = rects.at(candidate.id);
            const double left = std::lerp(centerX - rect.width * 0.5, rect.left, progress);
            const double top = std::lerp(centerY - rect.height * 0.5, rect.top, progress);
            PlaceAnchoredElementPosition({left, top, false}, cards[i].left, cards[i].top);
            cards[i].linked = true;
            PlaceAnchoredElementPosition({centerX, centerY, false}, cards[i].linkLeft, cards[i].linkTop);
            const double dx = left + rect.width * 0.5 - centerX, dy = top + rect.height * 0.5 - centerY;
            cards[i].linkWidth = std::format("{:.2f}px", std::hypot(dx, dy));
            cards[i].linkTransform = std::format("rotate({:.6f}rad)", std::atan2(dy, dx));
        }
    }
    UpdateVariable(modelHandle_, kCardsKey, model_->cards, cards);
    UpdateGroupButton(screenWidth, screenHeight);
}

void RmlUiDiaCardView::UpdateGroupButton(double screenWidth, double screenHeight) {
    const std::optional<workspace::DiaCardRect> bounds = selection_.SelectedBounds();
    const bool shown = bounds.has_value() && screenWidth > 0.0 && screenHeight > 0.0;
    UpdateVariable(modelHandle_, "diaGroupShown", model_->groupShown, shown);
    if (!shown) return;
    const workspace::ClipPoint anchor{
        (bounds->left + bounds->right) / screenWidth - 1.0,
        1.0 - (bounds->top + bounds->bottom) / screenHeight, 1.0};
    Rml::String left = model_->groupLeft, top = model_->groupTop;
    PlaceSelectionActionButton(document_, ".dia-group-button", "data-group-id", "station", anchor,
                               screenWidth, screenHeight, left, top);
    UpdateVariable(modelHandle_, "diaGroupLeft", model_->groupLeft, left);
    UpdateVariable(modelHandle_, "diaGroupTop", model_->groupTop, top);
}

} // namespace rs::app::rmlui
