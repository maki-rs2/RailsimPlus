#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace rs::editor { class Editor; }
namespace rs::world { class SceneRegistry; }
namespace rs::app {
class PluginSelector;
class Localization;
class ToastQueue;
struct FormationRefs;
namespace template_action {
// テンプレートの保存が使う参照。呼び出し側が所有し、使う間より長く生きること。
struct TemplateSaveRefs {
    rs::editor::Editor& editor;
    PluginSelector& selector;
    // プラグインルートの登録順。先頭の下へ保存する。
    const std::vector<std::string>& pluginRoots;
    rs::world::SceneRegistry* sceneRegistry;
    const Localization& localization;
};
// 今の敷設プラグインセット(targetIdは対象の識別子。対象はTrackPluginSetActionが見ているもの)を保存する。
void SaveLayingTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view targetId,
                        std::string_view name);
// targetId(編成のguid)の編成を保存する。
void SaveFormationTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view targetId,
                           std::string_view name);
void SaveSceneryTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view targetId,
                          std::string_view name);
// 保存済みの敷設テンプレート(RailwayPluginSet。プラグインルートの先頭の下)を、今の敷設プラグインセットの対象へ足す。
void LoadLayingTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view name);
// 敷設テンプレートのファイル(pathUtf8)を、次の敷設プラグインセットの対象へ読み込む。
// 読み込めたときは画面の変化で分かるので通知せず、読み込めなかったときだけ理由を通知する。
// ブラウザのカードのクリックとドロップはこちらを使う(カードのファイルの場所をそのまま読む)。
void LoadLayingTemplateFile(ToastQueue& queue, const Localization& localization, rs::editor::Editor& editor, PluginSelector& selector,
                            const std::string& pathUtf8);
// 保存済みの編成テンプレート(TrainGroupTemplate。pluginRootの下)の車両を、記載順のまま
// 編成defIndexのスロットslot(`+`の位置)へすべて入れる。見つからない車両は入れずに通知する。
void InsertFormationTemplate(ToastQueue& queue, const FormationRefs& refs, const std::string& pluginRoot,
                             std::string_view name, std::size_t defIndex, std::size_t slot);
}
}
