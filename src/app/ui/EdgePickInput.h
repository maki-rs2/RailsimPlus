//
// EdgePickInput.h - レールを選ぶ入力(クリック・Shift+クリック・矩形)の判定
//
// レール・信号・ダイヤのどのモードも、この1つの関数で入力をEdgePickEventへ変える。
// ダイヤモードの矩形は、表示した番線カードの判定へ渡す。閉塞モードはレールの矩形選択を使わない。
// 矩形は空き地から左ドラッグで描く。ダイヤモードはShiftで番線カードを追加選択する。
// レールモードのShift+左ドラッグはカメラの高さ調節。Shift+クリックは、ほとんど動かさずに離した時点で判定する。
//
#pragma once

#include <functional>

#include "../action/EdgePick.h"
#include "../gpu/CameraMath.h"
#include "../input/InputSource.h"
#include "EditorViewport.h"

namespace rs::core {
class DebugDrawList;
} // namespace rs::core

namespace rs::app {

struct EdgePickInput {
    // マウスが乗っているレール(無ければNil)。Shift+クリックの対象になる。
    // 呼び出し側が、そのモードで選べない状況(ほかの操作を優先するときなど)ではNilを渡す。
    rs::world::Guid hoveredEdge = rs::world::NilGuid();
    // trueなら、修飾なしのクリックもClickとして返し、空き地を押した瞬間の判定も内部で行う
    // (クリックで即座に対象を決めるモード用)。falseならClickは返さず、空き地を押したかは
    // pressedOnEmptyで渡す(レールモードはノードや配置物を優先するため自分で判定する)。
    bool reportPlainClick = false;
    bool pressedOnEmpty = false;
    // falseなら、空き地からのドラッグで四角を描かない(Boxを返さない)。空き地を動かさずに離したときの
    // EmptyTapだけ返す。閉塞モードはレールの矩形選択を使わない。
    bool boxSelect = true;
    // Shift+ドラッグも矩形に使うモードだけ有効にする。
    bool shiftBoxSelect = false;
    // 指定した場合は、レールの判定に代えて画面上の矩形を渡す。
    std::function<void(double, double, double, double)> selectInBox;
};

// 毎フレーム呼ぶ。イベントが起きたフレームだけKindがNone以外になる。
EdgePickEvent UpdateEdgePick(const EditorViewportContext& ctx, const rs::app::ViewProjResult& vpr,
                             rs::app::input::PointerPos mouse, const EdgePickInput& pick);

// ビューポート外・UIの上で離したときなど、入力処理が走らなかった場合に待ち状態を捨てる。
void CancelEdgePickIfReleased(const EditorViewportContext& ctx);

// 描いている最中の四角を画面に描く。
void DrawBoxSelect(const rs::editor::Editor& editor, rs::core::DebugDrawList& list);

} // namespace rs::app
