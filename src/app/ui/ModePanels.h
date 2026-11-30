// ワークスペースとビューポートで共有する編集状態。
#pragma once

#include "../../editor/tool/WarpLinkAuthoring.h"
#include "EditorViewportState.h"
#include "FormationPanel.h"
#include "UiPanels.h"

namespace rs::app {

class ModePanels {
public:
    TrainPlacementUiState& TrainPlacementUi() { return trainPlacementUi_; }
    SceneryPlacementUiState& SceneryPlacementUi() { return sceneryPlacementUi_; }
    EditorViewportState& ViewportState() { return viewportState_; }
    rs::editor::WarpLinkAuthoring& WarpAuthoring() { return warpAuthoring_; }

private:
    EditorViewportState viewportState_;
    TrainPlacementUiState trainPlacementUi_;
    SceneryPlacementUiState sceneryPlacementUi_;
    rs::editor::WarpLinkAuthoring warpAuthoring_;
};

} // namespace rs::app
