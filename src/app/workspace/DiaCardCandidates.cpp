#include "DiaCardCandidates.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rs::app::workspace {
namespace {

double DistanceFromCenter(const ClipPoint& clip) { return std::hypot(clip.x / clip.w, clip.y / clip.w); }

bool IsOnScreen(const ClipPoint& clip) {
    return clip.w > kClipFrontMinW && std::abs(clip.x) <= clip.w && std::abs(clip.y) <= clip.w;
}

} // namespace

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
