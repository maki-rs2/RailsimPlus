//
// DiaPanelPresentationBuilder.cpp
//
#include "DiaPanelPresentationBuilder.h"
#include "RoutineListEdit.h"

#include "DiaPanelBranchBuilder.h"

#include <algorithm>
#include <cstdio>
#include <numeric>
#include <utility>

#include "../workspace/DiaPanelFormat.h"
#include "../locale/Localization.h"
#include "../../world/alignment/PlatformRoutine.h"
#include "../../core/Math.h"
#include "../../world/alignment/TrackGraph.h"

namespace rs::app {
namespace {

using namespace workspace;
using dia_builder::FormationName;
using dia_builder::TagLabel;

std::string ElementSummary(const Localization& localization, const rs::world::PlatformRoutineElement& element) {
    const std::string operation = DiaActionLabel(localization, element.action);
    std::string summary = operation;
    if (element.action != rs::world::DiaAction::Pass) {
        if (element.timeType == rs::world::DiaTimeType::ElapsedFromArrival) {
            summary = ExpandLocalizedText(localization.Text("workspace.dia.duration_summary"),
                {{"{operation}", operation}, {"{seconds}", FormatDiaSeconds(element.dwellSeconds)}});
        } else if (element.departureTimes.empty()) {
            summary = ExpandLocalizedText(localization.Text("workspace.dia.unset_time_summary"),
                {{"{operation}", operation}});
        } else {
            summary = ExpandLocalizedText(localization.Text("workspace.dia.departure_summary"),
                {{"{operation}", operation}, {"{time}", FormatDiaTime(element.departureTimes.front())}});
            if (element.departureTimes.size() > 1) {
                summary = ExpandLocalizedText(localization.Text("workspace.dia.extra_times_summary"),
                    {{"{summary}", summary}, {"{count}", std::to_string(element.departureTimes.size() - 1)}});
            }
        }
    }
    if (!element.enabled) summary = ExpandLocalizedText(localization.Text("workspace.dia.disabled_summary"),
        {{"{summary}", summary}});
    return summary;
}

std::string StopPositionText(const Localization& localization, const rs::world::PlatformRoutineElement& element) {
    if (!element.stopOffsetNormalized.has_value()) return localization.Text("workspace.dia.platform_default");
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%+.2f", *element.stopOffsetNormalized);
    return ExpandLocalizedText(localization.Text("workspace.dia.element_stop_offset"), {{"{offset}", buffer}});
}

DiaPanelElement MakeElement(const Localization& localization, const rs::world::PlatformRoutineElement& source) {
    DiaPanelElement element;
    element.summary_ = ElementSummary(localization, source);
    element.overwrite_ = !source.runInfoChanges.empty();
    element.disabled_ = !source.enabled;
    element.operation_ = rs::world::DiaActionKey(source.action);
    element.departure_ = source.timeType == rs::world::DiaTimeType::ElapsedFromArrival ? "seconds" : "time";
    element.seconds_ = FormatDiaSeconds(source.dwellSeconds);
    for (const rs::world::DiaTimeOfDay& time : source.departureTimes) {
        element.times_.push_back({"", FormatDiaTime(time), {}});
    }
    element.stopPosition_ = StopPositionText(localization, source);
    element.stopCustom_ = source.stopOffsetNormalized.has_value();
    element.stopOffset_ = source.stopOffsetNormalized.value_or(0.0);
    for (const rs::world::RunInfoChange& change : source.runInfoChanges) {
        DiaPanelField field;
        field.label_ = DiaRunInfoFieldLabel(localization, change.field);
        field.draft_ = change.value;
        field.key_ = static_cast<int>(change.field);
        element.overwrites_.push_back(std::move(field));
    }
    return element;
}

struct LayerSpec {
    std::string name;
    std::string kind;
    bool tag = false;
    bool deletable = false;
    int routineKey = rs::world::kCommonRoutineLayerKey;
    rs::world::Guid formationId = rs::world::NilGuid();
};

DiaPanelLayer MakeLayer(const Localization& localization, LayerSpec spec, const std::vector<rs::world::PlatformRoutineElement>& routine) {
    DiaPanelLayer layer;
    layer.name_ = std::move(spec.name);
    layer.kind_ = std::move(spec.kind);
    layer.deletable_ = spec.deletable;
    layer.reorderable_ = spec.tag;
    layer.routineKey_ = spec.routineKey;
    layer.formationId_ = spec.formationId;
    bool nextFound = false;
    for (const rs::world::PlatformRoutineElement& source : routine) {
        DiaPanelElement element = MakeElement(localization, source);
        if (source.enabled && !nextFound) {
            element.next_ = nextFound = true;
        }
        layer.elements_.push_back(std::move(element));
    }
    return layer;
}

DiaPanelTarget MakeTarget(const DiaPanelBuildInput& input, const rs::world::PlatformStopInfo& platform,
                          std::string breadcrumb, int sceneIndex) {
    DiaPanelTarget target;
    target.breadcrumb_ = std::move(breadcrumb);
    target.doorLeft_ = platform.openDoor[0];
    target.doorRight_ = platform.openDoor[1];
    target.platformId_ = platform.id;
    target.sceneIndex_ = sceneIndex;
    for (const rs::world::PlatformFormationRoutine& entry : platform.formationRoutines) {
        target.layers_.push_back(MakeLayer(input.localization, {FormationName(input, entry.formationId), "formation", false, true,
                                            kDiaFormationLayerKey, entry.formationId},
                                           entry.routine));
    }
    for (const rs::world::PlatformTagRoutine& entry : platform.tagRoutines) {
        target.layers_.push_back(MakeLayer(input.localization, {TagLabel(input, entry.tagId), "tag", true, true,
                                            rs::world::TagRoutineLayerKey(entry.tagId), rs::world::NilGuid()},
                                           entry.routine));
    }
    target.layers_.push_back(MakeLayer(input.localization, {input.localization.Text("workspace.dia.common_layer"), "common", false, false, rs::world::kCommonRoutineLayerKey,
                                        rs::world::NilGuid()},
                                       platform.routine));
    return target;
}

// 駅の番線のうちレールを持つものについて、最初のレールの中点を求め、その平均を返す。
bool StationFlyTarget(const rs::world::TrackGraph& graph, const rs::world::Guid& stationId, DiaPanelListRow& row) {
    float sum[3] = {0.0f, 0.0f, 0.0f};
    int count = 0;
    for (const rs::world::PlatformStopInfo& platform : graph.platforms) {
        if (platform.stationId != stationId) continue;
        for (const rs::world::Guid& edgeId : platform.railEdges) {
            const auto it = graph.edges.find(edgeId);
            if (it == graph.edges.end() || it->second.spline.empty()) continue;
            const rs::core::Vec3& mid = it->second.spline[it->second.spline.size() / 2].pos;
            sum[0] += mid.x;
            sum[1] += mid.y;
            sum[2] += mid.z;
            ++count;
            break;
        }
    }
    if (count == 0) return false;
    row.flyX_ = sum[0] / static_cast<float>(count);
    row.flyY_ = sum[1] / static_cast<float>(count);
    row.flyZ_ = sum[2] / static_cast<float>(count);
    return true;
}

struct SceneRowContext {
    const DiaPanelBuildInput& input;
    DiaPanelPresentation& panel;
    const DiaPanelSceneSource& scene;
    int sceneIndex = 0;
};

// 一覧に行を出すのは、駅に入っている(または1本だけの駅として取り込んだ)停車できる番線だけ。行を出さないものも、ビューポートのカードから
// 開けるように表示対象(targets_)には入れる。
void AddPlatformRow(SceneRowContext& context, const rs::world::PlatformStopInfo& platform,
                    const std::string& parentName, int depth, bool listed) {
    DiaPanelPresentation& panel = context.panel;
    DiaPanelListRow row;
    row.kind_ = "target";
    row.name_ = platform.name;
    row.target_ = static_cast<int>(panel.targets_.size());
    row.gray_ = !platform.stoppable;
    row.draggable_ = true;
    row.depth_ = depth;
    row.id_ = platform.id;
    row.sceneIndex_ = context.sceneIndex;
    if (listed && platform.stoppable) panel.rows_.push_back(std::move(row));
    panel.targets_.push_back(MakeTarget(context.input, platform,
                                        parentName.empty() ? platform.name : parentName + " > " + platform.name,
                                        context.sceneIndex));
}

void AddPointRow(SceneRowContext& context, const dia_builder::PointEntry& point, const std::string& stationName,
                 int depth, bool listed) {
    DiaPanelPresentation& panel = context.panel;
    DiaPanelListRow row;
    row.kind_ = "target";
    row.point_ = true;
    row.name_ = dia_builder::PointDisplayName(*point.node, context.input.localization);
    row.target_ = static_cast<int>(panel.targets_.size());
    row.gray_ = dia_builder::PointIsUnset(*point.node);
    row.draggable_ = true;
    row.depth_ = depth;
    row.id_ = point.id;
    row.sceneIndex_ = context.sceneIndex;
    const std::string breadcrumb = (stationName.empty() ? context.input.localization.Text("workspace.dia.unassigned") : stationName) + " > " + row.name_;
    if (listed) panel.rows_.push_back(std::move(row));
    panel.targets_.push_back(dia_builder::MakeBranchTarget(context.input, *context.scene.graph, point, breadcrumb,
                                                          context.sceneIndex));
}

// 停車できて、レールを持つ番線が1つでもあるか。
bool HasStoppablePlatformWithRail(const rs::world::TrackGraph& graph, const rs::world::Guid& stationId) {
    return std::any_of(graph.platforms.begin(), graph.platforms.end(), [&stationId](const rs::world::PlatformStopInfo& platform) {
        return platform.stationId == stationId && platform.stoppable && !platform.railEdges.empty();
    });
}

void AddScene(SceneRowContext& context, bool showSceneRow) {
    DiaPanelPresentation& panel = context.panel;
    const rs::world::TrackGraph& graph = *context.scene.graph;
    if (showSceneRow) {
        DiaPanelListRow row;
        row.kind_ = "scene";
        row.name_ = context.scene.name;
        row.sceneIndex_ = context.sceneIndex;
        panel.rows_.push_back(std::move(row));
    }
    const int stationDepth = showSceneRow ? 1 : 0;
    const std::vector<dia_builder::PointEntry> points = dia_builder::SortedPoints(graph);
    std::vector<rs::world::Guid> shownStations;
    for (const rs::world::StationInfo& station : graph.stations) {
        // 取り込んだ駅(sourceAddressを持つ)のうち、停車できる番線にレールが無いものは出さない。
        // 手動で作った駅(sourceAddressが空)は、番線が空でも出す。
        if (!station.sourceAddress.empty() && !HasStoppablePlatformWithRail(graph, station.id)) continue;
        DiaPanelListRow row;
        row.kind_ = "station";
        row.name_ = station.name;
        row.depth_ = stationDepth;
        row.id_ = station.id;
        row.sceneIndex_ = context.sceneIndex;
        row.hasFlyTarget_ = StationFlyTarget(graph, station.id, row);
        panel.rows_.push_back(std::move(row));
        shownStations.push_back(station.id);
        for (const rs::world::PlatformStopInfo& platform : graph.platforms) {
            if (platform.stationId == station.id) AddPlatformRow(context, platform, station.name, stationDepth + 1, true);
        }
        for (const dia_builder::PointEntry& point : points) {
            if (point.node->pointStationId == station.id) AddPointRow(context, point, station.name, stationDepth + 1, true);
        }
    }
    for (const rs::world::PlatformStopInfo& platform : graph.platforms) {
        const bool known = !rs::world::GuidIsNil(platform.stationId) &&
                           std::any_of(graph.stations.begin(), graph.stations.end(),
                                       [&platform](const rs::world::StationInfo& station) { return station.id == platform.stationId; });
        // 番線が1本だけの駅は取り込みで駅を作らず、駅名の番線として持つ(stationAddressを持つ)。これは駅として一覧に出す。
        if (!known) {
            AddPlatformRow(context, platform, showSceneRow ? context.scene.name : std::string(), stationDepth,
                           !platform.stationAddress.empty());
        }
    }
    // 所属駅がない分岐と、一覧に出ていない駅(消えた駅など)を指す分岐は、一覧には出さず表示対象にだけ入れる。
    for (const dia_builder::PointEntry& point : points) {
        const rs::world::Guid& stationId = point.node->pointStationId;
        const bool known = !rs::world::GuidIsNil(stationId) &&
                           std::find(shownStations.begin(), shownStations.end(), stationId) != shownStations.end();
        if (!known) AddPointRow(context, point, std::string(), stationDepth, false);
    }
}

bool SameRow(const DiaPanelListRow& left, const DiaPanelListRow& right) {
    return left.kind_ == right.kind_ && left.sceneIndex_ == right.sceneIndex_ && left.id_ == right.id_;
}

int FindTarget(const DiaPanelPresentation& panel, const DiaPanelTarget& wanted) {
    for (std::size_t index = 0; index < panel.targets_.size(); ++index) {
        const DiaPanelTarget& candidate = panel.targets_[index];
        // 番線と分岐は別のGuidの空間なので、種類も合わせて見る。
        const bool sameId = wanted.branch_ ? candidate.nodeId_ == wanted.nodeId_ : candidate.platformId_ == wanted.platformId_;
        if (candidate.branch_ == wanted.branch_ && sameId && candidate.sceneIndex_ == wanted.sceneIndex_) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

int FindLayer(const DiaPanelTarget& target, const DiaPanelLayer& wanted) {
    for (std::size_t index = 0; index < target.layers_.size(); ++index) {
        if (target.layers_[index].routineKey_ == wanted.routineKey_ && target.layers_[index].formationId_ == wanted.formationId_) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

// 開いていた条件の行の開閉を戻す(条件の並びの添字で対応づける)。
void CarryConditionsOpen(const DiaPanelLayer& oldLayer, DiaPanelLayer& newLayer) {
    for (std::size_t index = 0; index < newLayer.conditions_.size() && index < oldLayer.conditions_.size(); ++index) {
        newLayer.conditions_[index].open_ = oldLayer.conditions_[index].open_;
    }
}

using routine_list_edit::At;

// 開いていた番線の、要素ごとの発車時刻の開閉を戻す(層のキーで探す)。
void CarryTimesOpen(const DiaPanelTarget& oldTarget, DiaPanelTarget& newTarget) {
    for (const DiaPanelLayer& oldLayer : oldTarget.layers_) {
        const int layerIndex = FindLayer(newTarget, oldLayer);
        if (layerIndex < 0) continue;
        DiaPanelLayer& layer = newTarget.layers_[static_cast<std::size_t>(layerIndex)];
        for (std::size_t element = 0; element < layer.elements_.size() && element < oldLayer.elements_.size(); ++element) {
            layer.elements_[element].timesOpen_ = oldLayer.elements_[element].timesOpen_;
        }
    }
}

} // namespace

namespace dia_builder {

std::string FormationName(const DiaPanelBuildInput& input, const rs::world::Guid& id) {
    for (const DiaPanelFormationName& formation : input.formations) {
        if (formation.id == id) return formation.name;
    }
    return input.localization.Text("workspace.dia.deleted_formation");
}

std::string TagLabel(const DiaPanelBuildInput& input, int tagId) {
    for (const DiaPanelTagName& tag : input.tags) {
        if (tag.id == tagId) return tag.label;
    }
    return input.localization.Text("workspace.dia.deleted_tag");
}

} // namespace dia_builder

DiaPanelPresentation BuildDiaPanelPresentation(const DiaPanelBuildInput& input) {
    DiaPanelPresentation panel;
    panel.SetLocalizedText(input.localization);
    panel.sceneCount_ = static_cast<int>(input.scenes.size());
    panel.activeScene_ = input.activeScene;
    const bool showSceneRow = input.scenes.size() > 1;
    // 元のシーン番号を保ち、表示順だけ現在のシーンを先頭にする。
    std::vector<std::size_t> sceneOrder(input.scenes.size());
    std::iota(sceneOrder.begin(), sceneOrder.end(), std::size_t{0});
    std::stable_partition(sceneOrder.begin(), sceneOrder.end(), [&input](std::size_t index) {
        return static_cast<int>(index) == input.activeScene;
    });
    for (std::size_t index : sceneOrder) {
        if (input.scenes[index].graph == nullptr) continue;
        SceneRowContext context{input, panel, input.scenes[index], static_cast<int>(index)};
        AddScene(context, showSceneRow);
    }
    for (const DiaPanelFormationName& formation : input.formations) {
        panel.layerCatalog_.push_back({formation.name, false, kDiaFormationLayerKey, formation.id});
    }
    for (const DiaPanelTagName& tag : input.tags) {
        panel.layerCatalog_.push_back({tag.label, false, rs::world::TagRoutineLayerKey(tag.id), {}, true});
    }
    panel.RefreshDerived();
    return panel;
}

void CarryOverDiaPanelState(const DiaPanelPresentation& previous, DiaPanelPresentation& next) {
    next.active_ = previous.active_;
    if (!previous.active_) return;
    for (DiaPanelListRow& row : next.rows_) {
        for (const DiaPanelListRow& old : previous.rows_) {
            if (!SameRow(old, row)) continue;
            row.collapsed_ = old.collapsed_;
            break;
        }
    }
    next.RecomputeRowVisibility();
    const DiaPanelTarget* const oldTarget = At(previous.targets_, previous.targetIndex_);
    if (previous.screen_ >= 1 && oldTarget != nullptr) {
        const int targetIndex = FindTarget(next, *oldTarget);
        if (targetIndex >= 0 && next.OpenTarget(targetIndex)) {
            CarryTimesOpen(*oldTarget, next.targets_[static_cast<std::size_t>(targetIndex)]);
            const DiaPanelLayer* const oldLayer = At(oldTarget->layers_, previous.layerIndex_);
            const int layerIndex = oldLayer == nullptr ? -1 : FindLayer(next.targets_[static_cast<std::size_t>(targetIndex)], *oldLayer);
            if (layerIndex >= 0 && next.OpenLayer(layerIndex)) {
                DiaPanelLayer* const layer = next.CurrentLayer();
                if (oldLayer != nullptr && layer != nullptr) CarryConditionsOpen(*oldLayer, *layer);
                // 条件を足した直後は、足した行(末尾)を開いた状態にする。
                if (previous.openLastCondition_ && layer != nullptr && !layer->conditions_.empty()) {
                    for (DiaPanelCondition& condition : layer->conditions_) condition.open_ = false;
                    layer->conditions_.back().open_ = true;
                }
                if (previous.screen_ == 2) next.OpenElement(previous.elementIndex_);
            }
            next.addingLayer_ = previous.addingLayer_;
            next.addingCondition_ = previous.addingCondition_ && next.layerIndex_ >= 0;
            next.addingOverwrite_ = previous.addingOverwrite_ && next.screen_ == 2;
        }
    }
    for (DiaPanelListRow& row : next.rows_) {
        for (const DiaPanelListRow& old : previous.rows_) {
            if (!SameRow(old, row) || !old.editing_) continue;
            row.editing_ = true;
            row.draft_ = old.draft_;
            break;
        }
    }
}

} // namespace rs::app
