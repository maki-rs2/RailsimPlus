#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../plugin_session/PluginRuntimeApplier.h"
#include "../../plugins/load/PluginRenderDefinition.h"
#include "SceneSlotPool.h"
#include "SlotDrawReason.h"

namespace rs::app {

class App;
struct PluginSession;
struct PreloadTextureSet;

// バッチの作成と行の解決の計測。
struct SlotBatchResolveStats {
    size_t staticOverrideResolves = 0;
    size_t staticOverrideCacheHits = 0;
    std::chrono::nanoseconds staticOverrideResolveTime{};
    std::chrono::nanoseconds animationOverlayTime{};
    std::chrono::nanoseconds textureOverrideTime{};
    std::chrono::nanoseconds ensureBatchTime{};
    size_t ensureBatchCalls = 0;
    size_t ensureBatchFailures = 0;
};

// スロットごとの、材質の上書き・描くサブメッシュ列の控え。行は SlotRowCache が持つ。切り替えが無い間は解き直さない。
struct SlotBatchRowCache {
    std::string batchKey;
    uint64_t switchGeneration = 0;
    SceneMaterialOverrides overrides;
    uint64_t batchGeneration = 0;
    uint64_t residencyGeneration = 0;
    std::vector<SessionMaterialPlacement> placements;
    size_t submeshSequence = 0;
    bool rowTexturesReady = false;
    // rowTexturesReady が偽のとき、見送った時点のバッチの常駐画像数。増えたら行のサブメッシュ列を試し直す。
    size_t rowTextureProbe = 0;
    // 直近の ResolveSlotBatchRow が返した、画像の番号まで解決済みの上書き値(アニメを重ねたあと)。
    SceneMaterialOverrides resolved;
};

// 定義と行から描くものを決められる組か。定義が無い組と StretchZY の組(動的なものを含む)は、
// 定義の行にメッシュが入らないので、焼き込み済みの組み立てから決める。
bool DrawsFromDefinitionRow(const PluginSession& session);

// スイッチの世代・定義・個体の世代が変わったときだけ、行を解き直して返す。バッチ(GPU)に依存しない。
// 定義が無い組は nullptr。
const rs::legacy_plugin::PluginRenderRow* EnsureSlotRow(const PluginSession& session,
                                                        uint64_t residencyGeneration, SlotRowCache& cache);
// スロットの行を引く。スロットが持つ控え(slot.rowCache)と個体の世代を使うので、スロットを持つ側はこちらだけを呼ぶ。
const rs::legacy_plugin::PluginRenderRow* EnsureSlotRow(const SceneSlotPool::Slot& slot);

// 何も描かないか。定義の行から決められる組は行から、そうでない組は組み立てから決める。
// row は EnsureSlotRow の結果(決められない組では使わない)。
bool SlotDrawsNothing(const PluginSession& session, const rs::legacy_plugin::PluginRenderRow* row);

// 定義の行から描く組(組み立てが要らない組)で、今の行が何も描かないか。真なら、描く側は GPU へ上げずに
// スロットを隠す(失敗の印は立てない)。行の候補が変われば、次のフレームの判定で描けるようになる。
// row は EnsureSlotRow の結果。
bool RowSlotDrawsNothing(const SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row);

// セッションから決まる入力(DynamicStretchZy・定義・何も描かないか)を埋める。row は EnsureSlotRow の結果。
// 継手の参照が未解決のパーツを理由にするのは車両だけなので、isTrainCar は slot.isTrainCar を渡す(JointForcesAssembly)。
SlotDrawCandidate MakeSlotDrawCandidate(const PluginSession& session, bool isTrainCar,
                                        const rs::legacy_plugin::PluginRenderRow* row);

// 車両と動く部品を持つ情景の個体が、読込の時点で定義単位のバッチで描けるか(スロットの状態で決まる条件だけを見る)。
// 描けるなら、GPU のメッシュを上げない。ハイライト中などで後からスロットで描くことになったときに、描く段が上げる。
// isTrainCar は MakeSlotDrawCandidate と同じ。
bool CanDrawSlotByBatch(const PluginSession& session, bool isTrainCar);

// 継手の参照が未解決のパーツを持つ車両か。持つ車両は、定義から行を決められても組み立てから描く。
// 組み立てが要るかの判定(SlotNeedsAssembly・MakeSlotDrawCandidate)は、継手についてはこの関数だけを見る。
bool JointForcesAssembly(const PluginSession& session, bool isTrainCar);

// スロットで描くときに、組み立て(plugin.assemblyMesh・組み立ての並びのパーツ行列・組み立ての番号の材質)が要るか。
// 定義が無い組・StretchZY・DynamicStretchZy と、継手の参照が未解決のパーツを持つ車両が要る。
// これ以外の組は、定義と行から作るメッシュと、バッチと同じパーツ行列・材質を使う。
// row は EnsureSlotRow の結果(定義から行を決められない組では nullptr)。
bool SlotNeedsAssembly(const SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row);

// スロットの GPU メッシュを手放した(解放した・作り直す)ときに呼ぶ。メッシュが無い状態にして、上げたメッシュの控え
// (slot.rowMesh のキー・材質の配置・対応表)も捨てる。メッシュを手放す場所は、GPU 側の解放と合わせてこれを呼ぶ。
void ReleaseSlotMeshState(SceneSlotPool::Slot& slot);

// 組み立てが要る組だけ、今のスイッチ値で ChangeModel の候補を評価し直して組み立てを作り直す(PluginSession::UpdateDynamicModels)。
// 作り直したら真を返す(呼び出し側の dirty を立てる)。定義を持つ組は組み立てを読まないので何もしない
// (行の候補の変化は RequestSlotMeshIfOutdated が拾う)。row は EnsureSlotRow の結果で、スイッチの世代を確定した後に引くこと。
bool UpdateSlotDynamicModels(SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row);

// スロットのメッシュを上げ直す必要が出たか(行の候補の並びが変わった、組み立てと行の切り替わりなど)。
// 真を返すときは、要求したキーを slot.rowMesh.requestedKey に書く(判定のほかに、この書き込みをする)。
// 立ったら呼ぶ側の dirty を立てる。上げ直し自体は UploadSceneMeshToGpu の待たない差し替えに任せる。
// 同じ候補の並びで要求を繰り返さない(上げ直しの失敗は呼ぶ側の失敗の印が止める)。row は EnsureSlotRow の結果。
bool RequestSlotMeshIfOutdated(SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row);

// スロットのメッシュを GPU へ上げる。メッシュが無かったスロットへ上げたときは、切り替えで使う画像も先読みする。
// 組み立てが要らない組は、定義と行から作るメッシュ(row は EnsureSlotRow の結果)を上げ、材質の対応表を slot.rowMesh へ残す。
// 上げられたら hasGpuMesh を立てて真を返す。dirty や失敗の印は呼ぶ側が持つ。
bool UploadSlotMesh(App& app, SceneSlotPool::Slot& slot, size_t slotIndex,
                    const rs::legacy_plugin::PluginRenderRow* row);

// 上げたメッシュへ材質を書く経路。定義と行から作ったメッシュを上げているときだけ持つ(組み立てなら nullopt)。
std::optional<RowMaterialRoute> SlotRowMaterialRoute(const SceneSlotPool::Slot& slot);

// 組み立ての並びのパーツ行列(車両は BuildCarPartTransforms)を作る必要があるか。組み立てが要る組と、GPU に
// 上がっているのが組み立てのメッシュの組(行のメッシュの上げ直しに失敗したときなど)は、その行列で描く。
// 描く側は SlotRowMaterialRoute が nullopt のとき組み立ての並びの行列を使うので、同じ情報(slot.rowMesh)から決める。
bool SlotUsesAssemblyPartWorlds(const SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row);

// バッチで描いている個体が GPU のメッシュを持つあいだ、フレームを数える。スロットで描き直したら slot.batchedFramesWithMesh を
// 0へ戻す。一定フレーム続いたらメッシュを解放して隠し(GPU の完了は待たない)、解放したら真を返す。
bool ReleaseIdleBatchedSlotMesh(App& app, SceneSlotPool::Slot& slot, size_t slotIndex);

// スロットの定義単位のバッチのキー。車両と情景で接頭辞が違う。定義が無ければ空。
std::string SlotBatchKey(const SceneSlotPool::Slot& slot);

// 定義のバッチを作る(画像の先読みはしない)。preload は画像の枠の数を決めるのに使う。
bool CreateDefinitionBatch(App& app, const std::string& batchKey, const PluginSession& session,
                           const rs::legacy_plugin::PluginRenderDefinition& definition,
                           const PreloadTextureSet& preload);

// 画像を一度に読む組の数。読んだ画像は、登録するまで画像のキャッシュ(上限あり)に置くので、小分けにする。
inline constexpr size_t kPreloadEntriesPerStep = 8;

// 作ったバッチへ、preload の通し番号[begin, end)の画像を読んで登録する。デコードは並列に行う。
void PreloadDefinitionBatchTextures(App& app, const std::string& batchKey, const PreloadTextureSet& preload,
                                    size_t begin, size_t end);

// 定義のバッチが無ければ作る(切り替えで使う画像も先に登録する)。作れていれば真。
bool EnsureDefinitionBatch(App& app, const std::string& batchKey, const PluginSession& session,
                           const rs::legacy_plugin::PluginRenderDefinition& definition,
                           SlotBatchResolveStats& stats);

enum class SlotRowStatus { Ready, Unavailable, RowTexture, Upload };

// 行の解決が失敗したとき、スロットで描く理由。
TrainBatchFallbackReason SlotRowFailureReason(SlotRowStatus status);

struct SlotRowResult {
    SlotRowStatus status = SlotRowStatus::Ready;
    // 行・材質の上書きを解き直したか(切り替え・バッチの作り直し・個体の入れ替え)。
    bool changed = false;
};

// セッションの今のスイッチ値から、スロットの行・個体の上書き・描くサブメッシュ列を解く。
// 成功したら cache.resolved に、バッチの画像の番号まで入った上書きの値が入る。
SlotRowResult ResolveSlotBatchRow(App& app, const std::string& batchKey, SceneSlotPool::Slot& slot,
                                  const rs::legacy_plugin::PluginRenderDefinition& definition,
                                  SlotBatchRowCache& cache, SlotBatchResolveStats& stats);

} // namespace rs::app
