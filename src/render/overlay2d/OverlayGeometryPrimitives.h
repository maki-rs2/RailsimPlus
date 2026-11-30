//
// OverlayGeometryPrimitives.h - 画面上の点の列を、線・塗り・文字の頂点へ展開する部品
//
// 3Dの点を投影する側(OverlayGeometryBuilder)と、画面座標の図形を展開する側の両方が使う。
//
#pragma once

#include <cstdint>
#include <vector>

#include "../../core/DebugDraw.h"
#include "GlyphInfo.h"
#include "OverlayGeometryTypes.h"

namespace rs::render {

namespace overlay_geometry {

// 線分の長さがこれ以下なら向きを持たない(つなぎ目の計算から外す)。
inline constexpr float kMinSegmentLengthPx = 1.0e-4f;
// ミターの長さが線の半幅のこの倍を超えたら、角を切り落とす。
inline constexpr float kMiterLimit = 4.0f;

// 画面上の点。ndcZは奥行きの判定、viewDistanceは距離による減衰に使う。
struct ScreenPoint { float x; float y; float ndcZ; float viewDistance; };
struct Vec2 { float x; float y; };

uint32_t ApplyAlpha(uint32_t color, float scale);
// カメラからの距離に応じた太さ・不透明度の倍率(基準距離より遠いほど小さく、下限で止まる)。
float DistanceAttenuation(float distance, const OverlayGeometryConfig& config);
// styleが距離で減衰するときの倍率(しないときは1)。
float Attenuation(const ScreenPoint& point, const rs::core::DebugStyle& style, const OverlayGeometryConfig& config);
// 折れ線を太さのある帯にする。角はミター、きつい角は切り落とす。
void ExpandPolyline(std::vector<OverlayVertex>& output, const std::vector<ScreenPoint>& points, bool closed,
                    const rs::core::DebugStyle& style, const OverlayGeometryConfig& config);
// centerから各辺へ扇形に三角形を張って、凸多角形を塗る。
void AddFilledPolygon(std::vector<OverlayVertex>& output, const std::vector<ScreenPoint>& points,
                      const ScreenPoint& center, const rs::core::DebugStyle& style,
                      const OverlayGeometryConfig& config);
std::vector<ScreenPoint> MakeCircle(const ScreenPoint& center, float radiusPx, uint32_t segments);
// 左上(x, y)からグリフ1文字分の四角形を足す。
void AddTextQuad(std::vector<OverlayTextVertex>& output, float x, float y, const ScreenPoint& anchor,
                 const GlyphInfo& glyph, uint32_t color);

} // namespace overlay_geometry
} // namespace rs::render
