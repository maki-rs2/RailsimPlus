#include "TrackGraphIntegrity.h"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

#include "BlockRegistry.h"
#include "GuidJson.h"
#include "PlatformRegistry.h"
#include "SpeedSignalRegistry.h"
#include "TrackTraversal.h"
#include "RailLinkOverlay.h"
#include "TrackEdge.h"
#include "TrackGraph.h"

namespace rs::world {
namespace {

bool IsMisalignedLink(const TrackGraph& graph, const TrackNode& node, const TrackNode::Link& link) {
    const auto edgeIt = graph.edges.find(link.edge);
    if (edgeIt == graph.edges.end() || edgeIt->second.spline.size() < 2) return false;
    if (link.end < 0 || link.end > 1) return false;
    const TrackEdge& edge = edgeIt->second;
    if (edge.linkNodes[static_cast<size_t>(link.end)] == node.guid) return false;
    const rs::core::Vec3& endpoint = link.end == 0 ? edge.spline.front().pos : edge.spline.back().pos;
    const double dx = static_cast<double>(node.pos.x) - endpoint.x;
    const double dy = static_cast<double>(node.pos.y) - endpoint.y;
    const double dz = static_cast<double>(node.pos.z) - endpoint.z;
    return dx * dx + dy * dy + dz * dz > kLinkEndpointToleranceM * kLinkEndpointToleranceM;
}

template <typename Map>
std::vector<Guid> SortedKeys(const Map& map) {
    std::vector<Guid> keys;
    for (const auto& [key, value] : map) keys.push_back(key);
    std::sort(keys.begin(), keys.end());
    return keys;
}

template <bool kRepair, typename Map>
void CheckMapGuids(Map& map, TrackGraphGuids& used, std::vector<rs::core::LayoutWarning>& warnings) {
    for (const Guid& key : SortedKeys(map)) {
        const Guid guid = map.at(key).guid;
        if (GuidIsNil(guid) || used.contains(guid)) {
            warnings.push_back({"layout.warning.graph.invalid_guid", "TrackGraph " + GuidToHex(guid), false});
            if constexpr (kRepair) {
                Guid replacement;
                do { replacement = GenerateGuid(); } while (used.contains(replacement) || map.contains(replacement));
                typename Map::node_type entry = map.extract(key);
                entry.key() = replacement;
                entry.mapped().guid = replacement;
                map.insert(std::move(entry));
                used.insert(replacement);
            }
        } else {
            used.insert(guid);
        }
    }
}

template <bool kRepair, typename Graph>
std::vector<rs::core::LayoutWarning> CheckRepairableIssues(Graph& graph) {
    std::vector<rs::core::LayoutWarning> warnings;
    TrackGraphGuids used;
    CheckMapGuids<kRepair>(graph.nodes, used, warnings);
    CheckMapGuids<kRepair>(graph.edges, used, warnings);
    const auto checkGuid = [&used, &warnings](auto& guid) {
        if constexpr (kRepair) SanitizeTrackGraphGuid(guid, used, warnings);
        else if (GuidIsNil(guid) || !used.insert(guid).second)
            warnings.push_back({"layout.warning.graph.invalid_guid", "TrackGraph " + GuidToHex(guid), false});
    };
    for (auto& station : graph.stations) checkGuid(station.id);
    for (auto& platform : graph.platforms) checkGuid(platform.id);
    for (auto& block : graph.blocks) checkGuid(block.guid);
    for (auto& signal : graph.speedSignals) checkGuid(signal.guid);

    const auto checkEdges = [&graph, &warnings](auto& edges, const Guid& owner, bool physicalOnly) {
        const auto invalid = [&graph, physicalOnly](const Guid& guid) {
            const auto it = graph.edges.find(guid);
            return it == graph.edges.end() || (physicalOnly && IsCenterlineOnlyEdge(it->second));
        };
        for (const Guid& edge : edges) {
            if (invalid(edge)) warnings.push_back({"layout.warning.graph.invalid_track_reference", "TrackGraph " + GuidToHex(owner) + ": " + GuidToHex(edge), false});
        }
        if constexpr (kRepair) std::erase_if(edges, invalid);
    };
    for (auto& [guid, node] : graph.nodes) {
        const std::array<int, 2> oldActiveIndices = {
            node.LinkIndexOnSide(0, node.activeSlot[0]), node.LinkIndexOnSide(1, node.activeSlot[1])};
        std::array<int, 2> newSlots{0, 0}, counts{0, 0};
        size_t index = 0;
        const auto invalidLink = [&graph, &node](const TrackNode::Link& link) {
            return !graph.edges.contains(link.edge) || IsMisalignedLink(graph, node, link);
        };
        for (const TrackNode::Link& link : node.links) {
            if (invalidLink(link)) warnings.push_back({"layout.warning.graph.invalid_connection", "TrackGraph " + GuidToHex(guid), false});
            else if (link.side >= 0 && link.side <= 1) {
                const size_t side = static_cast<size_t>(link.side);
                if (static_cast<int>(index) == oldActiveIndices[side]) newSlots[side] = counts[side];
                ++counts[side];
            }
            ++index;
        }
        for (const int side : {0, 1}) {
            const size_t s = static_cast<size_t>(side);
            const int slot = node.activeSlot[s];
            if (slot < 0 || slot >= std::max(1, node.LinkCountOnSide(side))) {
                warnings.push_back({"layout.warning.graph.point_out_of_range", "TrackGraph " + GuidToHex(guid), false});
            }
            if constexpr (kRepair) node.activeSlot[s] = newSlots[s];
        }
        if constexpr (kRepair) std::erase_if(node.links, invalidLink);
    }
    for (auto& [guid, edge] : graph.edges) {
        for (auto* node : {&edge.nodeA, &edge.nodeB, &edge.linkNodes[0], &edge.linkNodes[1]}) {
            if (GuidIsNil(*node) || graph.nodes.contains(*node)) continue;
            warnings.push_back({"layout.warning.graph.invalid_connector_reference", "TrackGraph " + GuidToHex(guid) + ": " + GuidToHex(*node), false});
            if constexpr (kRepair) *node = NilGuid();
        }
        checkEdges(edge.trackEdges, guid, false);
    }
    for (auto& platform : graph.platforms) checkEdges(platform.railEdges, platform.id, false);
    for (auto& block : graph.blocks) checkEdges(block.edges, block.guid, true);
    // 空の閉塞は走行で使えず、担当を失った主信号も成立しない。
    if constexpr (kRepair) {
        std::erase_if(graph.blocks, [&warnings](const Block& block) {
            if (!block.edges.empty()) return false;
            warnings.push_back({"layout.warning.graph.empty_block_range", "TrackGraph " + GuidToHex(block.guid), false});
            return true;
        });
        RebuildBlockIndices(graph);
    } else {
        for (const Block& block : graph.blocks)
            if (block.edges.empty()) warnings.push_back({"layout.warning.graph.missing_block_range", "TrackGraph " + GuidToHex(block.guid), false});
    }
    const auto invalidSignal = [&graph](const SpeedSignal& signal) {
        return !graph.edges.contains(signal.edge) ||
               (rs::world::IsBlockBoundarySignal(signal.kind) && OwnerBlock(graph, signal) == nullptr);
    };
    for (const SpeedSignal& signal : graph.speedSignals) {
        if (invalidSignal(signal)) warnings.push_back({"layout.warning.graph.invalid_signal_reference", "TrackGraph " + GuidToHex(signal.guid), false});
    }
    if constexpr (kRepair) std::erase_if(graph.speedSignals, invalidSignal);
    return warnings;
}

} // namespace

void SanitizeTrackGraphGuid(Guid& guid, TrackGraphGuids& used, std::vector<rs::core::LayoutWarning>& warnings) {
    if (!GuidIsNil(guid) && used.insert(guid).second) return;
    const Guid old = guid;
    do { guid = GenerateGuid(); } while (!used.insert(guid).second);
    warnings.push_back({"layout.warning.graph.invalid_guid", "TrackGraph " + GuidToHex(old) + " -> " + GuidToHex(guid), false});
}

std::vector<rs::core::LayoutWarning> SanitizeTrackGraph(TrackGraph& graph) {
    std::vector<rs::core::LayoutWarning> warnings = CheckRepairableIssues<true>(graph);
    RebuildPlatformIndices(graph);
    RebuildBlockIndices(graph);
    RebuildSpeedSignalIndices(graph);
    PruneRailLinkOverlay(graph);
    return warnings;
}

std::vector<rs::core::LayoutWarning> ValidateTrackGraph(const TrackGraph& graph) {
    std::vector<rs::core::LayoutWarning> warnings = CheckRepairableIssues<false>(graph);
    std::unordered_map<Guid, Guid, GuidHash> memberOwners;
    for (const auto& [guid, node] : graph.nodes) {
        if (guid != node.guid) warnings.push_back({"layout.warning.graph.node_guid_mismatch", "TrackGraph " + GuidToHex(guid), false});
        for (const TrackNode::Link& link : node.links) {
            const auto edge = graph.edges.find(link.edge);
            if (link.end < 0 || link.end > 1 || link.side < 0 || link.side > 1) {
                warnings.push_back({"layout.warning.graph.connection_direction_out_of_range", "TrackGraph " + GuidToHex(guid), false});
            } else if (edge != graph.edges.end() && EdgeLinkNode(edge->second, link.end) != guid) {
                warnings.push_back({"layout.warning.graph.endpoint_mismatch", "TrackGraph " + GuidToHex(guid), false});
            }
        }
    }
    for (const auto& [guid, edge] : graph.edges) {
        if (guid != edge.guid) warnings.push_back({"layout.warning.graph.edge_guid_mismatch", "TrackGraph " + GuidToHex(guid), false});
        if (edge.nodeA == edge.nodeB) warnings.push_back({"layout.warning.graph.identical_endpoints", "TrackGraph " + GuidToHex(guid), false});
        if (EdgeLength(edge) <= 0.0) warnings.push_back({"layout.warning.graph.zero_length", "TrackGraph " + GuidToHex(guid), false});
        for (const int end : {0, 1}) {
            const Guid& linkNode = EdgeLinkNode(edge, end);
            const auto node = graph.nodes.find(linkNode);
            if (node == graph.nodes.end() || !std::ranges::any_of(node->second.links, [&](const TrackNode::Link& link) {
                    return link.edge == guid && link.end == end;
                })) warnings.push_back({"layout.warning.graph.unconnected_endpoint", "TrackGraph " + GuidToHex(guid), false});
        }
        if (!IsCenterlineOnlyEdge(edge) && !edge.trackEdges.empty())
            warnings.push_back({"layout.warning.graph.unneeded_centerline_mapping", "TrackGraph " + GuidToHex(guid), false});
        if (!IsCenterlineOnlyEdge(edge)) continue;
        TrackGraphGuids members;
        for (const Guid& member : edge.trackEdges) {
            const auto it = graph.edges.find(member);
            if (member == guid || !members.insert(member).second || it == graph.edges.end() ||
                IsCenterlineOnlyEdge(it->second) || it->second.detachedFromCenterline ||
                !memberOwners.try_emplace(member, guid).second)
                warnings.push_back({"layout.warning.graph.centerline_mismatch", "TrackGraph " + GuidToHex(guid), false});
        }
        // 実レール削除後も中心線の本数・形は凍結するため、member減少は許す。
        if (edge.trackCount < static_cast<int>(members.size()))
            warnings.push_back({"layout.warning.graph.excess_centerline_members", "TrackGraph " + GuidToHex(guid), false});
    }
    for (const SpeedSignal& signal : graph.speedSignals) {
        const auto edge = graph.edges.find(signal.edge);
        if (edge != graph.edges.end() && (signal.s < 0.0 || signal.s > EdgeLength(edge->second)))
            warnings.push_back({"layout.warning.graph.signal_out_of_range", "TrackGraph " + GuidToHex(signal.guid), false});
    }
    return warnings;
}

} // namespace rs::world
