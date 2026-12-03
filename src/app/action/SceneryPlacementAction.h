//
// SceneryPlacementAction.h - 情景(Station/Struct等)の配置プレビューモードの開始・終了
//
// ブラウザから情景を配置する操作の入口。
//
#pragma once

#include <string>
#include <vector>
#include "../../core/Math.h"

namespace rs::editor { class Editor; }
namespace rs::world { class SceneRegistry; }
namespace rs::legacy_layout { struct SceneryTemplateDef; }

namespace rs::app {
class ToastQueue;
class Localization;

struct SceneryPlacementOptions {
    bool continuous = false;
    bool stationAnchor = false;
};

class SceneryPlacementAction {
public:
    explicit SceneryPlacementAction(rs::editor::Editor& editor) : editor_(editor) {}

    // ほかの編集サブモードを落として配置モードへ入る。
    void Begin(const std::string& folderUtf8, const SceneryPlacementOptions& options);
    void BeginTemplate(const std::string& key, const rs::legacy_layout::SceneryTemplateDef& def,
                       const std::vector<std::string>& roots, const SceneryPlacementOptions& options);
    bool PlaceTemplate(rs::world::SceneRegistry& registry, const rs::core::Vec3& origin, ToastQueue* queue, const Localization& localization);
    static bool CanAnchor(const std::string& folderUtf8);
    void End();
    bool Active() const;
    // folderUtf8のプラグインで配置プレビュー中か(駅アンカー配置を含む)。
    bool IsPlacing(const std::string& folderUtf8) const;

private:
    rs::editor::Editor& editor_;
};

} // namespace rs::app
