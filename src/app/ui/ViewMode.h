//
// ViewMode.h - 表示モード(レール/列車/情景/…/鑑賞)の列挙
//
// UIの実装に依存せず、入力と描画が同じモードの性質を参照できるようにする。
//
#pragma once

#include <array>
#include <magic_enum/magic_enum.hpp>

#include "../workspace/CatalogCheck.h"
#include "../workspace/EnumIndex.h"

namespace rs::app {

// ワークスペースの画面状態から決まるビューポートの表示モード。
enum class ViewMode { Rail, Train, Scenery, StationDia, SignalBlock, GameSettings, SaveData, Spectator };

struct ViewModeTraits {
    ViewMode mode;
    bool trackEditing = false;
    bool train = false;
    bool scenery = false;
    bool stationDia = false;
    bool signalBlock = false;
    bool trackOverlay = false;
    bool arcOverlay = false;
    bool placementHighlight = false;
    bool sceneEntityOverlay = false;
    bool clickOpensPluginSettings = false;
    bool cameraOperations = true;
    // 視点操作が「ドラッグ」のとき、左ドラッグで注目点を動かすか(範囲選択などで左ドラッグを使うモードは偽)。
    bool leftDragMovesCamera = false;
    bool shiftLeftDragMovesCamera = true;
    bool editContext = false;
    bool ownsBoxSelect = false;
    bool editorCommands = false;
};

inline constexpr ViewModeTraits kViewModeCatalog[] = {
    {.mode = ViewMode::Rail, .trackEditing = true,
     .trackOverlay = true, .arcOverlay = true, .placementHighlight = true, .editContext = true, .editorCommands = true},
    {.mode = ViewMode::Train, .train = true,
     .trackOverlay = true, .arcOverlay = true, .sceneEntityOverlay = true, .leftDragMovesCamera = true, .editContext = true},
    {.mode = ViewMode::Scenery, .scenery = true,
     .placementHighlight = true, .sceneEntityOverlay = true, .editContext = true, .ownsBoxSelect = true, .editorCommands = true},
    {.mode = ViewMode::StationDia, .stationDia = true,
     .trackOverlay = true, .shiftLeftDragMovesCamera = false, .editContext = true, .ownsBoxSelect = true},
    {.mode = ViewMode::SignalBlock, .signalBlock = true,
     .trackOverlay = true, .editContext = true, .ownsBoxSelect = true},
    {.mode = ViewMode::GameSettings},
    {.mode = ViewMode::SaveData},
    {.mode = ViewMode::Spectator,
     .clickOpensPluginSettings = true, .leftDragMovesCamera = true},
};

static_assert(std::size(kViewModeCatalog) == magic_enum::enum_count<ViewMode>());
static_assert(workspace::IsCatalogInEnumOrder(kViewModeCatalog, &ViewModeTraits::mode));

constexpr const ViewModeTraits& GetViewModeTraits(ViewMode mode) {
    return kViewModeCatalog[workspace::EnumIndex(mode)];
}

} // namespace rs::app
