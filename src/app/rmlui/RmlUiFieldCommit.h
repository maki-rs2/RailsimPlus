//
// RmlUiFieldCommit.h - 入力欄の確定・取り消しと、数値欄の全選択・読めない値の差し戻し
//
// data-edit-commit はEnter/Escの扱い、data-edit-number は数値としての検査と全選択を指定する。
// 確定そのものは各欄のblurが行う。取り消しと数値の差し戻しでは、ConsumeFieldCancelで読める印を付ける。
// 全選択は既定動作で消えないよう更新時へ遅らせ、マウスで入ったときはボタンを離すまで待つ。
// 文書より先に破棄すること(コンストラクタで足した聞き手をデストラクタで外す)。
//
#pragma once

#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Types.h>
#include <RmlUi/Core/ObserverPtr.h>

namespace Rml {
class Element;
class ElementDocument;
} // namespace Rml

namespace rs::app::rmlui {

class RmlUiFieldCommit : public Rml::EventListener {
public:
    explicit RmlUiFieldCommit(Rml::ElementDocument& document);
    ~RmlUiFieldCommit() override;
    RmlUiFieldCommit(const RmlUiFieldCommit&) = delete;
    RmlUiFieldCommit& operator=(const RmlUiFieldCommit&) = delete;

    void ProcessEvent(Rml::Event& event) override;
    void Update();

private:
    Rml::ElementDocument& document_;
    Rml::Element& inputRoot_;
    Rml::ObserverPtr<Rml::Element> pendingSelection_;
    bool waitingForMouseUp_ = false;
    bool receivedMouseDown_ = false;
};

// 欄がEscまたは読めない数値で取り消されたか。印は1回読んだら消す。
bool ConsumeFieldCancel(Rml::Element* element);

} // namespace rs::app::rmlui
