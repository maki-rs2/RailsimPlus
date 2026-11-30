//
// TrainPlacement.cpp
//
#include "TrainPlacement.h"

#include "../../plugins/load/TrainAssembly.h"
#include "../../sim/TrainVehicle.h"
#include "../../world/scene/ScenePlacement.h"
#include "../../world/scene/SceneEntity.h"
#include "../../world/scene/SceneRegistry.h"
#include "../../world/alignment/TrackGraph.h"
#include "../../world/alignment/WarpTraversal.h"

namespace rs::app {
namespace {

// 1つのgraphだけを辿るScene群(warpなし)。
TrainPlacementScenes SingleSceneOnly(const rs::world::TrackGraph& graph, size_t sceneIndex) {
    TrainPlacementScenes scenes;
    scenes.graphForScene = [&graph, sceneIndex](size_t index) -> const rs::world::TrackGraph* {
        return index == sceneIndex ? &graph : nullptr;
    };
    scenes.headSceneIndex = sceneIndex;
    return scenes;
}

const rs::world::WarpLinkTable& WarpLinksOf(const TrainPlacementScenes& scenes) {
    static const rs::world::WarpLinkTable kNoWarp;
    return scenes.warpLinks != nullptr ? *scenes.warpLinks : kNoWarp;
}

}  // namespace

std::vector<CarPlacementInScene> SolveCarPlacementsInScenes(const std::vector<FormationCar>& cars,
                                                            const rs::world::TrackPosition& head,
                                                            const TrainPlacementScenes& scenes) {
    if (cars.empty()) return {};

    std::vector<rs::legacy_plugin::CarSpec> specs;
    specs.reserve(cars.size());
    for (const FormationCar& car : cars) {
        rs::legacy_plugin::CarSpec spec;
        spec.frontLimit = car.frontLimit;
        spec.tailLimit = car.tailLimit;
        spec.reversed = car.reversed;
        specs.push_back(spec);
    }
    const std::vector<rs::legacy_plugin::CarPose> poses = rs::legacy_plugin::SolveTrainHeadsAcrossScenes(
        scenes.graphForScene, WarpLinksOf(scenes), scenes.headSceneIndex, head, specs);

    std::vector<CarPlacementInScene> placements;
    placements.reserve(cars.size());
    for (size_t i = 0; i < cars.size(); ++i) {
        CarPlacementInScene car;
        car.placement.position = poses[i].head;
        car.placement.yawOffsetDeg = rs::world::CarYawOffsetDeg(cars[i].reversed);
        car.sceneIndex = poses[i].sceneIndex;
        car.spansScenes = poses[i].spansScenes;
        placements.push_back(car);
    }
    return placements;
}

std::vector<rs::world::TrackPlacement> SolveCarPlacements(const std::vector<FormationCar>& cars,
                                                          const rs::world::TrackPosition& head,
                                                          const rs::world::TrackGraph& graph) {
    const std::vector<CarPlacementInScene> inScenes =
        SolveCarPlacementsInScenes(cars, head, SingleSceneOnly(graph, 0));
    std::vector<rs::world::TrackPlacement> placements;
    placements.reserve(inScenes.size());
    for (const CarPlacementInScene& car : inScenes) placements.push_back(car.placement);
    return placements;
}

bool CarsFitOnTrackInScenes(const std::vector<FormationCar>& cars, const rs::world::TrackPosition& head,
                            const TrainPlacementScenes& scenes) {
    double totalLengthM = 0.0;
    for (const FormationCar& car : cars) totalLengthM += car.frontLimit - car.tailLimit;
    // atEndは「辿りきれず行き止まりで止まった」ときだけ立つ(ちょうど終端で収まるなら立たない)。
    // warpの端点で相手のSceneへ渡れなかったときも、収まらない扱いにする。
    const rs::world::WarpAdvanceResult tail = rs::world::ChaseBackwardAcrossScenes(
        scenes.graphForScene, WarpLinksOf(scenes), scenes.headSceneIndex, head, totalLengthM);
    return !tail.atEnd && !tail.truncatedAtWarp;
}

bool CarsFitOnTrack(const std::vector<FormationCar>& cars, const rs::world::TrackPosition& head,
                    const rs::world::TrackGraph& graph) {
    return CarsFitOnTrackInScenes(cars, head, SingleSceneOnly(graph, 0));
}

std::vector<rs::world::SceneEntity> BuildTrainInScenes(const std::vector<FormationCar>& cars,
                                                       const rs::world::TrackPosition& head,
                                                       const TrainPlacementScenes& scenes,
                                                       TrainId* groupIdOut) {
    // 読み込めなかった車両は寸法を持たず実体にならないので、置く車両から外す
    // (長さ0なので、残りの車両の位置は外しても変わらない)。
    std::vector<FormationCar> entries;
    entries.reserve(cars.size());
    for (const FormationCar& car : cars) {
        if (!car.unresolved) entries.push_back(car);
    }
    if (entries.empty()) return {};

    const std::vector<CarPlacementInScene> placements = SolveCarPlacementsInScenes(entries, head, scenes);

    // このプロセス内で一意なグルーピングIDを発番する(複数編成の重ね配置を区別するため)。
    const TrainId trainId = rs::world::GenerateGuid();
    if (groupIdOut) *groupIdOut = trainId;

    std::vector<rs::world::SceneEntity> entities;
    entities.reserve(entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        const FormationCar& car = entries[i];

        rs::world::SceneEntity entity;
        entity.folderUtf8 = car.folderUtf8;
        entity.category = rs::world::SceneEntityCategory::Car;
        entity.placement = placements[i].placement;
        entity.reversed = car.reversed;
        entity.switchOptions = car.switchOptions;
        entity.trainId = trainId;
        entity.carOrder = static_cast<int>(i);
        entity.placementSceneIndex = placements[i].sceneIndex;
        entities.push_back(std::move(entity));
    }
    return entities;
}

std::vector<rs::world::SceneEntity> BuildTrainRepeating(const std::vector<FormationCar>& cars,
                                                           const rs::world::TrackPosition& head,
                                                           const rs::world::TrackGraph& graph,
                                                           size_t sceneIndex, TrainId* groupIdOut) {
    return BuildTrainInScenes(cars, head, SingleSceneOnly(graph, sceneIndex), groupIdOut);
}

int PlaceTrainInScenes(rs::world::SceneRegistry& registry, const std::vector<FormationCar>& cars,
                       const rs::world::TrackPosition& head, const TrainPlacementScenes& scenes,
                       TrainId* groupIdOut) {
    std::vector<rs::world::SceneEntity> entities = BuildTrainInScenes(cars, head, scenes, groupIdOut);
    for (rs::world::SceneEntity& entity : entities) registry.AddEntity(entity);
    return static_cast<int>(entities.size());
}

int PlaceTrainRepeating(rs::world::SceneRegistry& registry, const std::vector<FormationCar>& cars,
                          const rs::world::TrackPosition& head,
                          const rs::world::TrackGraph& graph, size_t sceneIndex, TrainId* groupIdOut) {
    return PlaceTrainInScenes(registry, cars, head, SingleSceneOnly(graph, sceneIndex), groupIdOut);
}

} // namespace rs::app
