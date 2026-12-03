#include "DiaCardCandidates.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <unordered_map>
#include "../../world/alignment/TrackGraph.h"

namespace rs::app::workspace {
namespace {

double DistanceFromCenter(const ClipPoint& clip) { return std::hypot(clip.x / clip.w, clip.y / clip.w); }

bool IsOnScreen(const ClipPoint& clip) {
    return clip.w > kClipFrontMinW && std::abs(clip.x) <= clip.w && std::abs(clip.y) <= clip.w;
}

} // namespace

std::vector<DiaCardCandidate> GroupDiaStationCards(std::vector<DiaCardCandidate> candidates,
                                                  const rs::world::TrackGraph& graph,
                                                  const rs::world::Guid& expandedStation) {
    struct Group { ClipPoint center{0.0, 0.0, 1.0}; std::size_t anchors = 0; std::size_t count = 0; };
    std::unordered_map<rs::world::Guid, Group, rs::world::GuidHash> groups;
    for (const rs::world::StationInfo& station : graph.stations) groups.try_emplace(station.id);
    for (const rs::world::PlatformStopInfo& platform : graph.platforms) {
        const auto group = groups.find(platform.stationId);
        if (group != groups.end()) ++group->second.count;
    }
    for (const DiaCardCandidate& card : candidates) {
        const auto group = groups.find(card.stationId);
        if (group == groups.end() || card.clip.w <= kClipFrontMinW) continue;
        group->second.center.x += card.clip.x / card.clip.w;
        group->second.center.y += card.clip.y / card.clip.w;
        ++group->second.anchors;
    }
    std::erase_if(candidates, [&](const DiaCardCandidate& card) {
        return groups.contains(card.stationId) && card.stationId != expandedStation;
    });
    for (const rs::world::StationInfo& station : graph.stations) {
        const Group& group = groups.at(station.id);
        if (group.anchors == 0) continue;
        const double count = static_cast<double>(group.anchors);
        candidates.push_back({DiaCardKind::Station, station.id, station.name, station.id == expandedStation,
                              {group.center.x / count, group.center.y / count, 1.0}, station.id, group.count});
    }
    return candidates;
}

bool DiaCardSelection::OpenStation(const rs::world::Guid& station) {
    if (expandedStation == station) return false;
    expandedStation = station;
    stationExpansionSeconds = 0.0;
    platforms.clear();
    return true;
}

bool DiaCardSelection::CloseStation() {
    if (expandedStation == rs::world::NilGuid()) return false;
    expandedStation = rs::world::NilGuid();
    stationExpansionSeconds = 0.0;
    return true;
}

double DiaCardSelection::StationExpansion(double durationSeconds) const {
    return durationSeconds > 0.0 ? std::clamp(stationExpansionSeconds / durationSeconds, 0.0, 1.0) : 1.0;
}

std::vector<DiaCardCandidate> ChooseVisibleDiaCards(std::vector<DiaCardCandidate> candidates, std::size_t maxCount) {
    std::erase_if(candidates, [](const DiaCardCandidate& candidate) { return !IsOnScreen(candidate.clip); });
    std::stable_sort(candidates.begin(), candidates.end(), [](const DiaCardCandidate& a, const DiaCardCandidate& b) {
        return DistanceFromCenter(a.clip) < DistanceFromCenter(b.clip);
    });
    if (candidates.size() > maxCount) candidates.resize(maxCount);
    return candidates;
}

bool DiaCardSelection::IsSelected(const rs::world::Guid& id) const {
    return std::find(platforms.begin(), platforms.end(), id) != platforms.end();
}

void DiaCardSelection::SelectInRect(double startX, double startY, double endX, double endY, bool extend) {
    if (!extend) platforms.clear();
    const double left = std::min(startX, endX), right = std::max(startX, endX);
    const double top = std::min(startY, endY), bottom = std::max(startY, endY);
    for (const DiaCardRect& card : cards) {
        if (card.kind == DiaCardKind::Platform && card.right >= left && card.left <= right &&
            card.bottom >= top && card.top <= bottom && !IsSelected(card.id)) {
            platforms.push_back(card.id);
        }
    }
}

std::optional<DiaCardRect> DiaCardSelection::SelectedBounds() const {
    std::optional<DiaCardRect> bounds;
    for (const DiaCardRect& card : cards) {
        if (card.kind != DiaCardKind::Platform || !IsSelected(card.id)) continue;
        if (!bounds.has_value()) bounds = card;
        else {
            bounds->left = std::min(bounds->left, card.left);
            bounds->top = std::min(bounds->top, card.top);
            bounds->right = std::max(bounds->right, card.right);
            bounds->bottom = std::max(bounds->bottom, card.bottom);
        }
    }
    return bounds;
}

} // namespace rs::app::workspace
