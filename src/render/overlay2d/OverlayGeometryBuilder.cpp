#include "OverlayGeometryBuilder.h"
#include "OverlayGeometryPrimitives.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>

namespace rs::render {
namespace {

using namespace overlay_geometry;

constexpr float kMinClipW = 1.0e-5f;
constexpr uint32_t kMinCircleSegments = 12;
constexpr uint32_t kMaxCircleSegments = 96;

struct ClipPoint { float x; float y; float z; float w; };

ClipPoint TransformToClip(const rs::core::Vec3& point, const rs::core::Mat4& viewProj) {
    const float input[4] = {point.x, point.y, point.z, 1.0f};
    float output[4] = {};
    rs::core::TransformPoint4(viewProj, input, output);
    return {output[0], output[1], output[2], output[3]};
}

ClipPoint Interpolate(const ClipPoint& a, const ClipPoint& b, float t) {
    return {std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t),
            std::lerp(a.z, b.z, t), std::lerp(a.w, b.w, t)};
}

bool ClipToNear(ClipPoint& a, ClipPoint& b) {
    const bool aVisible = a.w > kMinClipW;
    const bool bVisible = b.w > kMinClipW;
    if (!aVisible && !bVisible) return false;
    if (aVisible && bVisible) return true;
    const float t = std::clamp((kMinClipW - a.w) / (b.w - a.w), 0.0f, 1.0f);
    const ClipPoint clipped = Interpolate(a, b, t);
    if (aVisible) b = clipped;
    else a = clipped;
    return true;
}

ScreenPoint ToScreen(const ClipPoint& point, const OverlayGeometryConfig& config) {
    const float ndcX = point.x / point.w;
    const float ndcY = point.y / point.w;
    return {(ndcX * 0.5f + 0.5f) * static_cast<float>(config.width),
            (1.0f - (ndcY * 0.5f + 0.5f)) * static_cast<float>(config.height),
            point.z / point.w, std::fabs(point.w)};
}

bool ProjectVisible(const rs::core::Vec3& point, const rs::core::Mat4& viewProj,
                    const OverlayGeometryConfig& config, ScreenPoint& output) {
    const ClipPoint clip = TransformToClip(point, viewProj);
    if (clip.w <= kMinClipW) return false;
    output = ToScreen(clip, config);
    return true;
}

// 線分の両端が画面の同じ側の外にあれば、線分は丸ごと画面の外にある。太さ・ミター・縁のぼかしではみ出す分を
// 余白(ピクセル)として見込む。
bool IsSegmentOffScreen(const ClipPoint& a, const ClipPoint& b, float marginPx,
                        const OverlayGeometryConfig& config) {
    const float marginX = marginPx * 2.0f / static_cast<float>(config.width);
    const float marginY = marginPx * 2.0f / static_cast<float>(config.height);
    const float limitAX = a.w * (1.0f + marginX), limitBX = b.w * (1.0f + marginX);
    const float limitAY = a.w * (1.0f + marginY), limitBY = b.w * (1.0f + marginY);
    return (a.x > limitAX && b.x > limitBX) || (a.x < -limitAX && b.x < -limitBX) ||
           (a.y > limitAY && b.y > limitBY) || (a.y < -limitAY && b.y < -limitBY);
}

void ExpandWorldPolyline(std::vector<OverlayVertex>& output, const rs::core::DebugPolyline& line,
                         const rs::core::Mat4& viewProj, const OverlayGeometryConfig& config) {
    // 作業用の配列は線ごとに確保し直さず使い回す(描画はメインスレッドだけ)。
    static std::vector<ScreenPoint> run;
    run.clear();
    // 破線は線の始点からの距離で位相が決まる。途中を捨てると位相がずれて点滅するので、実線だけ捨てる。
    const bool cullOffScreen = line.style.dash == rs::core::DebugDashStyle::Solid;
    const float marginPx = line.style.widthPx * kMiterLimit * 0.5f + config.aaSmoothingWidthPx + 2.0f;
    const size_t segmentCount = line.closed ? line.points.size() : line.points.size() - 1;
    // 各点の変換は1回だけにする。線分の終点の変換を、次の線分の始点に使い回す。
    const ClipPoint first = TransformToClip(line.points[0], viewProj);
    ClipPoint nextStart = first;
    for (size_t segment = 0; segment < segmentCount; ++segment) {
        const size_t endIndex = (segment + 1) % line.points.size();
        ClipPoint a = nextStart;
        ClipPoint b = endIndex == 0 ? first : TransformToClip(line.points[endIndex], viewProj);
        nextStart = b;
        if (!ClipToNear(a, b) || (cullOffScreen && IsSegmentOffScreen(a, b, marginPx, config))) {
            if (run.size() >= 2) ExpandPolyline(output, run, false, line.style, config);
            run.clear();
            continue;
        }
        const ScreenPoint screenA = ToScreen(a, config);
        const ScreenPoint screenB = ToScreen(b, config);
        if (run.empty()) run.push_back(screenA);
        else if (std::fabs(run.back().x - screenA.x) > kMinSegmentLengthPx ||
                 std::fabs(run.back().y - screenA.y) > kMinSegmentLengthPx) {
            if (run.size() >= 2) ExpandPolyline(output, run, false, line.style, config);
            run.clear();
            run.push_back(screenA);
        }
        run.push_back(screenB);
    }
    if (run.size() >= 2) ExpandPolyline(output, run, line.closed && run.size() == line.points.size(),
                                         line.style, config);
}

// 画面座標の図形は奥行きを持たず、常に手前の出力へ入れる。距離による減衰もしない。
constexpr float kScreenNdcZ = 0.0f;
constexpr float kScreenViewDistance = 1.0f;

ScreenPoint ScreenSpacePoint(const rs::core::Vec2& point) {
    return {point.x, point.y, kScreenNdcZ, kScreenViewDistance};
}

rs::core::DebugStyle ScreenSpaceStyle(rs::core::DebugStyle style) {
    style.distanceAttenuation = false;
    style.depthMode = rs::core::DebugDepthMode::AlwaysOnTop;
    return style;
}

void AddScreenPolyline(OverlayGeometry& geometry, const rs::core::DebugScreenPolyline& line,
                       const OverlayGeometryConfig& config) {
    const rs::core::DebugStyle style = ScreenSpaceStyle(line.style);
    std::vector<ScreenPoint> points;
    points.reserve(line.points.size());
    float centerX = 0.0f, centerY = 0.0f;
    for (const rs::core::Vec2& point : line.points) {
        points.push_back(ScreenSpacePoint(point));
        centerX += point.x;
        centerY += point.y;
    }
    if (line.closed && style.widthPx <= 0.0f) {
        const float count = static_cast<float>(points.size());
        AddFilledPolygon(geometry.alwaysOnTop, points, ScreenSpacePoint({centerX / count, centerY / count}), style,
                         config);
    } else {
        ExpandPolyline(geometry.alwaysOnTop, points, line.closed, style, config);
    }
}

void AddScreenCircle(OverlayGeometry& geometry, const rs::core::DebugScreenCircle& circle,
                     const OverlayGeometryConfig& config) {
    const rs::core::DebugStyle style = ScreenSpaceStyle(circle.style);
    const ScreenPoint center = ScreenSpacePoint(circle.center);
    const std::vector<ScreenPoint> points =
        MakeCircle(center, circle.radiusPx, OverlayGeometryBuilder::CircleSegmentCount(circle.radiusPx));
    if (style.widthPx <= 0.0f) AddFilledPolygon(geometry.alwaysOnTop, points, center, style, config);
    else ExpandPolyline(geometry.alwaysOnTop, points, true, style, config);
}

// 行の高さは、並ぶグリフのベースラインより上(bearingY)と下(height - bearingY)の最大で決める。
void AddScreenText(OverlayGeometry& geometry, const rs::core::DebugScreenText& text,
                   const OverlayGeometryConfig& config, OverlayGeometryBuilder::GlyphProvider& glyphProvider) {
    std::vector<GlyphInfo> glyphs;
    float widthPx = 0.0f, ascentPx = 0.0f, descentPx = 0.0f;
    for (uint32_t codePoint : OverlayGeometryBuilder::DecodeUtf8(text.utf8)) {
        GlyphInfo glyph;
        if (!glyphProvider.GetGlyph(codePoint, glyph)) continue;
        widthPx += glyph.advancePx;
        ascentPx = std::max(ascentPx, glyph.bearingYPx);
        descentPx = std::max(descentPx, glyph.heightPx - glyph.bearingYPx);
        glyphs.push_back(glyph);
    }
    if (glyphs.empty()) return;
    const ScreenPoint anchor = ScreenSpacePoint(text.topLeft);
    if (((text.backgroundColor >> 24u) & 0xFFu) != 0) {
        const float left = text.topLeft.x - text.paddingPx, top = text.topLeft.y - text.paddingPx;
        const float right = text.topLeft.x + widthPx + text.paddingPx;
        const float bottom = text.topLeft.y + ascentPx + descentPx + text.paddingPx;
        rs::core::DebugStyle background = ScreenSpaceStyle(text.style);
        background.color = text.backgroundColor;
        background.widthPx = 0.0f;
        AddFilledPolygon(geometry.alwaysOnTop,
                         {ScreenSpacePoint({left, top}), ScreenSpacePoint({right, top}),
                          ScreenSpacePoint({right, bottom}), ScreenSpacePoint({left, bottom})},
                         ScreenSpacePoint({(left + right) * 0.5f, (top + bottom) * 0.5f}), background, config);
    }
    float penX = text.topLeft.x;
    const float baselineY = text.topLeft.y + ascentPx;
    for (const GlyphInfo& glyph : glyphs) {
        AddTextQuad(geometry.textAlwaysOnTop, penX + glyph.bearingXPx, baselineY - glyph.bearingYPx, anchor, glyph,
                    text.style.color);
        penX += glyph.advancePx;
    }
}

std::vector<OverlayVertex>& OutputFor(OverlayGeometry& geometry, const rs::core::DebugStyle& style) {
    return style.depthMode == rs::core::DebugDepthMode::AlwaysOnTop
               ? geometry.alwaysOnTop : geometry.depthTested;
}

std::vector<OverlayTextVertex>& TextOutputFor(OverlayGeometry& geometry, const rs::core::DebugStyle& style) {
    return style.depthMode == rs::core::DebugDepthMode::AlwaysOnTop ? geometry.textAlwaysOnTop : geometry.textDepthTested;
}

} // namespace

uint32_t OverlayGeometryBuilder::CircleSegmentCount(float radiusPx) {
    const uint32_t requested = static_cast<uint32_t>(std::ceil(std::max(radiusPx, 0.0f) * 0.75f));
    return std::clamp(requested, kMinCircleSegments, kMaxCircleSegments);
}

float OverlayGeometryBuilder::DistanceAttenuation(float distance, const OverlayGeometryConfig& config) {
    return overlay_geometry::DistanceAttenuation(distance, config);
}

OverlayGeometry OverlayGeometryBuilder::Build(const rs::core::DebugDrawList& list,
                                              const rs::core::Mat4& viewProj,
                                              const OverlayGeometryConfig& config,
                                              GlyphProvider* glyphProvider) {
    OverlayGeometry geometry;
    Build(list, viewProj, config, glyphProvider, geometry);
    return geometry;
}

void OverlayGeometryBuilder::Build(const rs::core::DebugDrawList& list, const rs::core::Mat4& viewProj,
                                   const OverlayGeometryConfig& config, GlyphProvider* glyphProvider,
                                   OverlayGeometry& geometry) {
    geometry.depthTested.clear();
    geometry.alwaysOnTop.clear();
    geometry.textDepthTested.clear();
    geometry.textAlwaysOnTop.clear();
    if (config.width == 0 || config.height == 0) return;
    for (const rs::core::DebugPolyline& line : list.Polylines()) {
        ExpandWorldPolyline(OutputFor(geometry, line.style), line, viewProj, config);
    }
    for (const rs::core::DebugCircle& circle : list.Circles()) {
        ScreenPoint center;
        if (!ProjectVisible(circle.center, viewProj, config, center)) continue;
        const std::vector<ScreenPoint> points = MakeCircle(center, circle.radiusPx,
                                                            CircleSegmentCount(circle.radiusPx));
        std::vector<OverlayVertex>& output = OutputFor(geometry, circle.style);
        if (circle.style.widthPx <= 0.0f) {
            AddFilledPolygon(output, points, center, circle.style, config);
        } else {
            ExpandPolyline(output, points, true, circle.style, config);
        }
    }
    for (const rs::core::DebugRect& rect : list.Rects()) {
        ScreenPoint center;
        if (!ProjectVisible(rect.center, viewProj, config, center)) continue;
        const std::vector<ScreenPoint> points = {
            {center.x - rect.halfWidthPx, center.y - rect.halfHeightPx,
             center.ndcZ, center.viewDistance},
            {center.x + rect.halfWidthPx, center.y - rect.halfHeightPx,
             center.ndcZ, center.viewDistance},
            {center.x + rect.halfWidthPx, center.y + rect.halfHeightPx,
             center.ndcZ, center.viewDistance},
            {center.x - rect.halfWidthPx, center.y + rect.halfHeightPx,
             center.ndcZ, center.viewDistance},
        };
        std::vector<OverlayVertex>& output = OutputFor(geometry, rect.style);
        if (rect.style.widthPx <= 0.0f) {
            AddFilledPolygon(output, points, center, rect.style, config);
        } else {
            ExpandPolyline(output, points, true, rect.style, config);
        }
    }
    for (const rs::core::DebugScreenPolyline& line : list.ScreenPolylines()) AddScreenPolyline(geometry, line, config);
    for (const rs::core::DebugScreenCircle& circle : list.ScreenCircles()) AddScreenCircle(geometry, circle, config);
    if (glyphProvider != nullptr) {
        for (const rs::core::DebugScreenText& text : list.ScreenTexts()) AddScreenText(geometry, text, config, *glyphProvider);
        for (const rs::core::DebugText& text : list.Texts()) {
            ScreenPoint anchor;
            if (!ProjectVisible(text.anchor, viewProj, config, anchor)) continue;
            float penX = anchor.x + text.offsetPx.x;
            const float baselineY = anchor.y + text.offsetPx.y;
            std::vector<OverlayTextVertex>& output = TextOutputFor(geometry, text.style);
            for (uint32_t codePoint : DecodeUtf8(text.utf8)) {
                GlyphInfo glyph;
                if (!glyphProvider->GetGlyph(codePoint, glyph)) continue;
                AddTextQuad(output, penX + glyph.bearingXPx, baselineY - glyph.bearingYPx, anchor, glyph,
                            ApplyAlpha(text.style.color, Attenuation(anchor, text.style, config)));
                penX += glyph.advancePx;
            }
        }
    }
}

} // namespace rs::render
