#include "EdgeIndex.h"

#include <algorithm>
#include "IndexGeneration.h"
#include "TrackGraph.h"

namespace rs::world {

void RebuildEdgeIndex(TrackGraph& graph) {
    graph.edgeIndex.clear();
    for (const auto& [edge, blocks] : graph.edgeToBlocks) {
        // FindBlocksOnEdge と同じく、blocksの範囲内の添字が1つでもあるときだけ立てる。
        const bool found = std::any_of(blocks.begin(), blocks.end(),
                                       [&graph](size_t index) { return index < graph.blocks.size(); });
        if (found) graph.edgeIndex[edge] |= kEdgeInBlock;
    }
    for (const auto& [edge, signals] : graph.edgeToSpeedSignals) {
        if (!signals.empty()) graph.edgeIndex[edge] |= kEdgeHasSpeedSignal;
    }
    for (const auto& [edge, platforms] : graph.edgeToPlatforms) {
        if (!platforms.empty()) graph.edgeIndex[edge] |= kEdgeHasPlatform;
    }
    for (const auto& [edge, platform] : graph.edgeToPlatform) {
        (void)platform;
        graph.edgeIndex[edge] |= kEdgeHasStoppablePlatform;
    }
    graph.indexGeneration = NewIndexGeneration();
}

uint8_t EdgeIndexFlags(const TrackGraph& graph, const Guid& edge) {
    const std::unordered_map<Guid, uint8_t, GuidHash>::const_iterator it = graph.edgeIndex.find(edge);
    return it == graph.edgeIndex.end() ? uint8_t{0} : it->second;
}

}  // namespace rs::world
