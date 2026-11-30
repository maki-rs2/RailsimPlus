//
// RmlUiFrameSyncTargets.h - レイアウトの後に毎フレーム合わせる要素(セグメントボタン・コンボ・移動できるウィンドウ)を、
// 文書を1回たどって集める
//
#pragma once

#include <RmlUi/Core/Types.h>

namespace Rml {
class ElementDocument;
} // namespace Rml

namespace rs::app::rmlui {

// 移動できるウィンドウのタイトルバー(move_target で親のウィンドウを動かす要素)のタグ名。
inline constexpr const char* kWindowHandleTag = "handle";

// 処理ごとに文書全体を探すと、文書が大きい(ブラウザのカードが多い)ときに重い。1回の走査でまとめて集める。
struct FrameSyncTargets {
    Rml::ElementList segmentedGroups; // class="segmented"
    Rml::ElementList selects;         // <select>
    Rml::ElementList windowHandles;   // <handle>
};

// 非表示の部分も含めて全部集める(閉じたウィンドウの印を外す処理などが、非表示の要素も見るため)。
FrameSyncTargets CollectFrameSyncTargets(Rml::ElementDocument& document);

} // namespace rs::app::rmlui
