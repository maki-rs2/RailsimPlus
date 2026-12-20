//
// SessionFrameStep.h - 1つのプラグイン(PluginSession)を1フレーム進める手順
//
// シーンの情景スロット(SceneSceneryRuntime)が使う手順の部品。手順は3段に分かれていて、
// 呼び出し側が段の間に自分の処理を挟む。
//   1. ConfirmSessionSwitches   : スイッチの世代と可動部の発動判定の確定。
//   2. UpdateSessionPose        : 可動部・Joint3D・音源の位置。
//   3. ApplySessionMaterial / ApplySessionAnimation : 材質とアニメのGPUへの反映。
// 1と2を分けるのは、情景が1と2の間で「動いていないスロットの不変スキップ」をして、
// 大量の静止した情景の姿勢計算を省くため。
//
#pragma once

#include <cstdint>
#include <vector>

#include "../../core/Math.h"
#include "../../render/pipeline/MeshPipeline.h"
#include "PluginRuntimeApplier.h"

namespace rs::app {

class App;
struct PluginSession;
struct SystemJointFrames;

// すべての可動部(mover)が静止しているか(位相・回転がこれ以上動かない)。
bool AllMoversSettled(const PluginSession& session);

// 可動部の時間駆動の回転に掛ける速度倍率(常に等倍)。
inline constexpr float kDynamicRotateSpeedScale = 1.0f;

// 1. スイッチの世代を確定し(RefreshSwitchGeneration)、可動部の発動判定を済ませる。
// ChangeModel による組み立ての作り直し(PluginSession::UpdateDynamicModels)は含めない。
// 組み立てが要る組(SlotNeedsAssembly)だけ、呼び出し側が世代の確定後に行う。
void ConfirmSessionSwitches(PluginSession& session);

struct SessionPoseInput {
    float dt = 0.0f;                  // このフレームの経過秒(可動部の位相を進める)
    double clockSecondsOfDay = 0.0;   // 時計の針などに渡す時刻[秒]
    rs::core::Mat4 entityWorld = rs::core::Mat4::Identity(); // 配置の行列
    bool continuousMotion = false;    // 可動部が動いているか(音源の速度を位置の差分から求めるか)
    const SystemJointFrames* worldFrames = nullptr;
};

struct SessionPose {
    // plugin.def.parts と同じ並びの、配置の行列を掛ける前のパーツ行列(Joint3D・可動部込み)。
    std::vector<rs::core::Mat4> dynamicWorlds;
};

// パーツごとのGPU向けパーツ行列(dynamicWorlds[i] に配置の行列を掛けたワールド行列と、平行移動を除いた法線行列)。
// dynamicWorlds は plugin.def.parts と同じ並び。
// BuildAssemblyPartXforms は plugin.assemblyPlacements と同じ並び(スロットのメッシュを描く)。
std::vector<rs::render::PartXform> BuildAssemblyPartXforms(const PluginSession& session,
                                                           const std::vector<rs::core::Mat4>& dynamicWorlds,
                                                           const rs::core::Mat4& entityWorld);
// BuildDefinitionPartXforms は plugin.def.parts と同じ並び(定義単位のバッチを描く)。partCount に満たない分は単位行列。
std::vector<rs::render::PartXform> BuildDefinitionPartXforms(size_t partCount,
                                                             const std::vector<rs::core::Mat4>& dynamicWorlds,
                                                             const rs::core::Mat4& entityWorld);

// パーツ定義の添字 partIndex のワールド行列(dynamicWorlds[partIndex] に配置の行列を掛けたもの。足りない分は単位行列を使う)。
// BuildDefinitionPartXforms の元の行列で、発光面の光源の元も同じ行列を使う。
// ピッキングの箱(テストにも使う)が、アプリ本体を含めずに使えるようにヘッダに置く。
inline rs::core::Mat4 DefinitionPartWorld(size_t partIndex, const std::vector<rs::core::Mat4>& dynamicWorlds,
                                          const rs::core::Mat4& entityWorld) {
    return rs::core::Mat4::Mul(partIndex < dynamicWorlds.size() ? dynamicWorlds[partIndex] : rs::core::Mat4::Identity(),
                               entityWorld);
}

// 2. 可動部とJoint3Dを今フレームの姿勢へ解決し(ResolveDynamicPartWorlds)、音源のワールド位置を
// 更新する(UpdateSoundEffectWorldPositions)。GPU向けのパーツ行列は、使う側が Build*PartXforms で作る。
// 1回の更新で解いた結果を各用途に共有する(可動部の位相が進むため、同じ更新の中で重複して呼ばないこと)。
SessionPose UpdateSessionPose(PluginSession& session, const SessionPoseInput& input);

// 材質とアニメが同じスイッチ入力・書き込み先を使うための受け渡し。
struct SessionMaterialApplication {
    SessionRuntimeSink sink;
    SessionRuntimeEvaluation evaluation;
    // 定義と行から作ったメッシュへ書くときの経路(無ければ組み立ての番号)。呼び出し側のものを指す。
    const RowMaterialRoute* route = nullptr;
};

// 材質は世代変更時または force、時間駆動アニメがあるときに流し直す。route は PluginRuntimeApplier.h の RowMaterialRoute。
SessionMaterialApplication ApplySessionMaterial(App& app, rs::render::MeshPipeline& pipeline,
                                                PluginSession& session, uint64_t appliedMaterialGeneration,
                                                bool force, const RowMaterialRoute* route = nullptr);
// 材質を反映した後にアニメを重ね、反映済み世代を更新する。戻り値は hasTimedAnimation。
bool ApplySessionAnimation(PluginSession& session, uint64_t& appliedMaterialGeneration,
                            const SessionMaterialApplication& application);

} // namespace rs::app
