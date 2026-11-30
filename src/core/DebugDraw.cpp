#include "DebugDraw.h"

namespace rs::core {

void DebugDrawList::Clear() {
    polylines_.clear();
    circles_.clear();
    rects_.clear();
    texts_.clear();
    screenPolylines_.clear();
    screenCircles_.clear();
    screenTexts_.clear();
}

void DebugDrawList::AddLine(const Vec3& a, const Vec3& b, const DebugStyle& style) {
    const Vec3 points[2] = {a, b};
    AddPolyline(points, 2, false, style);
}

void DebugDrawList::AddPolyline(const Vec3* points, size_t count, bool closed,
                                const DebugStyle& style) {
    if (points == nullptr || count < 2) {
        return;
    }
    DebugPolyline value;
    value.points.assign(points, points + count);
    value.closed = closed;
    value.style = style;
    polylines_.push_back(std::move(value));
}

void DebugDrawList::AddCircle(const Vec3& center, float radiusPx, const DebugStyle& style) {
    if (radiusPx > 0.0f) {
        circles_.push_back({center, radiusPx, style});
    }
}

void DebugDrawList::AddRect(const Vec3& center, float halfWidthPx, float halfHeightPx,
                            const DebugStyle& style) {
    if (halfWidthPx > 0.0f && halfHeightPx > 0.0f) {
        rects_.push_back({center, halfWidthPx, halfHeightPx, style});
    }
}

void DebugDrawList::AddText(const Vec3& anchor, const Vec2& offsetPx, std::string_view utf8,
                            const DebugStyle& style) {
    if (utf8.empty()) {
        return;
    }
    // 文字列はUTF-8のまま保持する。
    // グリフ展開は描画層で行う。
    texts_.push_back({anchor, offsetPx, std::string(utf8), style});
}

void DebugDrawList::AddScreenPolyline(const Vec2* points, size_t count, bool closed, const DebugStyle& style) {
    if (points == nullptr || count < 2) return;
    DebugScreenPolyline value;
    value.points.assign(points, points + count);
    value.closed = closed;
    value.style = style;
    screenPolylines_.push_back(std::move(value));
}

void DebugDrawList::AddScreenLine(const Vec2& a, const Vec2& b, const DebugStyle& style) {
    const Vec2 points[2] = {a, b};
    AddScreenPolyline(points, 2, false, style);
}

void DebugDrawList::AddScreenRect(const Vec2& min, const Vec2& max, const DebugStyle& style) {
    const Vec2 points[4] = {min, {max.x, min.y}, max, {min.x, max.y}};
    AddScreenPolyline(points, 4, true, style);
}

void DebugDrawList::AddScreenCircle(const Vec2& center, float radiusPx, const DebugStyle& style) {
    if (radiusPx > 0.0f) screenCircles_.push_back({center, radiusPx, style});
}

void DebugDrawList::AddScreenText(const DebugScreenText& text) {
    if (!text.utf8.empty()) screenTexts_.push_back(text);
}

} // namespace rs::core
