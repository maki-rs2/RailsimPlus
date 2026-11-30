#include "EditorViewport.h"

#include <memory>

#include "../../editor/tool/PlatformCommand.h"
#include "EdgePickInput.h"
#include "ViewportInput.h"
#include "../../editor/tool/Editor.h"
#include "../workspace/DiaCardCandidates.h"

namespace rs::app {

// 番線ダイヤ編集モードでのビューポートの入力を処理する。
// レールのクリックは開いている番線へ反映し、空き地からの矩形は番線カードの選択へ渡す。
void HandleStationDiaInput(const EditorViewportContext& ctx, const rs::app::ViewProjResult& vpr,
                           rs::app::input::PointerPos mouse, bool enabled) {
    if (!enabled) return;
    // 空き地から始めた矩形は、カードの上を通っても離すまで続ける。
    if ((!ctx.input.AllowsPointer(rs::app::input::InputContext::Edit) && !ctx.editor.boxSelectUi.armed) ||
        !IsMouseInViewport(mouse, ctx.width, ctx.height)) {
        CancelEdgePickIfReleased(ctx);
        return;
    }
    rs::editor::Editor& editor = ctx.editor;
    rs::world::PlatformStopInfo* platform = nullptr;
    for (rs::world::PlatformStopInfo& item : editor.graph.platforms) {
        if (item.id == editor.selectedPlatform) {
            platform = &item;
            break;
        }
    }
    rs::core::Ray ray;
    if (!rs::core::ScreenToRay(mouse.x, mouse.y, vpr.viewProj, ctx.width, ctx.height, ray)) return;
    EdgePickInput pick;
    pick.reportPlainClick = true;
    pick.boxSelect = ctx.diaCardSelection != nullptr;
    pick.shiftBoxSelect = pick.boxSelect;
    if (platform != nullptr) {
        pick.hoveredEdge = editor.PickEdge(ray, mouse.x, mouse.y, vpr.viewProj, ctx.width, ctx.height);
    }
    if (ctx.diaCardSelection != nullptr) {
        pick.selectInBox = [&](double startX, double startY, double endX, double endY) {
            ctx.diaCardSelection->SelectInRect(startX, startY, endX, endY,
                ctx.input.MatchesPointer(rs::app::input::PointerAction::SelectionExtend));
        };
    }
    const EdgePickEvent event = UpdateEdgePick(ctx, vpr, mouse, pick);
    if (!event.Any()) return;
    // 空き地を動かさずにクリックしたら、選択中の番線と分岐を外す。
    if (event.kind == EdgePickEvent::Kind::EmptyTap) {
        if (ctx.input.MatchesPointer(rs::app::input::PointerAction::SelectionExtend)) return;
        if (ctx.diaCardSelection != nullptr) ctx.diaCardSelection->platforms.clear();
        editor.ClearSelectedPlatform();
        editor.ClearSelectedNode();
        return;
    }
    if (event.kind == EdgePickEvent::Kind::Box || platform == nullptr) return;
    rs::editor::PlatformPropertyDelta delta;
    delta.railEdges = ApplyEdgePickToList(platform->railEdges, event);
    if (*delta.railEdges == platform->railEdges) return;
    editor.ExecutePlatformCommand(std::make_unique<rs::editor::SetPlatformPropertyCommand>(platform->id, std::move(delta)));
}

}  // namespace rs::app
