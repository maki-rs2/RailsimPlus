//
// SceneStructureKey.h - 前方 span を次の tick へ使い回してよいかを決める、シーンの構造の鍵。
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace rs::world {
struct TrackGraph;
}

namespace rs::app {

// 鍵が前の tick と同じなら、線路の構造(edge・node・閉塞・信号・番線・リンクの上書き)と、
// アクティブなシーンが変わっていない。違えば、前の span は使わずに、全走査する。
struct SceneStructureKey {
    // Editor::revision。グラフを編集するたびに、コマンドの実行・Undo・Redo のすべてで進む。
    uint64_t editRevision = 0;
    size_t activeSceneIndex = 0;
    // ワープの表の世代(WarpLinkTable::Generation)。
    uint64_t warpGeneration = 0;
    // シーンごとに、RailLinkOverlay の generation と、edgeIndex の indexGeneration を並べる。
    // シーン数が変わっても、並びの長さが変わるので、違う鍵になる。
    std::vector<uint64_t> graphGenerations;

    bool operator==(const SceneStructureKey&) const = default;
};

// graphForScene が nullptr を返すまでのシーンから、鍵を作る。
SceneStructureKey MakeSceneStructureKey(
    const std::function<const rs::world::TrackGraph*(size_t)>& graphForScene, size_t activeSceneIndex,
    uint64_t editRevision, uint64_t warpGeneration);

}  // namespace rs::app
