#pragma once

#include <cstdint>
#include <functional>

#include <RmlUi/Core/DataModelHandle.h>

#include "../action/DiaPanelAction.h"
#include "../workspace/DiaPanelPresentation.h"

namespace Rml {
class ElementDocument;
class Event;
} // namespace Rml

namespace rs::editor {
class Editor;
} // namespace rs::editor

namespace rs::app {
class ToastQueue;
class CameraController;
class PluginSelector;
class SceneRenderer;
class Localization;
enum class Language;
struct LayoutSession;
} // namespace rs::app

namespace rs::app::rmlui {
class RmlUiConfirmDialog;

class RmlUiDiaPanelView {
public:
    explicit RmlUiDiaPanelView(ToastQueue& queue) : queue_(queue) {}
    void RegisterModel(Rml::DataModelConstructor& constructor);
    void AttachLocalization(const Localization& localization) {
        localization_ = &localization;
        forceRebuild_ = true;
    }
    void RegisterPopups(RmlUiConfirmDialog& dialog) { confirmDialog_ = &dialog; }
    // 表示値を作る元と操作の対象を渡す。switchScene は相対の移動量で、LayoutPersistenceAction::SwitchScene と同じ。
    void Attach(rs::editor::Editor& editor, LayoutSession& session, PluginSelector& selector, SceneRenderer& renderer,
                CameraController& camera, std::function<void(int)> switchScene);
    void SetActive(bool active);
    // 毎フレーム呼ぶ。シーンをまたぐ要求を進め、データが変わっていれば表示値を作り直し、
    // 3D画面で選ばれた番線へ左タブを移す。ダイヤモードでないときは何もしない。
    void Tick();
    void Refresh();
    // 開いているシーンの番線の画面を開く(3D画面の番線カードから)。見つからなければ何もしない。
    void OpenPlatform(const rs::world::Guid& platformId);
    // 開いているシーンの分岐の画面を開く(3D画面の分岐カードから)。見つからなければ何もしない。
    void OpenPoint(const rs::world::Guid& nodeId);
    // Escで1段階戻る(要素編集 → 番線 → 一覧)。一覧にいるとき・パネルを開いていないときは何もせずfalse。
    bool CloseTransient();

private:
    void OnUi(Rml::Event& event, const Rml::VariantList& arguments);
    void OnAction(Rml::Event& event, const Rml::VariantList& arguments, bool commit);
    void OnHover(const Rml::VariantList& arguments);
    void OnHoverBlock(int conditionIndex, int blockIndex, bool hovered);
    void ClearHoveredBlock();
    void OpenTarget(int targetIndex);
    void OpenActiveTarget(bool branch, const rs::world::Guid& id);
    void ProcessNavigation();
    void Rebuild();
    void DirtyPanel() {
        presentation_.RefreshViewTargets();
        modelHandle_.DirtyVariable("dia");
    }
    void SyncSelectedPlatform();
    bool Attached() const { return editor_ != nullptr && localization_ != nullptr; }

    ToastQueue& queue_;
    RmlUiConfirmDialog* confirmDialog_ = nullptr;
    Rml::ElementDocument* document_ = nullptr;
    bool pendingFocus_ = false;
    Rml::DataModelHandle modelHandle_;
    workspace::DiaPanelPresentation presentation_;
    const Localization* localization_ = nullptr;

    rs::editor::Editor* editor_ = nullptr;
    LayoutSession* session_ = nullptr;
    PluginSelector* selector_ = nullptr;
    SceneRenderer* renderer_ = nullptr;
    CameraController* camera_ = nullptr;
    std::function<void(int)> switchScene_;
    DiaPanelNavigation navigation_;
    OccupiedBlocksSource occupiedBlocks_;
    // 条件の閉塞の行でマウスが乗っている閉塞。Editor::hoveredBlock へ写す(3D画面の強調用)。
    rs::world::Guid hoveredBlock_ = rs::world::NilGuid();
    // 表示値を作った時点のデータの世代。変わったときだけ作り直す。
    bool built_ = false;
    Language builtLanguage_{};
    bool forceRebuild_ = false;
    std::uint64_t builtRevision_ = 0;
    std::size_t builtActiveScene_ = 0;
    std::size_t builtSceneCount_ = 0;
    // 最後に見た選択中の番線。3D画面での選択の変化と、左タブから自分で開いた選択を区別する。
    rs::world::Guid lastSelectedPlatform_ = rs::world::NilGuid();
    rs::world::Guid lastSelectedNode_ = rs::world::NilGuid();
};
} // namespace rs::app::rmlui
