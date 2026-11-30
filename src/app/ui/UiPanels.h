// 情景配置の入力状態。ワークスペースとビューポートで共有する。
#pragma once

namespace rs::app {

struct SceneryPlacementUiState {
    float yawDeg = 0.0f;
    float pitchDeg = 0.0f;
    float rollDeg = 0.0f;
    bool continuousPlacement = false;
    bool snapToRail = false;
    // 左右矢印キー1押下で回す角度[度]。
    float yawStepDeg = 15.0f;
};

} // namespace rs::app
