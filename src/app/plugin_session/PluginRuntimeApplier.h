//
// PluginRuntimeApplier.h - ChangeTexture/ChangeMaterial/SetAnimationの実行時反映
//
// PluginSession(1プラグイン分の読込結果+ランタイム+スイッチ表)を評価し、GPU常駐の
// マテリアル/UVを書き換える。1フレームの手順(スイッチ確定→姿勢→材質とアニメ)は
// SessionFrameStep.h がこの関数群を呼んで組み立てる。
//
#pragma once

#include <string>
#include <chrono>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "../../render/mesh/Mesh.h"
#include "../../render/pipeline/MeshPipeline.h"
#include "PluginSwitchTable.h"
#include "SessionMaterialPlacement.h"

namespace rs::legacy_plugin {
struct MaterialApplyResult;
struct AnimationApplyResult;
class PartMaterialRuntime;
struct PluginRenderDefinition;
struct PluginRenderRow;
}

namespace rs::app {

class App;
struct PluginSession;

// 評価と対象選択を共有し、書き込み先だけを呼び出し側に任せる。
struct SessionRuntimeSink {
    std::function<void(bool)> beginMaterials;
    std::function<void(uint32_t, const rs::legacy_plugin::MaterialApplyResult&)> material;
    std::function<void()> beginAnimations;
    std::function<void(uint32_t, const rs::legacy_plugin::AnimationApplyResult&, bool)> animation;
    // 書き込み先が前回のアニメの結果を持ち続けるか。持ち続けるなら、時間で動くアニメが無く、
    // 材質も適用し直していない呼び出しではアニメを書き直さない。呼ぶたびに結果を作り直す
    // 書き込み先(インスタンスの上書きを組み立てる経路)は偽のままにする。
    bool retainsAnimation = false;
    // 書き込み先が、スイッチの世代が変わらない呼び出しでは材質の結果を使わないか。真なら、その呼び出しでは
    // 材質を評価しない(beginMaterials は呼ぶ)。
    bool usesMaterialsOnlyOnChange = false;
};

struct SessionRuntimeTimings {
    std::chrono::nanoseconds materials{};
    std::chrono::nanoseconds animations{};
};

struct SessionRuntimeEvaluation {
    // この呼び出しで材質を書き込み先へ適用し直したか。
    bool materialsReapplied = false;
    std::chrono::steady_clock::time_point materialStart;
    std::chrono::steady_clock::time_point animationStart;
};

struct SessionMaterialLayout {
    std::span<const SessionMaterialPlacement> placements;
    std::span<const uint32_t> dynamicMaterialIndices;
    size_t materialCount = 0;
    // 共有ランタイムでは、個体ごとの世代番号をキャッシュの鍵にできない。
    bool cacheMaterials = true;
    // cacheMaterials が偽のときの、個体ごとの結果の控え。無ければ毎回評価する。
    RowMaterialResultCache* resultCache = nullptr;
};

// route の対応表で、評価の番号(結合メッシュの番号)を上げたメッシュの番号へ写す。route が無ければそのまま。
// 写し先が無い番号なら偽(書かない)。
bool MapRowMaterialIndex(const RowMaterialRoute* route, uint32_t& index);

std::vector<SessionMaterialPlacement> BuildSessionMaterialPlacements(const PluginSession& session);
std::vector<SessionMaterialPlacement> BuildSessionMaterialPlacements(
    const rs::legacy_plugin::PluginRenderDefinition& definition, const rs::legacy_plugin::PluginRenderRow& row);
void EvaluateSessionMaterial(PluginSession& session, const SessionMaterialLayout& layout,
                             uint64_t appliedGeneration, const SessionRuntimeSink& sink, bool force,
                             SessionRuntimeEvaluation& evaluation, SessionRuntimeTimings* timings = nullptr);
bool EvaluateSessionAnimation(PluginSession& session, const SessionMaterialLayout& layout,
                              uint64_t& appliedGeneration, const SessionRuntimeSink& sink,
                              const SessionRuntimeEvaluation& evaluation, SessionRuntimeTimings* timings = nullptr);

// route があるときは、書き込み先の番号を route の対応表で写す(定義と行から作ったメッシュ)。
// 無ければ、組み立ての番号のまま書く。
SessionRuntimeSink CreateSceneRuntimeSink(App& app, rs::render::MeshPipeline& pipeline,
                                          const RowMaterialRoute* route = nullptr);

// route があるときは、組み立ての配置の代わりに route の配置で評価する(共有ランタイムなので、結果は個体ごとに作り直す)。
void EvaluateSessionMaterial(PluginSession& session, uint64_t appliedGeneration,
                             const SessionRuntimeSink& sink, bool force,
                             SessionRuntimeEvaluation& evaluation, SessionRuntimeTimings* timings = nullptr,
                             const RowMaterialRoute* route = nullptr);
bool EvaluateSessionAnimation(PluginSession& session, uint64_t& appliedGeneration,
                              const SessionRuntimeSink& sink, const SessionRuntimeEvaluation& evaluation,
                              SessionRuntimeTimings* timings = nullptr, const RowMaterialRoute* route = nullptr);

// パイプライン固有のテクスチャ枠への解決は、共通評価の結果を受け取ってから行う。
bool ApplySceneRuntime(App& app, rs::render::MeshPipeline& pipeline,
                        PluginSession& session, uint64_t& appliedGeneration, bool force,
                        SessionRuntimeTimings* timings = nullptr, const RowMaterialRoute* route = nullptr);

struct SceneMaterialOverrides {
    std::vector<rs::render::InstanceMatOverride> values;
    struct TextureOverride {
        size_t valueIndex = 0;
        bool useTexture = false;
        std::string basePath;
        std::string normalPath;
        std::string pbrPath;
        // ChangeTexture が組み立てた法線/ORMを使ってよいか(今のEnvMap/BumpMap指定による)。
        // 偽なら、バッチが画像を張ったあとに MatData の使用フラグを落とす。
        bool allowNormal = true;
        bool allowOrm = true;
        bool operator==(const TextureOverride&) const = default;
    };
    std::vector<TextureOverride> textureOverrides;
};

// GPU状態を変更せず、バッチ用の個体別マテリアル値だけを解決する。
SceneMaterialOverrides ResolveSceneMaterialOverrides(
    PluginSession& session, const std::vector<rs::render::MatData>& baseMaterialData,
    uint64_t& appliedGeneration, SceneMaterialOverrides& staticOverrides, bool force,
    SessionRuntimeTimings* timings = nullptr);
SceneMaterialOverrides ResolveSceneMaterialOverrides(
    PluginSession& session, const SessionMaterialLayout& layout,
    const std::vector<rs::render::MatData>& baseMaterialData,
    uint64_t& appliedGeneration, SceneMaterialOverrides& staticOverrides, bool force,
    SessionRuntimeTimings* timings = nullptr);

} // namespace rs::app
