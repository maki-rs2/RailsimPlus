//
// WorkspaceBridgeAttach.h - WorkspaceEditorBridge の最初のTickで、各ビューへ操作の対象を渡す関数
//
#pragma once

namespace rs::editor {
class Editor;
struct PlacePreview;
} // namespace rs::editor

namespace rs::app {

struct WorkspaceBridgeServices;

namespace rmlui {
class RmlUiIntegration;
class RmlUiWorkspaceView;
} // namespace rmlui

// 敷設エディタ・線路編集・テンプレート保存・各カード・信号パネルへ、操作の対象を渡す。
void AttachLayingEditorViews(rmlui::RmlUiWorkspaceView* view, rs::editor::Editor& editor,
                             const rs::editor::PlacePreview& lastArcPreview,
                             const WorkspaceBridgeServices& services);
// プラグインブラウザへ操作の対象を渡し、カード画像の引き先を登録する。
void AttachPluginBrowserView(rmlui::RmlUiIntegration& rmlUi, rmlui::RmlUiWorkspaceView* view,
                             rs::editor::Editor& editor, const rs::editor::PlacePreview& lastArcPreview,
                             const WorkspaceBridgeServices& services);
// ルート管理ウィンドウとカメラ画面へ操作の対象を渡す。
void AttachPluginRootsViews(rmlui::RmlUiWorkspaceView* view, const WorkspaceBridgeServices& services);
// 見つからないプラグインの画面へ操作の対象を渡す。
void AttachMissingPluginsView(rmlui::RmlUiWorkspaceView* view, rs::editor::Editor& editor,
                              const WorkspaceBridgeServices& services);
// ゲーム設定・描画設定・時間操作・シーン画面へ操作の対象を渡す。
void AttachGameSettingsViews(rmlui::RmlUiIntegration& rmlUi, rmlui::RmlUiWorkspaceView* view,
                             const WorkspaceBridgeServices& services);
// 編成一覧・列車タブ・編成情報カード・運転台HUDへ操作の対象を渡す。
void AttachFormationViews(rmlui::RmlUiWorkspaceView* view,
                          const WorkspaceBridgeServices& services);

} // namespace rs::app
