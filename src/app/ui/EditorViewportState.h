#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../editor/tool/EditorTypes.h"
#include "../../render/mesh/Mesh.h"
#include "ViewMode.h"

namespace rs::app {

// 解決済みパスごとにロード結果を共有する。失敗も空メッシュとして保持する。
using HangerModelCache = std::unordered_map<std::string, rs::render::Mesh>;

// GPUへ載せるバッチ(キーと、焼き込み済みの組立メッシュへのポインタ)。
// byDefinition が真のときは key が定義のバッチのキーで、mesh は使わない(中身は StaticDefinitionBatches が持つ)。
struct PendingInstanceBatch {
    std::string key;
    const rs::render::Mesh* mesh;
    bool byDefinition = false;
};

struct EditorModeSignature {
    ViewMode viewMode;
    rs::editor::ToolMode toolMode;
    bool placementAddMode;
    bool stationAnchorMode;
    bool sectionSplitMode;
    bool wireEditMode;
    bool sceneryPlacementMode;

    bool operator==(const EditorModeSignature&) const = default;
};

// 画面ごとの保留操作と描画用キャッシュは、シーンの差し替えをまたいで持ち越さない。
struct EditorViewportState {
public:
    void Synchronize(uint64_t sceneGeneration, uint64_t pluginGeneration);
    bool UpdateMode(const EditorModeSignature& signature);

    rs::world::Guid pendingEdge = rs::world::NilGuid();
    std::string pendingDematerialize;
    HangerModelCache hangerModels;
    // 離散配置のバッチ登録が途中で止まっていて、次のフレームに続きがあるか。
    bool placementRebuildPending = false;
    // 止まった時点で、まだGPUに載っていないバッチ(メッシュはキャッシュが持つ。プラグインや
    // シーンが入れ替わったら捨てる)。続きのフレームは、これだけを載せて配置の集め直しを省く。
    std::vector<PendingInstanceBatch> placementUploadQueue;
    // このフレームで、離散配置のバッチ登録に時間予算を使い切ったか(1フレームの先頭で下ろす)。
    bool placementUploadSpent = false;
    // 読込の続きとしてバッチ登録が残っているか(全部載るまで読込中の扱いにする)。
    bool placementUploadAfterLoad = false;

private:
    std::optional<uint64_t> sceneGeneration_;
    std::optional<uint64_t> pluginGeneration_;
    std::optional<EditorModeSignature> lastModeSignature_;
};

} // namespace rs::app
