//
// ViewportPlacementInstances.h - 敷設エディタビューポートの離散配置インスタンス反映
//
// 離散配置(Pier/Pole/Scenery)を自動配置+手動オーバーレイ適用後の一覧として求め、
// InstanceBatchManagerへ登録する。g_editor.revision等の変化を検知した
// TickEditorViewportから呼ばれる。
//
#pragma once

#include "EditorViewport.h"

namespace rs::app {

// 離散配置(Pier/Pole/Scenery)のGPUインスタンスバッチ反映(自動配置+手動オーバーレイ適用後の
// 一覧をInstanceBatchManagerへ登録し、placementCache/ピッキング用キャッシュも更新する)。
// バッチのGPU登録が1フレームの予算で終わらなかったときはfalse(配置は反映せず、次のフレームに呼び直す)。
bool RebuildDiscretePlacementInstances(const EditorViewportContext& ctx);

// 止まっているバッチ登録の続きを、1フレームの予算の範囲で進める(配置の集め直しはしない)。
// 待ち行列を載せ終えたらtrue。そのあとにRebuildDiscretePlacementInstancesで配置を反映する。
bool ContinuePlacementUpload(const EditorViewportContext& ctx);

} // namespace rs::app
