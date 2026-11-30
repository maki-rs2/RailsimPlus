//
// PlacementDragInput.h - 配置物(Pier/Pole)のホバー/選択/ドラッグ移動
//
// RailモードとSceneryモードの両方から呼ばれる
// (情景モードでもedgeリンクを保ったまま配置物を自由に動かせるよう、
// モード非依存の関数として独立させた)。
//
#pragma once

#include <optional>

#include "../input/InputTypes.h"
#include "../gpu/CameraMath.h"
#include "EditorViewport.h"

namespace rs::app {

// レイを作れない場合は nullopt。そのフレームはドラッグも選択も処理しない。
std::optional<bool> UpdatePlacementHover(const EditorViewportContext& ctx, const rs::app::ViewProjResult& vpr,
                                        rs::app::input::PointerPos mouse);
// ドラッグ中の更新を行った場合は true。そのフレームはクリック選択へ進まない。
bool HandlePlacementDrag(const EditorViewportContext& ctx, const rs::app::ViewProjResult& vpr,
                          rs::app::input::PointerPos mouse);
// 左クリックを配置物選択で消費したか。非クリック時はドラッグ開始のしきい値を判定する。
bool HandlePlacementPick(const EditorViewportContext& ctx, bool leftClickForEditor, bool hoverPlacement);
// 配置物のホバー・ドラッグ・クリック選択を1フレームぶん進める。左クリックを配置物で消費したら true。
bool UpdatePlacementInteraction(const EditorViewportContext& ctx, const rs::app::ViewProjResult& vpr,
                                rs::app::input::PointerPos mouse, bool leftClickForEditor);

} // namespace rs::app
