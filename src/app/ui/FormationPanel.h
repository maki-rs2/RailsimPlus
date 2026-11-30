// 編成配置の状態と、ビューポートで共有するプレビュー。
#pragma once

#include <vector>

#include "../../world/alignment/TrackPosition.h"
#include "../../world/scene/TrainId.h"

namespace rs::app {

using rs::world::TrainId;

struct TrainPlacementPreview {
    bool valid = false;
    // 他の編成と重なって置けない(WouldTrainOverlapの結果)。
    bool blocked = false;
    // 先頭の位置と向き(Shiftによる反転を反映済み)。
    rs::world::TrackPosition head;
    // 編成全長[m]。先頭から後方へこの長さが占める範囲(重なり判定に使う)。
    double lengthM = 0.0;
};

struct TrainPlacementUiState {
    bool reversedHead = false;
    TrainPlacementPreview preview;
    std::vector<TrainId> placedTrainIds;
    // 編成情報カードを広げている列車(常に1本まで)。無ければNilGuid。
    // 画面で列車を選んだとき・列車を置いたとき・「配置中」の編成カードを押したときに変わる。
    TrainId focusedTrainId = rs::world::NilGuid();
};

} // namespace rs::app
