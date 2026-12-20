//
// TrainPlacementInput.cpp
//
#include "TrainPlacementInput.h"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../../editor/tool/Editor.h"
#include "../../sim/DiaRuntime.h"
#include "../../world/alignment/FormationRoutineResolve.h"
#include "../../world/alignment/TrackTraversal.h"
#include "../../world/scene/SceneRegistry.h"
#include "../action/FormationAction.h"
#include "../plugin_session/LayoutSession.h"
#include "../plugin_session/PluginSelector.h"
#include "../scene/TrainPlacement.h"
#include "../scene/SceneRenderer.h"
#include "ViewportInput.h"

namespace rs::app {
namespace {

// 編成を置くときに辿るScene群。アクティブSceneは編集中の最新のgraph(editor.graph)を、ほかは
// セッションが持つgraphを引き、warpの端点では相手のSceneへ渡る。
TrainPlacementScenes MakePlacementScenes(const EditorViewportContext& ctx) {
    TrainPlacementScenes scenes;
    const EditorViewportContext* const context = &ctx;
    scenes.graphForScene = [context](size_t sceneIndex) -> const rs::world::TrackGraph* {
        const LayoutSession& session = context->layoutSession;
        if (sceneIndex == session.activeIndex) return &context->editor.graph;
        if (sceneIndex < session.scenes.size()) return &session.scenes[sceneIndex].graph;
        return nullptr;
    };
    scenes.warpLinks = &ctx.layoutSession.warpLinks;
    scenes.headSceneIndex = ctx.layoutSession.activeIndex;
    return scenes;
}

} // namespace

void HandleTrainPlacementInput(const EditorViewportContext& ctx,
                                 const rs::app::ViewProjResult& vpr, rs::app::input::PointerPos mouse,
                                 bool placementEnabled, bool trainHovered) {
    rs::editor::Editor& gEditor = ctx.editor;
    // ハイライトは毎フレーム作り直す(無効時・早期returnでは消えた状態にする)。
    ctx.trainPlacementUi.preview = TrainPlacementPreview{};
    // 無効時は何も触らない(有効時のみクリアするのは、Railモードでは同じフレームの
    // 先行するHandleEditorInput->UpdateHoverがhoveredEdgeを立てており、ここで消すと
    // 敷設側のホバーハイライトが毎フレーム潰れてしまうため)。モード切替時の消し込みは
    // TickEditorViewport側のクリアブロックが行う。
    if (!placementEnabled) return;
    // 以降は早期returnのどの経路でもホバーが残らないよう、判定前に必ずクリアする。
    gEditor.hoveredEdge = rs::world::NilGuid();

    // 選択中の配置済み編成をDeleteキーで撤去する。テキスト入力中(編成名の
    // 入力欄等)はキーボードがUIに取られているので反応させない。
    if (ctx.input.Triggered(rs::app::input::InputAction::EditorDelete) &&
        gEditor.HasSelectedSceneEntity()) {
        const rs::world::SceneEntity* entity =
            ctx.sceneRegistry.FindEntity(gEditor.selectedSceneEntityId);
        const TrainId trainId = entity != nullptr ? entity->trainId : rs::world::NilGuid();
        if (!rs::world::GuidIsNil(trainId)) {
            // 撤去ボタンと同じ経路(走行UIの行・運転台カメラの追従の後始末を含む)。
            ctx.formationAction.RemoveGroup(trainId);
            gEditor.ClearSelectedSceneEntity();
            gEditor.hoveredSceneEntityId = rs::world::NilGuid();
        }
    }

    if (!ctx.input.AllowsPointer(rs::app::input::InputContext::Edit)) return;
    if (!IsMouseInViewport(mouse, ctx.width, ctx.height)) return;

    // 左ドラッグでカメラを動かす設定のときは、押した瞬間でなく、動かさずに離したときに確定する
    // (ドラッグの始まりで配置・選択が起きないようにする)。
    const rs::app::input::PointerButton selectButton = ctx.input.ButtonFor(rs::app::input::PointerAction::Select);
    const bool selectConfirmed =
        ctx.camera.leftDragMovesTarget ? ctx.input.ButtonTapped(selectButton) : ctx.input.ButtonClicked(selectButton);

    // マウス直下に配置済み車両があるときは配置せず選択に回す(同じクリックで
    // 車両の下のedgeにも当たるため、配置と選択が同時に走るのを防ぐ)。
    if (trainHovered) {
        if (selectConfirmed) {
            gEditor.SelectSceneEntity(gEditor.hoveredSceneEntityId);
            // 選んだ列車の編成情報カードを広げる。
            const rs::world::SceneEntity* const entity = ctx.sceneRegistry.FindEntity(gEditor.hoveredSceneEntityId);
            if (entity != nullptr && !rs::world::GuidIsNil(entity->trainId)) ctx.trainPlacementUi.focusedTrainId = entity->trainId;
        }
        return;
    }

    // 列車に当たらない所をクリックしたら、選択中の列車と編成情報カードを外す。
    // このあとレールへ編成を置くときは、置いた列車がカードの対象になる。
    if (selectConfirmed) {
        gEditor.ClearSelectedSceneEntity();
        ctx.trainPlacementUi.focusedTrainId = rs::world::NilGuid();
    }

    const std::vector<FormationCar>& cars = ctx.selector.SelectedFormationCars();
    if (cars.empty()) return;
    // 同じ編成から置いた列車があるうちは置き直せない(プレビューも出さない)。
    const std::vector<Formation>& placedCheckFormations = ctx.selector.Formations();
    const size_t placedCheckIndex = ctx.selector.SelectedFormationIndex();
    if (placedCheckIndex < placedCheckFormations.size() &&
        ctx.sceneRenderer.DiaRuntime().TagRegistry().HasTrainOfFormation(placedCheckFormations[placedCheckIndex].guid)) {
        return;
    }

    rs::core::Ray ray;
    if (!rs::core::ScreenToRay(mouse.x, mouse.y, vpr.viewProj, ctx.width, ctx.height, ray)) return;

    // 複線中心線(centerlineOnly)は実体の走行面を持たないため、実レールだけを
    // ホバー/配置対象にする。
    double s = 0.0;
    const rs::world::Guid picked =
        gEditor.PickEdgeS(ray, mouse.x, mouse.y, vpr.viewProj, ctx.width, ctx.height, s,
                          rs::editor::Editor::DefaultEdgePickRadiusPx(),
                          /*skipCenterlineOnly=*/true);
    if (picked == rs::world::NilGuid()) return;
    gEditor.hoveredEdge = picked;

    // Shiftを押している間だけ、チェック(reversedHead)と逆の向きにする。
    const bool reversed = ctx.trainPlacementUi.reversedHead != ctx.input.MatchesPointer(rs::app::input::PointerAction::PlacementReverse);
    TrainPlacementPreview& preview = ctx.trainPlacementUi.preview;
    preview.head.edge = picked;
    preview.head.s = s;
    preview.head.direction = reversed ? -1 : +1;
    preview.lengthM = 0.0;
    for (const FormationCar& car : cars) {
        preview.lengthM += car.frontLimit - car.tailLimit;
    }
    // 編成が軌道の終端にはみ出す位置、または他の編成と重なる位置は置けない。
    const TrainPlacementScenes scenes = MakePlacementScenes(ctx);
    const bool fitsOnTrack = CarsFitOnTrackInScenes(cars, preview.head, scenes);
    preview.blocked = !fitsOnTrack || ctx.sceneRenderer.WouldTrainOverlap(
        ctx.sceneRegistry, gEditor.graph, preview.head, preview.lengthM,
        ctx.layoutSession.activeIndex);
    preview.valid = true;

    if (selectConfirmed) {
        const rs::world::TrackPosition head = preview.head;
        if (preview.blocked) {
            gEditor.NoteOperationRejected();
            return;
        }
        TrainId trainId = rs::world::NilGuid();
        const int placed = PlaceTrainInScenes(ctx.sceneRegistry, cars, head, scenes, &trainId);
        if (placed > 0) {
            ctx.trainPlacementUi.placedTrainIds.push_back(trainId);
            ctx.trainPlacementUi.focusedTrainId = trainId;
            const std::vector<Formation>& formations = ctx.selector.Formations();
            const size_t selectedFormationIndex = ctx.selector.SelectedFormationIndex();
            if (!formations.empty() && selectedFormationIndex < formations.size()) {
                const rs::world::Guid formationId = formations[selectedFormationIndex].guid;
                rs::world::RegisterPlacedTrainFormation(
                    formationId, trainId,
                    ctx.sceneRenderer.DiaRuntime().TagRegistry());
            }
        }
    }
}

void SyncTrainPlacementPreview(const EditorViewportContext& ctx) {
    const TrainPlacementPreview& preview = ctx.trainPlacementUi.preview;
    const std::vector<FormationCar>& cars = ctx.selector.SelectedFormationCars();
    // 列車モードで編成を選んだ時点で、カーソルを線路に乗せる前から車の解析を進めておく。
    if (GetViewModeTraits(ctx.viewMode).train && !cars.empty()) ctx.sceneRenderer.PrefetchTrainPlacementPreview(cars);
    // 置けない位置(他の編成との重なり・終端にはみ出し)では車両モデルを出さない。
    // 先頭の横棒(赤)だけが置けないことを示す。
    if (!preview.valid || preview.blocked || cars.empty()) {
        ctx.sceneRenderer.SetTrainPlacementPreview(ctx.app, std::nullopt);
        return;
    }
    SceneRenderer::TrainPreviewSpec spec;
    spec.cars = &cars;
    spec.graph = &ctx.editor.graph;
    spec.head = preview.head;
    const TrainPlacementScenes scenes = MakePlacementScenes(ctx);
    spec.scenes = &scenes;
    ctx.sceneRenderer.SetTrainPlacementPreview(ctx.app, spec);
}

} // namespace rs::app
