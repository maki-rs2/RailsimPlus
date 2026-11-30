#include "SceneStructureKey.h"

#include "../../world/alignment/TrackGraph.h"

namespace rs::app {

namespace {
// 無限に回らないための上限。シーン数がこれを超えることは想定していない。
constexpr size_t kMaxScenes = 256;
}  // namespace

SceneStructureKey MakeSceneStructureKey(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene, size_t activeSceneIndex,
    uint64_t editRevision, uint64_t warpGeneration) {
    SceneStructureKey key;
    key.editRevision = editRevision;
    key.warpGeneration = warpGeneration;
    key.activeSceneIndex = activeSceneIndex;
    for (size_t sceneIndex = 0; sceneIndex < kMaxScenes; ++sceneIndex) {
        const rs::world::TrackGraph* graph = graphForScene(sceneIndex);
        if (graph == nullptr) break;
        key.graphGenerations.push_back(graph->railLinkOverlay.generation);
        key.graphGenerations.push_back(graph->indexGeneration);
    }
    return key;
}

}  // namespace rs::app
