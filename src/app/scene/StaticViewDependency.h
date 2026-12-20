//
// StaticViewDependency.h - 静的な組の判定: 時間で動くアニメと、カメラ・光への向きの追従
//
#pragma once

namespace rs::app {

struct PluginSession;
struct ViewFacing;

// 描くパーツの姿勢が、カメラ・光にどう従うか。
enum class ViewDependency {
    None,        // 変わらない
    Facing,      // 全部が1つの中心に固定されたまま向きを変える
    Unsupported, // 静的バッチの配置の行列では表せない
};

// 現在のスイッチ状態で発動条件が真のSetAnimationがあるか。静的バッチは時間で材質を更新できない。
bool AnySetAnimationActive(const PluginSession& session);

// 現在のスイッチ状態で、描くパーツの姿勢がカメラ・光にどう従うかを調べる。取り付け先のたどり方は種類が多いので、
// 基準姿勢を与えて同じ解決で姿勢を求め、比べる。Facing のときは facing に中心の指定を入れる。
ViewDependency ClassifyViewDependency(PluginSession& session, ViewFacing& facing);

} // namespace rs::app
