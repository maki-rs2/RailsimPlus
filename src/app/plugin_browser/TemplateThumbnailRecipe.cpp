#include "TemplateThumbnailRecipe.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include "../../core/Math.h"
#include "../../plugins/load/ModelMeshHelpers.h"
#include "../../plugins/schema/PluginTypeTraits.h"
#include "../../world/alignment/TrackGraph.h"
#include "../../world/alignment/TrackTraversal.h"
#include "../plugin_session/Formation.h"
#include "../plugin_session/PluginSession.h"
#include "../plugin_session/RailwayPluginSetResolve.h"
#include "../plugin_session/TrainGroupTemplateParse.h"
#include "../scene/ParsedPluginCache.h"
#include "../scene/TrainPreviewModel.h"
#include "../scene/SceneryTemplateMesh.h"
#include "../../plugins/layout/SceneryTemplateParse.h"
#include "../../plugins/layout/SceneryTemplateResolve.h"

namespace rs::app::plugin_browser {
namespace {

// 先頭車の前(連結面より先)と末尾車の後ろに、軸・台車が乗れる余白を取る長さ[m]。
constexpr double kStraightTrackMarginM = 40.0;

// +Z 向きに進む直線の軌道を1本だけ持つ graph。head は前端(+Z 側)から kStraightTrackMarginM の位置に置く。
struct StraightTrack {
    rs::world::TrackGraph graph;
    rs::world::TrackPosition head;
};

StraightTrack MakeStraightTrack(double trainLengthM) {
    const double edgeLengthM = trainLengthM + 2.0 * kStraightTrackMarginM;
    auto makeSample = [](float z) {
        rs::world::TrackNodeSample sample;
        sample.pos = rs::core::Vec3(0.0f, 0.0f, z);
        sample.tangent = rs::core::Vec3(0.0f, 0.0f, 1.0f);
        sample.up = rs::core::Vec3(0.0f, 1.0f, 0.0f);
        sample.s = z;
        return sample;
    };

    StraightTrack track;
    rs::world::TrackEdge edge;
    edge.guid = rs::world::GenerateGuid();
    edge.nodeA = rs::world::GenerateGuid();
    edge.nodeB = rs::world::GenerateGuid();
    edge.spline = {makeSample(0.0f), makeSample(static_cast<float>(edgeLengthM))};
    track.graph.nodes[edge.nodeA] = rs::world::TrackNode{};
    track.graph.nodes[edge.nodeB] = rs::world::TrackNode{};
    track.head.edge = edge.guid;
    track.head.s = trainLengthM + kStraightTrackMarginM;
    track.head.direction = +1;
    track.graph.edges[edge.guid] = std::move(edge);
    return track;
}

// 編成テンプレートの車両を、読めたものだけ FormationCar にする(連結位置は FormationCarへ積むのと同じ def.trainInfo)。
std::vector<FormationCar> LoadTemplateCars(const TrainGroupTemplateParseResult& parsed, std::stop_token stopToken) {
    std::vector<FormationCar> cars;
    for (const FormationCarSpec& spec : parsed.cars) {
        if (stopToken.stop_requested()) return {};
        const std::string folder = ResolveTrainCarFolder(parsed.installRootUtf8, spec);
        if (folder.empty()) continue;
        PluginSession session;
        GetParsedPluginCache().LoadInto(session, folder);
        if (!session.plugin.ok || session.plugin.def.header.type != rs::legacy_pi::PluginType::Train) continue;

        FormationCar car;
        car.folderUtf8 = folder;
        car.reversed = spec.reverse;
        car.frontLimit = session.plugin.def.trainInfo.frontLimit;
        car.tailLimit = session.plugin.def.trainInfo.tailLimit;
        car.switchOptions = spec.switchOptions;
        cars.push_back(std::move(car));
    }
    return cars;
}

} // namespace

ThumbnailRecipeResult BuildTrainTemplateRecipe(const std::string& templatePathUtf8, const std::string& pluginRootUtf8,
                                               std::uint32_t width, std::uint32_t height,
                                               std::stop_token stopToken) {
    ThumbnailRecipeResult result;
    const TrainGroupTemplateParseResult parsed = ParseTrainGroupTemplateFile(templatePathUtf8, pluginRootUtf8);
    if (!parsed.ok) return result;

    const std::vector<FormationCar> cars = LoadTemplateCars(parsed, stopToken);
    if (cars.empty() || stopToken.stop_requested()) return result;

    double trainLengthM = 0.0;
    for (const FormationCar& car : cars) trainLengthM += car.frontLimit - car.tailLimit;
    const StraightTrack track = MakeStraightTrack(trainLengthM);

    // 配置前のプレビューと同じ結合・軸/台車の解決を使う。
    TrainPreviewModel model;
    model.Update(cars, cars.size());
    if (model.DrawnCarCount() == 0 || stopToken.stop_requested()) return result;
    const std::vector<rs::core::Mat4> worlds = model.SolveWorlds(cars, track.head, track.graph);

    result.mesh = model.Mesh();
    rs::legacy_plugin::BakeStaticPartWorlds(result.mesh, worlds);
    if (result.mesh.Empty()) return result;
    FillThumbnailCamera(result, ThumbnailView::TrainTemplate, width, height);
    result.ok = true;
    return result;
}

ThumbnailRecipeResult BuildRailTemplateRecipe(const std::string& templatePathUtf8, const std::string& pluginRootUtf8,
                                              std::uint32_t width, std::uint32_t height,
                                              std::stop_token stopToken) {
    const RailwayPluginSetResolveResult resolved = ResolveRailwayPluginSetFile(templatePathUtf8, pluginRootUtf8);
    if (!resolved.ok) return {};
    return BuildLayingSetRecipe(resolved.folders, std::nullopt, ThumbnailView::RailTemplate, width, height,
                                stopToken, resolved.track.LayingTrackCount(), resolved.track.trackInterval);
}

ThumbnailRecipeResult BuildSceneryTemplateRecipe(const std::string& templatePathUtf8,
    const std::vector<std::string>& pluginRoots, std::uint32_t width, std::uint32_t height,
    std::stop_token stopToken) {
    ThumbnailRecipeResult result;
    const rs::legacy_layout::SceneryTemplateParseResult parsed =
        rs::legacy_layout::ParseSceneryTemplateFile(templatePathUtf8, pluginRoots);
    if (!parsed.ok || stopToken.stop_requested()) return result;
    result.mesh = BuildSceneryTemplateMesh(rs::legacy_layout::ResolveSceneryTemplate(parsed.def, parsed.roots), stopToken);
    if (result.mesh.Empty() || stopToken.stop_requested()) return result;
    FillThumbnailCamera(result, ThumbnailView::SceneryTemplate, width, height);
    result.ok = true;
    return result;
}

} // namespace rs::app::plugin_browser
