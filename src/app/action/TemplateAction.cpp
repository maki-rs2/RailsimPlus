#include "TemplateAction.h"

#include <algorithm>
#include <string>

#include "FormationAction.h"
#include "../locale/Localization.h"
#include "TemplateDefBuilder.h"
#include "ToastQueue.h"
#include "TemplateSaveErrorText.h"
#include <spdlog/spdlog.h>
#include "TrackPluginSetAction.h"
#include "TrackPluginSetText.h"
#include "../plugin_session/PluginSelector.h"
#include "../plugin_session/TemplateSaver.h"
#include "../plugin_session/TrainGroupTemplateParse.h"
#include "../../editor/tool/Editor.h"
#include "../../platform/text/Encoding.h"
#include "../../world/alignment/GuidJson.h"
#include "../../world/scene/SceneRegistry.h"

namespace rs::app::template_action {

namespace {

// 検査と保存の失敗情報は、表示する言語が決まる境界で文言へ組み立てる。
// 保存できたときはブラウザに項目が増えるので通知しない。
void ReportSaveResult(ToastQueue& queue, const Localization& localization, const TemplateSaveResult& result) {
    if (result.ok) return;
    std::string text = result.badField.empty()
        ? localization.Text("template.action.save_failed")
        : ExpandLocalizedText(localization.Text("template.action.save_invalid_field"), {{"{field}", result.badField}});
    ToastPostOptions options;
    options.detail = TemplateSaveErrorDetail(result, localization);
    spdlog::error("[template] テンプレートを保存できませんでした: {}", options.detail);
    queue.PostWithOptions(ToastSeverity::Error, std::move(text), std::move(options));
}

// 保存先のルート(登録順の先頭)。無ければ通知して空を返す。
std::string SaveRoot(ToastQueue& queue, const TemplateSaveRefs& refs) {
    if (refs.pluginRoots.empty()) {
        queue.Post(ToastSeverity::Warning, refs.localization.Text("template.action.no_save_root"));
        return {};
    }
    return refs.pluginRoots.front();
}

} // namespace

void SaveLayingTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view, std::string_view name) {
    const std::string root = SaveRoot(queue, refs);
    if (root.empty()) return;
    const std::string nameUtf8(name);
    const rs::legacy_layout::RailwayPluginSetDef def = BuildRailwayPluginSetDef(
        TrackPluginSetAction(refs.editor, refs.selector).ViewModel(), refs.editor.layingSettings, nameUtf8,
        refs.pluginRoots);
    ReportSaveResult(queue, refs.localization, SaveRailwayPluginSetTemplate(root, nameUtf8, def));
}

void LoadLayingTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view name) {
    if (refs.pluginRoots.empty()) {
        queue.Post(ToastSeverity::Warning, refs.localization.Text("template.action.no_load_root"));
        return;
    }
    const std::filesystem::path path = TemplateSavePath(refs.pluginRoots.front(), TemplateKind::RailwayPluginSet, std::string(name));
    LoadLayingTemplateFile(queue, refs.localization, refs.editor, refs.selector, rs::platform_text::WideToUtf8(path.wstring()));
}

void LoadLayingTemplateFile(ToastQueue& queue, const Localization& localization, rs::editor::Editor& editor, PluginSelector& selector,
                            const std::string& pathUtf8) {
    const TrackPluginSetResult result = TrackPluginSetAction(editor, selector).ApplyTemplateFile(pathUtf8);
    const std::string error = TrackPluginSetErrorText(result, localization);
    if (!error.empty()) queue.Post(ToastSeverity::Warning, error);
}

void SaveFormationTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view targetId,
                           std::string_view name) {
    const std::string root = SaveRoot(queue, refs);
    if (root.empty()) return;
    const std::optional<rs::world::Guid> guid = rs::world::GuidFromHex(std::string(targetId));
    const std::vector<Formation>& formations = refs.selector.Formations();
    std::vector<Formation>::const_iterator found = formations.end();
    if (guid.has_value()) found = std::ranges::find(formations, *guid, &Formation::guid);
    if (found == formations.end() || found->cars.empty()) {
        queue.Post(ToastSeverity::Warning, refs.localization.Text("template.action.no_formation"));
        return;
    }
    const std::string nameUtf8(name);
    ReportSaveResult(queue, refs.localization,
                     SaveTrainGroupTemplate(root, nameUtf8, BuildTrainGroupTemplateDef(*found, refs.pluginRoots)));
}

void SaveSceneryTemplate(ToastQueue& queue, const TemplateSaveRefs& refs, std::string_view,
                          std::string_view name) {
    const std::string root = SaveRoot(queue, refs);
    if (root.empty()) return;
    std::vector<rs::world::SceneEntity> selected;
    if (refs.sceneRegistry != nullptr) {
        for (const rs::world::Guid& id : refs.editor.SelectedSceneEntities()) {
            const rs::world::SceneEntity* entity = refs.sceneRegistry->FindEntity(id);
            if (entity != nullptr) selected.push_back(*entity);
        }
    }
    const std::array<rs::legacy_layout::SceneryTemplateDef, 2> definitions =
        BuildSceneryTemplateDef(selected, refs.editor.graph, refs.pluginRoots);
    bool saved = false;
    for (const rs::legacy_layout::SceneryTemplateDef& def : definitions) {
        if (def.entries.empty()) continue;
        const TemplateSaveResult result = rs::app::SaveSceneryTemplate(root, std::string(name), def);
        if (!result.ok) {
            ReportSaveResult(queue, refs.localization, result);
            return;
        }
        saved = true;
    }
    if (!saved) queue.Post(ToastSeverity::Warning, refs.localization.Text("template.action.no_scenery"));
}

void InsertFormationTemplate(ToastQueue& queue, const FormationRefs& refs, const std::string& pluginRoot,
                             std::string_view name, std::size_t defIndex, std::size_t slot) {
    const Localization& localization = refs.localization;
    const std::string nameUtf8(name);
    if (pluginRoot.empty()) {
        queue.Post(ToastSeverity::Warning, refs.localization.Text("template.action.no_load_root"));
        return;
    }
    const std::filesystem::path path = TemplateSavePath(pluginRoot, TemplateKind::TrainGroupTemplate, nameUtf8);
    const TrainGroupTemplateParseResult parsed =
        ParseTrainGroupTemplateFile(rs::platform_text::WideToUtf8(path.wstring()), pluginRoot);
    if (!parsed.ok || parsed.cars.empty()) {
        queue.Post(ToastSeverity::Warning, ExpandLocalizedText(localization.Text("template.action.load_failed"), {{"{name}", nameUtf8}}));
        return;
    }
    std::vector<std::string> warnings;
    const std::size_t inserted =
        FormationAction(refs).InsertTemplateCars(defIndex, slot, parsed.cars, parsed.installRootUtf8, warnings);
    const std::size_t skipped = parsed.cars.size() - inserted;
    if (inserted == 0) {
        queue.Post(ToastSeverity::Warning, ExpandLocalizedText(localization.Text("template.action.cars_missing"), {{"{name}", nameUtf8}}));
    } else if (skipped > 0) {
        queue.Post(ToastSeverity::Warning, ExpandLocalizedText(localization.Text("template.action.cars_partly_inserted"),
            {{"{name}", nameUtf8}, {"{inserted}", std::to_string(inserted)}, {"{skipped}", std::to_string(skipped)}}));
    }
}
} // namespace rs::app::template_action
