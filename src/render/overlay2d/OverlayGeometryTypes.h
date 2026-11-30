//
// OverlayGeometryTypes.h - 2Dオーバーレイの頂点・出力・設定の型
//
#pragma once

#include <cstdint>
#include <vector>

namespace rs::render {

struct OverlayVertex {
    float x = 0.0f;
    float y = 0.0f;
    float ndcZ = 0.0f;
    float acrossWidth = 0.0f;
    float alongPx = 0.0f;
    float dashPeriodPx = 0.0f;
    float dashDuty = 1.0f;
    uint32_t color = 0;
};

struct OverlayTextVertex {
    float x = 0.0f;
    float y = 0.0f;
    float ndcZ = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    uint32_t color = 0;
};

struct OverlayGeometry {
    std::vector<OverlayVertex> depthTested;
    std::vector<OverlayVertex> alwaysOnTop;
    std::vector<OverlayTextVertex> textDepthTested;
    std::vector<OverlayTextVertex> textAlwaysOnTop;
};

struct OverlayGeometryConfig {
    float attenuationReferenceDistance = 100.0f;
    float attenuationMinScale = 0.35f;
    float aaSmoothingWidthPx = 1.25f;
    float dashDutyCycle = 0.5f;
    uint32_t width = 1;
    uint32_t height = 1;
    bool operator==(const OverlayGeometryConfig&) const = default;
};

} // namespace rs::render
