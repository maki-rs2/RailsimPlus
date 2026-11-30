#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "../../core/DebugDraw.h"
#include "GlyphInfo.h"
#include "OverlayGeometryTypes.h"

namespace rs::render {

class OverlayGeometryBuilder {
public:
    class GlyphProvider {
    public:
        virtual ~GlyphProvider() = default;
        virtual bool GetGlyph(uint32_t codePoint, GlyphInfo& glyph) = 0;
    };
    static OverlayGeometry Build(const rs::core::DebugDrawList& list,
                                 const rs::core::Mat4& viewProj,
                                 const OverlayGeometryConfig& config,
                                 GlyphProvider* glyphProvider = nullptr);
    // output の中身を作り直す。配列の容量は残すので、毎フレーム呼ぶ側はこちらを使う。
    static void Build(const rs::core::DebugDrawList& list, const rs::core::Mat4& viewProj,
                      const OverlayGeometryConfig& config, GlyphProvider* glyphProvider,
                      OverlayGeometry& output);
    static std::vector<uint32_t> DecodeUtf8(std::string_view utf8);
    static uint32_t CircleSegmentCount(float radiusPx);
    static float DistanceAttenuation(float distance, const OverlayGeometryConfig& config);
};

} // namespace rs::render
