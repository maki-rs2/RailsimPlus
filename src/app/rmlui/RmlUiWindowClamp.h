//
// RmlUiWindowClamp.h - ドラッグで動かせるウィンドウを、画面の中へ収める。
//
// ウィンドウ(タイトルバーを <handle move_target="#parent"> にした要素)は、ドラッグ中は RmlUi が
// 画面の端で止める(edge_margin)。ただし RmlUi が範囲を確かめるのはドラッグの開始時だけなので、
// 動かしたあとでアプリのウィンドウを縮めると、画面の外に取り残される。ここで毎フレーム確かめ、
// はみ出した分だけ画面の中へ戻す。
//
#pragma once

#include <RmlUi/Core/Types.h>

#include <RmlUi/Core/Box.h>

namespace Rml {
class Element;
class ElementDocument;
} // namespace Rml

namespace rs::app::rmlui {

// 文書内のすべての <handle> の親(ドラッグで動かすウィンドウ)について、画面からはみ出していれば
// 画面の中へ戻す。はみ出していなければ何もしない。ウィンドウが画面より大きい向きは、左端・上端を
// 画面の左端・上端にそろえる。要素の位置はレイアウト後に決まるため、Context::Update() の後に毎フレーム呼ぶ。
// handles: 文書の <handle> 全部(CollectFrameSyncTargets)。
void ClampMovableWindowsIntoView(Rml::ElementDocument& document, const Rml::ElementList& handles);

// left/topプロパティの今の値(px)。要素の位置から自分のmarginと親の枠線の幅を引いて求める
// (マージンで中央寄せした要素でも、この値を書き戻せば今の位置のまま)。edgeはLeftかTop。
float WindowPositionProperty(Rml::Element& window, Rml::BoxEdge edge);

} // namespace rs::app::rmlui
