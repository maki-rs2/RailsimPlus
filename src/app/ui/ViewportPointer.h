#pragma once

#include <cstdint>

#include "../../editor/tool/EditorTypes.h"
#include "../input/InputTypes.h"
#include "../settings/ViewOperationMode.h"

namespace rs::app {

enum class LayingPointerMode { Mouse, Preparing, Arrow };

constexpr LayingPointerMode GetLayingPointerMode(rs::editor::ToolMode tool, ViewOperationMode operation,
                                                bool arrowMode) {
    if (tool != rs::editor::ToolMode::PlaceArc || operation != ViewOperationMode::Drag)
        return LayingPointerMode::Mouse;
    return arrowMode ? LayingPointerMode::Arrow : LayingPointerMode::Preparing;
}

constexpr bool UsesCenteredLayingPointer(rs::editor::ToolMode tool, ViewOperationMode operation, bool arrowMode) {
    return GetLayingPointerMode(tool, operation, arrowMode) == LayingPointerMode::Arrow;
}

struct ViewportPointer {
    input::PointerPos position;
    bool centered;
    bool addOnClick;
};

// 敷設の入力とプレビューは、同じ画面上の位置を使う。
constexpr ViewportPointer SelectViewportPointer(rs::editor::ToolMode tool, ViewOperationMode operation,
                                                bool arrowMode, input::PointerPos mouse, std::uint32_t width,
                                                std::uint32_t height) {
    const LayingPointerMode mode = GetLayingPointerMode(tool, operation, arrowMode);
    const bool centered = UsesCenteredLayingPointer(tool, operation, arrowMode);
    if (!centered) return {mouse, false, mode != LayingPointerMode::Preparing};
    const double centerX = static_cast<double>(width) / 2.0;
    const double centerY = static_cast<double>(height) / 2.0;
    return {{static_cast<float>(centerX), static_cast<float>(centerY)}, true, true};
}

} // namespace rs::app
