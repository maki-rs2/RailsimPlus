#include "EdgePickInput.h"

#include "OverlayLineTuning.h"

#include <algorithm>

#include "../../core/DebugDraw.h"
#include "../../editor/tool/Editor.h"

namespace rs::app {

namespace {

// 四角の塗りと枠の色。
constexpr uint32_t kBoxFillColor = rs::core::PackRgba(90, 160, 255, 40);
constexpr uint32_t kBoxEdgeColor = rs::core::PackRgba(90, 160, 255, 200);
constexpr float kBoxEdgeWidthPx = 1.0f;

} // namespace

EdgePickEvent UpdateEdgePick(const EditorViewportContext& ctx, const rs::app::ViewProjResult& vpr,
                             rs::app::input::PointerPos mouse, const EdgePickInput& pick) {
    using rs::app::input::PointerButton;
    EdgePickEvent event;
    rs::editor::Editor& editor = ctx.editor;
    rs::editor::BoxSelectUiState& box = editor.boxSelectUi;
    const bool shift = ctx.input.MatchesPointer(rs::app::input::PointerAction::SelectionExtend);
    const bool hasHovered = pick.hoveredEdge != rs::world::NilGuid();

    bool pressedOnEmpty = pick.pressedOnEmpty;
    if (pick.reportPlainClick) {
        const bool pressed = ctx.input.ButtonClicked(ctx.input.ButtonFor(rs::app::input::PointerAction::Select)) &&
                             (!shift || pick.shiftBoxSelect);
        pressedOnEmpty = pressed && !hasHovered;
        if (pressed && hasHovered && !shift) {
            event.kind = EdgePickEvent::Kind::Click;
            event.edges.push_back(pick.hoveredEdge);
        }
    }
    if (shift && ctx.input.ButtonTapped(ctx.input.ButtonFor(rs::app::input::PointerAction::Select)) && hasHovered) {
        event.kind = EdgePickEvent::Kind::ShiftTap;
        event.edges.push_back(pick.hoveredEdge);
    }

    if (pressedOnEmpty) {
        box.Arm(mouse.x, mouse.y);
    }
    if (!box.armed) return event;

    if (ctx.input.ButtonReleased(ctx.input.ButtonFor(rs::app::input::PointerAction::Select))) {
        if (box.active) {
            event.kind = EdgePickEvent::Kind::Box;
            if (pick.selectInBox) pick.selectInBox(box.startX, box.startY, mouse.x, mouse.y);
            else event.edges = editor.PickEdgesInRect(box.startX, box.startY, mouse.x, mouse.y, vpr.viewProj,
                                                      ctx.width, ctx.height);
        } else {
            event.kind = EdgePickEvent::Kind::EmptyTap;
        }
        box.Clear();
        return event;
    }
    if (ctx.input.ButtonDragging(ctx.input.ButtonFor(rs::app::input::PointerAction::Select), OverlayLineTuning::Embedded().dragStartDistancePx)) {
        // 四角を描かないときは、ドラッグになった時点で待ちをやめる(離したときに空き地のクリックとして扱わない)。
        if (!pick.boxSelect) {
            box.Clear();
            return event;
        }
        box.Extend(mouse.x, mouse.y);
    }
    return event;
}

void CancelEdgePickIfReleased(const EditorViewportContext& ctx) {
    if (ctx.input.ButtonReleased(ctx.input.ButtonFor(rs::app::input::PointerAction::Select))) ctx.editor.boxSelectUi.Clear();
}

void DrawBoxSelect(const rs::editor::Editor& editor, rs::core::DebugDrawList& list) {
    const rs::editor::BoxSelectUiState& box = editor.boxSelectUi;
    if (!box.active) return;
    const rs::core::Vec2 min(std::min(box.startX, box.endX), std::min(box.startY, box.endY));
    const rs::core::Vec2 max(std::max(box.startX, box.endX), std::max(box.startY, box.endY));
    rs::core::DebugStyle fill;
    fill.color = kBoxFillColor;
    fill.widthPx = 0.0f;
    list.AddScreenRect(min, max, fill);
    rs::core::DebugStyle edge;
    edge.color = kBoxEdgeColor;
    edge.widthPx = kBoxEdgeWidthPx;
    list.AddScreenRect(min, max, edge);
}

} // namespace rs::app
