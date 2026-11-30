//
// OverlayGeometryPrimitives.cpp - 画面上の点の列を、線・塗り・文字の頂点へ展開する部品
//
#include "OverlayGeometryPrimitives.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>


namespace rs::render::overlay_geometry {
namespace {


Vec2 Subtract(const ScreenPoint& a, const ScreenPoint& b) { return {a.x - b.x, a.y - b.y}; }
float Length(const Vec2& value) { return std::hypot(value.x, value.y); }
Vec2 Normalize(const Vec2& value) {
    const float length = Length(value);
    if (length <= kMinSegmentLengthPx) return {};
    return {value.x / length, value.y / length};
}
Vec2 Perpendicular(const Vec2& value) { return {-value.y, value.x}; }
float Dot(const Vec2& a, const Vec2& b) { return a.x * b.x + a.y * b.y; }


float DashPeriodPx(const rs::core::DebugStyle& style) {
    if (style.dash == rs::core::DebugDashStyle::Solid) return 0.0f;
    return std::max(style.dashPeriodPx, 0.0f);
}

float DashDuty(const rs::core::DebugStyle& style, const OverlayGeometryConfig& config) {
    if (style.dash == rs::core::DebugDashStyle::Solid) return 1.0f;
    const float duty = std::clamp(config.dashDutyCycle, 0.0f, 1.0f);
    return style.dash == rs::core::DebugDashStyle::Dotted ? duty * 0.5f : duty;
}


// 1本の線の頂点で共通の値(破線の周期・比率)。頂点ごとに求め直さない。
struct LineDash {
    float periodPx = 0.0f;
    float duty = 1.0f;
};

LineDash MakeLineDash(const rs::core::DebugStyle& style, const OverlayGeometryConfig& config) {
    return {DashPeriodPx(style), DashDuty(style, config)};
}

OverlayVertex MakeVertex(float x, float y, const ScreenPoint& point, float acrossWidth,
                         float alongPx, uint32_t color, const LineDash& dash) {
    return {x, y, point.ndcZ, acrossWidth, alongPx, dash.periodPx, dash.duty, color};
}

OverlayVertex MakeVertex(float x, float y, const ScreenPoint& point, float acrossWidth,
                         float alongPx, uint32_t color, const rs::core::DebugStyle& style,
                         const OverlayGeometryConfig& config) {
    return MakeVertex(x, y, point, acrossWidth, alongPx, color, MakeLineDash(style, config));
}

void AddQuad(std::vector<OverlayVertex>& output, const ScreenPoint& a, const ScreenPoint& b,
             const Vec2& offsetA, const Vec2& offsetB, float alongA, float alongB,
             const rs::core::DebugStyle& style, const OverlayGeometryConfig& config, const LineDash& dash) {
    const float scaleA = Attenuation(a, style, config);
    const float scaleB = Attenuation(b, style, config);
    const uint32_t colorA = ApplyAlpha(style.color, scaleA);
    const uint32_t colorB = scaleB == scaleA ? colorA : ApplyAlpha(style.color, scaleB);
    const Vec2 scaledOffsetA = {offsetA.x * scaleA, offsetA.y * scaleA};
    const Vec2 scaledOffsetB = {offsetB.x * scaleB, offsetB.y * scaleB};
    const OverlayVertex aPlus = MakeVertex(a.x + scaledOffsetA.x, a.y + scaledOffsetA.y, a, 1.0f, alongA, colorA, dash);
    const OverlayVertex bMinus = MakeVertex(b.x - scaledOffsetB.x, b.y - scaledOffsetB.y, b, -1.0f, alongB, colorB, dash);
    const OverlayVertex vertices[6] = {
        aPlus,
        MakeVertex(a.x - scaledOffsetA.x, a.y - scaledOffsetA.y, a, -1.0f, alongA, colorA, dash),
        bMinus,
        aPlus,
        bMinus,
        MakeVertex(b.x + scaledOffsetB.x, b.y + scaledOffsetB.y, b, 1.0f, alongB, colorB, dash),
    };
    output.insert(output.end(), std::begin(vertices), std::end(vertices));
}

void AddBevel(std::vector<OverlayVertex>& output, const ScreenPoint& point, const Vec2& previous,
              const Vec2& next, float alongPx, const rs::core::DebugStyle& style,
              const OverlayGeometryConfig& config, const LineDash& dash) {
    const uint32_t color = ApplyAlpha(style.color, Attenuation(point, style, config));
    const OverlayVertex center = MakeVertex(point.x, point.y, point, 0.0f, alongPx, color, dash);
    const OverlayVertex vertices[6] = {
        center, MakeVertex(point.x + previous.x, point.y + previous.y, point, 1.0f, alongPx, color, dash),
        MakeVertex(point.x + next.x, point.y + next.y, point, 1.0f, alongPx, color, dash),
        center, MakeVertex(point.x - next.x, point.y - next.y, point, -1.0f, alongPx, color, dash),
        MakeVertex(point.x - previous.x, point.y - previous.y, point, -1.0f, alongPx, color, dash),
    };
    output.insert(output.end(), std::begin(vertices), std::end(vertices));
}

// ExpandPolyline の作業用の配列。線1本ごとに確保し直さず使い回す(描画はメインスレッドだけ)。
struct PolylineScratch {
    std::vector<Vec2> directions;
    std::vector<Vec2> starts;
    std::vector<Vec2> ends;
    std::vector<float> lengths;
    std::vector<float> along;
    std::vector<unsigned char> bevel;
};

PolylineScratch& Scratch() {
    static PolylineScratch scratch;
    return scratch;
}

} // namespace

uint32_t ApplyAlpha(uint32_t color, float scale) {
    const uint32_t alpha = (color >> 24u) & 0xFFu;
    const uint32_t adjusted = static_cast<uint32_t>(std::lround(
        static_cast<float>(alpha) * std::clamp(scale, 0.0f, 1.0f)));
    return (color & 0x00FFFFFFu) | (std::min(adjusted, 255u) << 24u);
}

float Attenuation(const ScreenPoint& point, const rs::core::DebugStyle& style,
                  const OverlayGeometryConfig& config) {
    if (!style.distanceAttenuation) return 1.0f;
    return DistanceAttenuation(point.viewDistance, config);
}

float DistanceAttenuation(float distance, const OverlayGeometryConfig& config) {
    if (config.attenuationReferenceDistance <= 0.0f) return 1.0f;
    const float scale = config.attenuationReferenceDistance / std::max(distance, 1.0f);
    return std::clamp(scale, config.attenuationMinScale, 1.0f);
}

void ExpandPolyline(std::vector<OverlayVertex>& output, const std::vector<ScreenPoint>& points,
                    bool closed, const rs::core::DebugStyle& style,
                    const OverlayGeometryConfig& config) {
    if (points.size() < 2 || style.widthPx <= 0.0f) return;
    const size_t pointCount = points.size();
    const size_t segmentCount = closed ? pointCount : pointCount - 1;
    PolylineScratch& scratch = Scratch();
    std::vector<Vec2>& directions = scratch.directions;
    std::vector<Vec2>& starts = scratch.starts;
    std::vector<Vec2>& ends = scratch.ends;
    std::vector<float>& lengths = scratch.lengths;
    std::vector<float>& along = scratch.along;
    std::vector<unsigned char>& bevel = scratch.bevel;
    directions.resize(segmentCount);
    starts.resize(segmentCount);
    ends.resize(segmentCount);
    lengths.resize(segmentCount);
    along.assign(pointCount, 0.0f);
    bevel.assign(pointCount, 0);
    const float halfWidth = style.widthPx * 0.5f;
    const LineDash dash = MakeLineDash(style, config);

    for (size_t segment = 0; segment < segmentCount; ++segment) {
        const size_t next = (segment + 1) % pointCount;
        directions[segment] = Normalize(Subtract(points[next], points[segment]));
        lengths[segment] = Length(Subtract(points[next], points[segment]));
        const Vec2 normal = Perpendicular(directions[segment]);
        starts[segment] = {normal.x * halfWidth, normal.y * halfWidth};
        ends[segment] = starts[segment];
        if (segment + 1 < pointCount) along[segment + 1] = along[segment] + lengths[segment];
    }

    const size_t firstJoin = closed ? 0 : 1;
    const size_t endJoin = closed ? pointCount : pointCount - 1;
    for (size_t point = firstJoin; point < endJoin; ++point) {
        const size_t previous = (point + segmentCount - 1) % segmentCount;
        const size_t next = point % segmentCount;
        if (lengths[previous] <= kMinSegmentLengthPx ||
            lengths[next] <= kMinSegmentLengthPx) {
            continue;
        }
        const Vec2 previousNormal = Perpendicular(directions[previous]);
        const Vec2 nextNormal = Perpendicular(directions[next]);
        const Vec2 miterDirection = Normalize({previousNormal.x + nextNormal.x,
                                                previousNormal.y + nextNormal.y});
        const float denominator = Dot(miterDirection, nextNormal);
        const float miterLength = std::fabs(denominator) > kMinSegmentLengthPx
                                      ? halfWidth / denominator : kMiterLimit * halfWidth + 1.0f;
        if (std::fabs(miterLength) <= kMiterLimit * halfWidth) {
            const Vec2 miter = {miterDirection.x * miterLength, miterDirection.y * miterLength};
            ends[previous] = miter;
            starts[next] = miter;
        } else {
            bevel[point] = 1;
        }
    }

    output.reserve(output.size() + segmentCount * 6);
    for (size_t segment = 0; segment < segmentCount; ++segment) {
        if (lengths[segment] <= kMinSegmentLengthPx) continue;
        const size_t next = (segment + 1) % pointCount;
        const float alongEnd = closed && next == 0
                                   ? along[segment] + lengths[segment]
                                   : along[next];
        AddQuad(output, points[segment], points[next], starts[segment], ends[segment], along[segment],
                alongEnd, style, config, dash);
    }
    for (size_t point = firstJoin; point < endJoin; ++point) {
        if (!bevel[point]) continue;
        const size_t previous = (point + segmentCount - 1) % segmentCount;
        const size_t next = point % segmentCount;
        AddBevel(output, points[point], ends[previous], starts[next], along[point], style, config, dash);
    }
}

void AddFilledPolygon(std::vector<OverlayVertex>& output, const std::vector<ScreenPoint>& points,
                      const ScreenPoint& center, const rs::core::DebugStyle& style,
                      const OverlayGeometryConfig& config) {
    const uint32_t color = ApplyAlpha(style.color, Attenuation(center, style, config));
    float alongPx = 0.0f;
    for (size_t point = 0; point < points.size(); ++point) {
        const size_t next = (point + 1) % points.size();
        const float edgeLength = Length(Subtract(points[next], points[point]));
        const OverlayVertex vertices[3] = {
            MakeVertex(center.x, center.y, center, 0.0f, 0.0f, color, style, config),
            MakeVertex(points[point].x, points[point].y, points[point], 0.0f, alongPx, color, style, config),
            MakeVertex(points[next].x, points[next].y, points[next], 0.0f, alongPx + edgeLength, color, style, config),
        };
        output.insert(output.end(), std::begin(vertices), std::end(vertices));
        alongPx += edgeLength;
    }
}

std::vector<ScreenPoint> MakeCircle(const ScreenPoint& center, float radiusPx, uint32_t segments) {
    std::vector<ScreenPoint> points;
    points.reserve(segments);
    for (uint32_t segment = 0; segment < segments; ++segment) {
        const float angle = (2.0f * std::numbers::pi_v<float>) * static_cast<float>(segment) /
                            static_cast<float>(segments);
        points.push_back({center.x + std::cos(angle) * radiusPx,
                          center.y + std::sin(angle) * radiusPx, center.ndcZ, center.viewDistance});
    }
    return points;
}

void AddTextQuad(std::vector<OverlayTextVertex>& output, float x, float y, const ScreenPoint& anchor,
                 const GlyphInfo& glyph, uint32_t color) {
    const float right = x + glyph.widthPx;
    const float bottom = y + glyph.heightPx;
    const OverlayTextVertex topLeft = {x, y, anchor.ndcZ, glyph.u0, glyph.v0, color};
    const OverlayTextVertex topRight = {right, y, anchor.ndcZ, glyph.u1, glyph.v0, color};
    const OverlayTextVertex bottomRight = {right, bottom, anchor.ndcZ, glyph.u1, glyph.v1, color};
    const OverlayTextVertex bottomLeft = {x, bottom, anchor.ndcZ, glyph.u0, glyph.v1, color};
    const OverlayTextVertex vertices[6] = {
        topLeft, topRight, bottomRight,
        topLeft, bottomRight, bottomLeft,
    };
    output.insert(output.end(), std::begin(vertices), std::end(vertices));
}

} // namespace rs::render::overlay_geometry
