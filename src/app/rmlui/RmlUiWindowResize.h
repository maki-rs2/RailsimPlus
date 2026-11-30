//
// RmlUiWindowResize.h - ドラッグで動かせるウィンドウの、四辺と四隅からの大きさ変更。
//
// ウィンドウ(タイトルバーを <handle move_target="#parent"> にした要素)ごとに、縁の8か所へつまみ
// (<div class="window-resize-edge">)を足す。つまみのドラッグで、ウィンドウの幅と高さを変える
// (左・上の縁は、位置も一緒に動かして反対側の縁を止める)。RmlUi標準の <handle size_target> は
// 右下の角だけなので、ここで受け持つ。
//
#pragma once

#include <RmlUi/Core/Types.h>

namespace Rml {
class ElementDocument;
} // namespace Rml

namespace rs::app::rmlui {

// 文書内のすべての <handle move_target> の親ウィンドウへ、つまみを足す(足し済みなら何もしない)。
// 最小化中(クラス is-minimized)のウィンドウは、手で決めた高さを外して中身に合わせた高さへ戻す。
// ウィンドウはデータバインディングで作り直されることがあるので、Context::Update() の後に毎フレーム呼ぶ。
// handles: 文書の <handle> 全部(CollectFrameSyncTargets)。
void AttachWindowResizeHandles(Rml::ElementDocument& document, const Rml::ElementList& handles);

} // namespace rs::app::rmlui
