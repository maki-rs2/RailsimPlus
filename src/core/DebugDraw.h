#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Math.h"

namespace rs::core {

constexpr uint32_t PackRgba(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha) {
    return static_cast<uint32_t>(red) | (static_cast<uint32_t>(green) << 8u) |
           (static_cast<uint32_t>(blue) << 16u) | (static_cast<uint32_t>(alpha) << 24u);
}

enum class DebugDashStyle { Solid, Dashed, Dotted };
enum class DebugDepthMode { Test, AlwaysOnTop };

struct DebugStyle {
    // 下位バイトから R, G, B, A の並び。
    uint32_t color = 0xFFFFFFFFu;
    float widthPx = 1.0f;
    DebugDashStyle dash = DebugDashStyle::Solid;
    float dashPeriodPx = 12.0f;
    bool distanceAttenuation = true;
    DebugDepthMode depthMode = DebugDepthMode::Test;
    bool operator==(const DebugStyle&) const = default;
};

// 比較は、描画側が前のフレームと同じ中身かを見て、頂点作りを飛ばすのに使う。
struct DebugPolyline {
    std::vector<Vec3> points; bool closed = false; DebugStyle style;
    bool operator==(const DebugPolyline&) const = default;
};
struct DebugCircle {
    Vec3 center; float radiusPx = 1.0f; DebugStyle style;
    bool operator==(const DebugCircle&) const = default;
};
struct DebugRect {
    Vec3 center; float halfWidthPx = 1.0f; float halfHeightPx = 1.0f; DebugStyle style;
    bool operator==(const DebugRect&) const = default;
};
struct DebugText {
    Vec3 anchor; Vec2 offsetPx; std::string utf8; DebugStyle style;
    bool operator==(const DebugText&) const = default;
};

// 画面座標(左上原点のピクセル)で描く図形。奥行きと距離による減衰は持たず、常に3Dの手前に描く。
// 閉じた折れ線は、widthPxが0以下なら凸多角形として塗る(3D基準の円・矩形と同じ取り決め)。
struct DebugScreenPolyline {
    std::vector<Vec2> points; bool closed = false; DebugStyle style;
    bool operator==(const DebugScreenPolyline&) const = default;
};
struct DebugScreenCircle {
    Vec2 center; float radiusPx = 1.0f; DebugStyle style;
    bool operator==(const DebugScreenCircle&) const = default;
};
// topLeftは文字の行の左上。backgroundColorのアルファが0でなければ、文字の外側にpaddingPxの余白をとって背景を塗る。
struct DebugScreenText {
    Vec2 topLeft;
    std::string utf8;
    DebugStyle style;
    uint32_t backgroundColor = 0;
    float paddingPx = 0.0f;
    bool operator==(const DebugScreenText&) const = default;
};

class DebugDrawList {
public:
    void Clear();
    void AddLine(const Vec3& a, const Vec3& b, const DebugStyle& style);
    void AddPolyline(const Vec3* points, size_t count, bool closed, const DebugStyle& style);
    void AddCircle(const Vec3& center, float radiusPx, const DebugStyle& style);
    void AddRect(const Vec3& center, float halfWidthPx, float halfHeightPx, const DebugStyle& style);
    void AddText(const Vec3& anchor, const Vec2& offsetPx, std::string_view utf8, const DebugStyle& style);
    void AddScreenPolyline(const Vec2* points, size_t count, bool closed, const DebugStyle& style);
    void AddScreenLine(const Vec2& a, const Vec2& b, const DebugStyle& style);
    // 左上と右下の角で決まる矩形。widthPxが0以下なら塗り、それ以外は枠。
    void AddScreenRect(const Vec2& min, const Vec2& max, const DebugStyle& style);
    void AddScreenCircle(const Vec2& center, float radiusPx, const DebugStyle& style);
    void AddScreenText(const DebugScreenText& text);
    const std::vector<DebugPolyline>& Polylines() const { return polylines_; }
    const std::vector<DebugCircle>& Circles() const { return circles_; }
    const std::vector<DebugRect>& Rects() const { return rects_; }
    const std::vector<DebugText>& Texts() const { return texts_; }
    const std::vector<DebugScreenPolyline>& ScreenPolylines() const { return screenPolylines_; }
    const std::vector<DebugScreenCircle>& ScreenCircles() const { return screenCircles_; }
    const std::vector<DebugScreenText>& ScreenTexts() const { return screenTexts_; }
    bool operator==(const DebugDrawList&) const = default;
private:
    std::vector<DebugPolyline> polylines_;
    std::vector<DebugCircle> circles_;
    std::vector<DebugRect> rects_;
    std::vector<DebugText> texts_;
    std::vector<DebugScreenPolyline> screenPolylines_;
    std::vector<DebugScreenCircle> screenCircles_;
    std::vector<DebugScreenText> screenTexts_;
};
} // namespace rs::core
