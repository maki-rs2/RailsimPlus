//
// TrackLayingPreviewColor.h - 敷設プレビュー線の色(3Dのプレビュー線とRmlUiの凡例で共用)
//
// 色の出どころはここだけ。3Dのプレビュー線(app/ui/ViewportOverlayGeometry.cpp)も、
// 凡例も、PreviewColor()から色を作る。
//
#pragma once

#include <cstdint>
#include <string>
#include "../../world/alignment/AlignmentSegment.h"


namespace rs::app {

// 区間の種類ごとのプレビュー線の色。下位バイトからR,G,B,Aの並び。
uint32_t PreviewColor(rs::world::AlignmentSegment::Kind kind);

// packedColor(PreviewColorと同じ並び)を"#RRGGBBAA"の文字列にする(RmlUiのcolor用)。
std::string ToHexRgba(uint32_t packedColor);

} // namespace rs::app
