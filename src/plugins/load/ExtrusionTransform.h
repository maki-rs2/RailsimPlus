#pragma once

#include <optional>

namespace rs::legacy_plugin {

// 断面の上下移動と、上の層の原点に合わせるカント回転軸を共用する。
struct ExtrusionTransform {
    float extraOffsetY = 0.0f;
    std::optional<float> cantPivotY;
};

} // namespace rs::legacy_plugin
