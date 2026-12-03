//
// LayoutPersistenceActionScene.cpp - LayoutPersistenceActionのScene操作(切替・名前・並べ替え・一覧)
//
// 読込中の確認と、ライブ状態を入れ替えたあとの後始末は、どの操作もここの2関数を通す。
//
#include "LayoutPersistenceAction.h"

#include <utility>

#include "../../editor/tool/Editor.h"
#include "../../editor/tool/WarpLinkAuthoring.h"
#include "../../world/scene/SceneRegistry.h"
#include "../plugin_session/ActiveEnv.h"
#include "../plugin_session/DefaultPluginCatalog.h"
#include "../plugin_session/PluginSelector.h"
#include "../plugin_session/PluginRootResolver.h"
#include "../scene/SceneRenderer.h"

namespace rs::app {

std::vector<LayoutOperationWarning> LayoutPersistenceAction::TakeOperationWarnings() {
    return std::exchange(operationWarnings_, {});
}

void LayoutPersistenceAction::AddOperationWarnings(const LayoutActionResult& result) {
    if (!result.Ok() || result.absolutePluginCount == 0) return;
    operationWarnings_.push_back({"layout.save.absolute_plugins", {{}, {}, 0,
        "count=" + std::to_string(result.absolutePluginCount) + ", path=" + result.firstAbsolutePluginPath,
        "error.detail.absolute_plugins"}});
}

void LayoutPersistenceAction::InitializeDefaultPlugins(const std::vector<std::string>& candidates) {
    std::vector<std::string> missing;
    EnsureDefaultPlacements(refs_.sceneRegistry, refs_.userSettings, candidates, &missing);
    if (!missing.empty()) {
        operationWarnings_.push_back({"layout.default_plugins_failed", {{}, {}, 0,
            "count=" + std::to_string(missing.size()) + ", path=" + missing.front(), "error.detail.default_plugins"}});
    }
    // 敷設プラグインセットが空のときだけ、選択中だったプラグインを初期値にする。
    if (!refs_.editor.layingSettings.defaultTrackPlugins.empty()) return;
    ErrorDetail failure;
    std::string loadError;
    for (const std::string& folder : ResolveConfigTrackPluginFolders(candidates, &failure)) {
        const std::optional<std::string> registered = refs_.selector.EnsureTrackPluginLoaded(folder, loadError);
        if (registered) refs_.editor.layingSettings.defaultTrackPlugins.push_back(*registered);
    }
    if (!failure.operationKey.empty() || !failure.inspectionKey.empty()) {
        operationWarnings_.push_back({"plugin_browser.config_failed", std::move(failure)});
    }
}

bool LayoutPersistenceAction::PrepareSceneOperation() const {
    // 読込ジョブ進行中はScene操作も一時停止する(registryを変更する操作の一つ)。
    return !IsLoading();
}

void LayoutPersistenceAction::FinishSceneSwitch(bool markEdited) {
    MarkLayoutScaleJob();
    refs_.sceneRenderer.ResetTrainWarpFade();
    // 切替はライブ状態を入れ替えるので、revisionが動いた分は基準へ取り込む。
    refs_.document.Rebase(refs_.editor.DocumentRevision(), refs_.sceneRegistry.PersistentRevision());
    if (markEdited) refs_.document.MarkEdited();
}

void LayoutPersistenceAction::SwitchScene(int delta) {
    if (!PrepareSceneOperation()) return;
    // 切替そのものは編集ではないが、切替前の未保存の変更は残っているので、未保存の状態を引き継ぐ。
    const bool wasDirty = DocumentViewModel().dirty;
    SwitchLayoutScene(delta, refs_.editor, refs_.sceneRegistry, refs_.camera, refs_.importedWireSpans,
                      refs_.layoutSession, refs_.localization);
    FinishSceneSwitch(wasDirty);
}

void LayoutPersistenceAction::SwitchSceneTo(size_t index) {
    if (!PrepareSceneOperation()) return;
    const bool wasDirty = DocumentViewModel().dirty;
    SwitchLayoutSceneTo(index, refs_.editor, refs_.sceneRegistry, refs_.camera, refs_.importedWireSpans,
                        refs_.layoutSession, refs_.localization);
    FinishSceneSwitch(wasDirty);
}

void LayoutPersistenceAction::RenameScene(size_t index, const std::string& name) {
    if (!PrepareSceneOperation()) return;
    if (RenameLayoutScene(index, name, refs_.editor, refs_.sceneRegistry, refs_.camera,
                          refs_.importedWireSpans, refs_.layoutSession, refs_.localization)) {
        deletedScene_.reset();
        refs_.document.MarkEdited();
    }
}

void LayoutPersistenceAction::ReorderScene(size_t source, size_t destination) {
    if (!PrepareSceneOperation()) return;
    const std::vector<size_t> oldToNew =
        ReorderLayoutScene(source, destination, refs_.editor, refs_.sceneRegistry, refs_.camera,
                           refs_.importedWireSpans, refs_.layoutSession, refs_.localization);
    if (oldToNew.empty()) return;
    deletedScene_.reset();
    // LayoutSessionの外でScene番号を持つ状態(走行系・ワープ端点の保留)も付け替える。
    refs_.sceneRenderer.RemapTrainSceneIndices(oldToNew);
    refs_.warpAuthoring.RemapScenes(oldToNew);
    FinishSceneSwitch(true);
}

bool LayoutPersistenceAction::SetSceneEnvironment(size_t index, const std::string& envPlugin) {
    if (!PrepareSceneOperation()) return false;
    // フォルダは、.rs2/.rslの読込と同じ解決(ResolveEnvPluginFolder)で決める。
    const std::string folderUtf8 = ResolveEnvPluginFolder(PluginRootCandidates(), envPlugin);
    if (!SetLayoutSceneEnv(index, envPlugin, folderUtf8, refs_.editor, refs_.sceneRegistry, refs_.camera,
                           refs_.importedWireSpans, refs_.layoutSession, refs_.localization)) {
        return false;
    }
    deletedScene_.reset();
    refs_.document.MarkEdited();
    return true;
}

void LayoutPersistenceAction::RescanSceneChoices() { scenePanelSource_.Rescan(PluginRootCandidates()); }

bool LayoutPersistenceAction::FillScenePanel(workspace::ScenePanelPresentation& panel, const Localization& localization) {
    // 走査はフォルダを読むので、画面を開くまで(起動直後は)しない。
    if (panel.active_ && !scenePanelSource_.Scanned()) RescanSceneChoices();
    return FillScenePanelFromSession(panel, refs_.layoutSession, refs_.sceneRegistry, scenePanelSource_, localization);
}

rs::world::Guid LayoutPersistenceAction::ActiveSurfaceEntity() const {
    for (const rs::world::SceneEntity& entity : refs_.sceneRegistry.Entities()) {
        if (rs::world::IsUserPlacement(entity) && IsSurfacePluginFolder(entity.folderUtf8)) return entity.guid;
    }
    return rs::world::NilGuid();
}

}  // namespace rs::app
