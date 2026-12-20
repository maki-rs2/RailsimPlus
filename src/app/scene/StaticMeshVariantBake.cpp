//
// StaticMeshVariantBake.cpp
//
#include "StaticMeshVariantBake.h"
#include "EmissiveSourceResolve.h"
#include "SlotBatchRow.h"
#include "StaticViewDependency.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>

#include "../../plugins/load/ModelMeshHelpers.h"
#include "../../plugins/load/PluginRenderDefinition.h"
#include "../../plugins/load/runtime/DynamicJointPlacement.h"
#include "../../plugins/load/runtime/StretchZyRuntime.h"
#include "../plugin_session/SharedStateAxes.h"

namespace rs::app {

namespace {

using rs::legacy_plugin::PluginRenderRowBounds;

std::vector<rs::core::Mat4> CollectSessionPartWorlds(
    PluginSession& session, std::vector<rs::core::Mat4>& dynamicWorlds) {
    if (session.movablePartCount == 0)
        return rs::legacy_plugin::CollectStaticPartWorlds(session.plugin);
    // Move/Rotateの可動部は、スロット経路と同じ解決(ResolveDynamicPartWorlds)で位相を
    // 目標まで進め切った姿勢にする。
    dynamicWorlds = ResolveSettledPartWorlds(
        session.plugin.def, session.moverRuntimes, session.EvaluateSwitchTriggers());
    return rs::legacy_plugin::GatherAssemblyPartWorlds(session.plugin, dynamicWorlds);
}

// 組のスイッチ状態を適用する。.rs2レイアウト等が持つ配置時点のスイッチ確定値を入れる。全スイッチ既定0のままだと
// ChangeTexture/ChangeModelがCase未選択のまま.x素のテンプレート参照を使い続け、プレースホルダ表示になる。
// 材質の焼き込み(BakeSwitchMaterials)は、定義単位で描く組でも毎回行う。行の解決と灯具の判定が読む
// セッションの状態を、前の組の値のまま残さないため。
void ApplyComboState(PluginSession& session, const std::vector<int32_t>& switchOptions,
                     std::optional<int32_t> camDistBand, std::optional<rs::world::SceneSharedSwitchValues> sharedState) {
    const rs::app::SwitchEvaluationInput bakeInput = session.ApplySwitchOptions(switchOptions, camDistBand, sharedState);
    session.BakeSwitchMaterials(bakeInput);
}

// 組(状態スロット × バンド)1つぶんの描くものの要約。定義単位で描く組は行と姿勢だけを持ち、メッシュは持たない。
struct ComboVariant {
    PluginRenderRowBounds bounds;
    rs::render::Mesh mesh;                 // 定義単位で描かない組だけ
    std::shared_ptr<StaticVariantDraw> draw; // 定義単位で描く組だけ(空の組も持つ。姿勢は空)
};

// 焼き上がりが同じバリアントがあればその添字を、無ければ末尾へ足した添字を返す。
// 定義単位で描く組は、行(選ばれた候補と材質)と描くパーツの姿勢が同じものを同じバリアントとみなす。
// 何も描かない組どうしは同じ。
uint32_t AddOrFindVariant(StaticMeshVariantSet& set, bool byDefinition, ComboVariant&& combo) {
    for (size_t i = 0; i < set.VariantCount(); ++i) {
        const bool same = byDefinition
            ? set.variantBounds[i].drawsNothing == combo.bounds.drawsNothing &&
                  (combo.bounds.drawsNothing || set.drawOfVariant[i]->DrawsSameAs(*combo.draw))
            : MeshesIdentical(set.variants[i], combo.mesh);
        if (same) return static_cast<uint32_t>(i);
    }
    set.variantBounds.push_back(combo.bounds);
    if (byDefinition) set.drawOfVariant.push_back(std::move(combo.draw));
    else set.variants.push_back(std::move(combo.mesh));
    return static_cast<uint32_t>(set.VariantCount() - 1);
}

// 現在のスイッチ状態でのパーツ定義の姿勢(def.parts と同じ並び)。可動部がなければ定義の行列、あれば静的な
// 焼き込みと同じ「位相を目標まで進め切った姿勢」。
std::vector<rs::core::Mat4> SettledDefinitionPartWorlds(PluginSession& session,
                                                        const rs::legacy_pi::ActiveTriggers& resolve) {
    if (session.movablePartCount > 0) return ResolveSettledPartWorlds(session.plugin.def, session.moverRuntimes, resolve);
    std::vector<rs::core::Mat4> partWorlds(session.plugin.def.parts.size(), rs::core::Mat4::Identity());
    for (size_t i = 0; i < partWorlds.size(); ++i)
        std::memcpy(partWorlds[i].m, session.plugin.def.parts[i].worldMat, sizeof(partWorlds[i].m));
    return partWorlds;
}

// 現在のスイッチ状態で点灯条件が真の灯具と、そのときの部品行列(def.parts と同じ並び)。
std::shared_ptr<const std::vector<StaticHeadlight>> CollectActiveHeadlights(PluginSession& session) {
    if (session.headlightAttachments.empty()) return nullptr;
    const rs::legacy_pi::ActiveTriggers resolve = session.EvaluateSwitchTriggers();
    const std::vector<rs::core::Mat4> partWorlds = SettledDefinitionPartWorlds(session, resolve);
    std::vector<StaticHeadlight> lights;
    for (const HeadlightAttachment& attachment : session.headlightAttachments) {
        if (attachment.partDefIndex < 0 || static_cast<size_t>(attachment.partDefIndex) >= partWorlds.size())
            continue;
        if (!resolve(attachment.trig)) continue;
        lights.push_back({attachment, partWorlds[static_cast<size_t>(attachment.partDefIndex)]});
    }
    if (lights.empty()) return nullptr;
    return std::make_shared<const std::vector<StaticHeadlight>>(std::move(lights));
}

// いまの組の状態から、定義単位で描くための行・パーツ定義の姿勢と、そこから求めた範囲を解く。
// 何も描かない組の draw は、姿勢が空の描画データにする。
ComboVariant ResolveDefinitionCombo(PluginSession& session) {
    // 呼び出し前に ApplySwitchOptions がスイッチの値を入れて世代を確定しているので、世代で控えた判定が今の値の結果になる。
    const rs::legacy_pi::ActiveTriggers& resolve = session.ActiveSwitchTriggers();
    ComboVariant combo;
    combo.draw = std::make_shared<StaticVariantDraw>();
    combo.draw->row = rs::legacy_plugin::ResolvePluginRenderRow(
        *session.plugin.renderDefinition, resolve, session.DayAlpha(),
        session.MaterialBakeMode() == PluginSession::BakeMode::RuntimeEvaluated,
        session.RuntimeTextureSwitches());
    combo.draw->partWorlds = SettledDefinitionPartWorlds(session, resolve);
    combo.bounds = rs::legacy_plugin::ComputeRowBounds(*session.plugin.renderDefinition, combo.draw->row,
                                                       combo.draw->partWorlds);
    if (combo.bounds.drawsNothing) combo.draw = std::make_shared<StaticVariantDraw>();
    return combo;
}

// 焼いたメッシュの範囲と空の判定を、バリアントの範囲にする。
PluginRenderRowBounds BoundsOfMesh(const rs::render::Mesh& mesh) {
    PluginRenderRowBounds bounds;
    bounds.drawsNothing = mesh.Empty();
    std::copy(std::begin(mesh.aabbMin), std::end(mesh.aabbMin), std::begin(bounds.aabbMin));
    std::copy(std::begin(mesh.aabbMax), std::end(mesh.aabbMax), std::begin(bounds.aabbMax));
    return bounds;
}

// 材質ごとの LitEmissive(組立メッシュの材質の番号)。焼いたメッシュの材質から読む。
std::vector<std::array<float, 3>> MeshEmissiveOfMaterials(const rs::render::Mesh& mesh) {
    std::vector<std::array<float, 3>> emissive(mesh.materials.size());
    for (size_t i = 0; i < mesh.materials.size(); ++i) emissive[i] = LitEmissive(mesh.materials[i]);
    return emissive;
}

// 光源の元の列から、個体の原点からの届く距離を添えた組の光源の元にする。無ければ nullptr。
std::shared_ptr<const EmissiveSourceSet> MakeEmissiveSourceSet(std::vector<EmissiveSource>&& sources) {
    if (sources.empty()) return nullptr;
    EmissiveSourceSet set;
    set.sources = std::move(sources);
    for (const EmissiveSource& source : set.sources) {
        set.radius = std::max(set.radius, source.position.Length() + source.halfU.Length() + source.halfV.Length());
    }
    return std::make_shared<const EmissiveSourceSet>(std::move(set));
}

// いまの組の自己発光の面の光源の元(個体の座標)。組立メッシュのまとまりを使う組(定義の無い組・StretchZY の組)用。
// 部品の行列は焼き込み(BakeSessionAssemblyMesh)と同じ CollectSessionPartWorlds、Emissive は材質ごとの値
// (スイッチの状態を反映済み)を使う。
std::shared_ptr<const EmissiveSourceSet> CollectEmissiveSources(PluginSession& session,
                                                                const std::vector<std::array<float, 3>>& emissive) {
    if (!session.plugin.emissiveClusters) return nullptr;
    std::vector<rs::core::Mat4> dynamicWorlds;
    const std::vector<rs::core::Mat4> partWorlds = CollectSessionPartWorlds(session, dynamicWorlds);
    std::vector<EmissiveSource> sources;
    // 焼いた結果は残り続けるので、出来上がるまで待つ。
    AppendEmissiveSources(session.plugin.emissiveClusters->Wait(), emissive,
                          [&partWorlds](std::size_t, const rs::render::EmissiveCluster& cluster) -> const rs::core::Mat4* {
                              return cluster.partIndex < partWorlds.size() ? &partWorlds[cluster.partIndex] : nullptr;
                          },
                          sources);
    return MakeEmissiveSourceSet(std::move(sources));
}

// 定義から描く組の自己発光の面の光源の元(個体の座標)。スロットと同じ AppendRowEmissiveSources で、
// 行が選んだ候補のまとまりを、パーツ定義の添字の並びの姿勢で求める。
std::shared_ptr<const EmissiveSourceSet> CollectRowEmissiveSources(
    const rs::legacy_plugin::PluginRenderDefinition& definition, const StaticVariantDraw& draw) {
    if (!definition.emissiveClusters) return nullptr;
    std::vector<EmissiveSource> sources;
    // 焼いた結果は残り続けるので、出来上がるまで待つ。
    AppendRowEmissiveSources(definition, draw.row, definition.emissiveClusters->Wait(), draw.partWorlds, nullptr, sources);
    return MakeEmissiveSourceSet(std::move(sources));
}

} // namespace

// BuildAssemblyMeshはパーツのオフセット(Joint3D/JointZY)を焼き込まず実行時に
// gPartWorldで与える前提だが、GPUインスタンス化パスは実行時のパートワールド更新を
// 経由しないため、ここで1回だけ焼き込む(漏れると静的アセンブリの回転/位置がずれる)。
rs::render::Mesh BakeSessionAssemblyMesh(PluginSession& session) {
    rs::render::Mesh mesh = session.plugin.assemblyMesh;
    std::vector<rs::core::Mat4> dynamicWorlds;
    const std::vector<rs::core::Mat4> partWorlds = CollectSessionPartWorlds(session, dynamicWorlds);
    if (session.movablePartCount > 0) {
        const std::vector<rs::render::MeshVertex> vertices =
            rs::legacy_plugin::BuildStretchZyDynamicVertices(session.plugin, dynamicWorlds);
        std::copy(vertices.begin(), vertices.end(), mesh.vertices.end() - static_cast<std::ptrdiff_t>(vertices.size()));
    }
    rs::legacy_plugin::BakeStaticPartWorlds(mesh, partWorlds);
    // モデル実寸バウンディング(ローカル空間)。Scenery選択ピッキングの共通基盤。
    mesh.ComputeAabb();
    return mesh;
}

ModelLights CollectBakedLights(PluginSession& session, const rs::render::Mesh& baked) {
    return {CollectEmissiveSources(session, MeshEmissiveOfMaterials(baked)), CollectActiveHeadlights(session)};
}

rs::render::Mesh BakeDefaultAssemblyMesh(PluginSession& session) {
    const rs::app::SwitchEvaluationInput bakeInput = session.ApplySwitchOptions({}, std::nullopt, std::nullopt);
    session.BakeSwitchMaterials(bakeInput);
    if (!session.plugin.hasAssembly) return {};
    return BakeSessionAssemblyMesh(session);
}

namespace {

// いまの組の描くものを求める。定義単位で描く組は、メッシュを焼かずに行と姿勢だけで求める。
ComboVariant MakeCombo(PluginSession& session, bool byDefinition) {
    if (byDefinition) return ResolveDefinitionCombo(session);
    ComboVariant combo;
    combo.mesh = BakeSessionAssemblyMesh(session);
    combo.bounds = BoundsOfMesh(combo.mesh);
    return combo;
}

// 向きを変える組の範囲を、向きを変えても収まる大きさへ広げる。definition があれば行と姿勢から、無ければ焼いたメッシュから求める。
void ExpandVariantBounds(StaticMeshVariantSet& set, const ViewFacing& facing,
                         const rs::legacy_plugin::PluginRenderDefinition* definition) {
    for (size_t i = 0; i < set.VariantCount(); ++i) {
        PluginRenderRowBounds& bounds = set.variantBounds[i];
        if (definition == nullptr) {
            ExpandFacingBounds(facing, set.variants[i]);
            bounds = BoundsOfMesh(set.variants[i]);
            continue;
        }
        if (bounds.drawsNothing) continue;
        const StaticVariantDraw& draw = *set.drawOfVariant[i];
        float radiusSquared = 0.0f;
        rs::legacy_plugin::ForEachRowBakedPosition(*definition, draw.row, draw.partWorlds, [&](const float position[3]) {
            radiusSquared = std::max(radiusSquared, FacingDistanceSquared(facing, position));
        });
        ExpandFacingBounds(facing, radiusSquared, bounds.aabbMin, bounds.aabbMax);
    }
}

} // namespace

rs::render::Mesh BuildPreviewMesh(PluginSession& session, const std::vector<int32_t>& switchOptions) {
    const rs::app::SwitchEvaluationInput input = session.ApplySwitchOptions(switchOptions);
    if (!DrawsFromDefinitionRow(session)) {
        session.BakeSwitchMaterials(input);
        return session.plugin.hasAssembly ? BakeSessionAssemblyMesh(session) : rs::render::Mesh();
    }
    // 行の解決が読む状態(スイッチの値・昼夜係数・材質の焼き込みの方式)は、読込直後の既定値と上の適用で揃う。
    const ComboVariant combo = ResolveDefinitionCombo(session);
    if (combo.bounds.drawsNothing) return {};
    return rs::legacy_plugin::BuildRowMesh(*session.plugin.renderDefinition, combo.draw->row, combo.draw->partWorlds);
}

bool BakeStaticMeshVariants(PluginSession& session, const std::vector<int32_t>& switchOptions,
                            StaticMeshVariantSet& out, bool stationRuntimeConstant) {
    out = StaticMeshVariantSet();
    // 今の hasAssembly は前回の焼き込み(空のモデルを選んだバンド等)で false のまま残りうるので、
    // セッションを使い回しても毎回読み直した場合と同じ判定になるよう読込直後の値を見る。
    if (!session.plugin.ok || !session.plugin.hasAssemblyAtLoad) return false;
    const StaticEligibility eligibility =
        ComputeStaticEligibility(session.plugin.def, session.hasTimeDrivenMovers,
                                 stationRuntimeConstant);
    if (!eligibility.IsBakeableExceptAnimation()) return false;

    const bool referencesCamDist = session.ReferencesCamDist();
    // 定義上は参照するのに登録が無い食い違いは対象外にする。
    if (!referencesCamDist && eligibility.referencesCamDistBand) return false;
    if (referencesCamDist && !session.CamDistQuantizationSafe()) return false;
    const uint32_t sharedStateMask = SharedStateAxisMask(session.SystemSwitches());
    if (sharedStateMask == 0 && eligibility.referencesSharedStateAxis) return false;

    // 定義単位で描く組は、組のメッシュを焼かず、行とパーツ定義の姿勢で持つ。
    const bool byDefinition = DrawsFromDefinitionRow(session);

    if (referencesCamDist) out.bandStarts = session.CamDistBandStarts();
    out.sharedStateMask = sharedStateMask;
    const size_t stateCount = SharedStateSlotCount(sharedStateMask);
    const size_t bandCount = out.BandCount();
    out.variantOfBand.reserve(stateCount * bandCount);
    bool drawsFixed = false; // 向きを変えないメッシュを描く組があるか
    for (size_t state = 0; state < stateCount; ++state) {
        std::optional<rs::world::SceneSharedSwitchValues> sharedState;
        if (sharedStateMask != 0) sharedState = SharedStateSlotValues(sharedStateMask, state);
        for (size_t band = 0; band < bandCount; ++band) {
            std::optional<int32_t> bandStart;
            if (referencesCamDist) bandStart = out.bandStarts[band];
            ApplyComboState(session, switchOptions, bandStart, sharedState);
            ComboVariant combo = MakeCombo(session, byDefinition);
            // 実行中に変わるのはバンドと共有状態だけなので、全部の組で動かなければ、このスイッチ値の
            // 配置でアニメは動かない。スイッチ値が変わると別の組として判定し直す。
            const bool animated = AnySetAnimationActive(session);
            ViewFacing facing;
            const ViewDependency dependency = !animated && eligibility.referencesViewFrame
                ? ClassifyViewDependency(session, facing) : ViewDependency::None;
            bool supported = !animated && dependency != ViewDependency::Unsupported;
            // 配置の行列は組(バンド・状態)を移っても同じ作り方なので、描くメッシュがある組は、全部が向きを
            // 変えないか、全部が同じ中心で向きを変えるかのどちらか。何も描かない組はどちらでもよい。
            if (supported && !combo.bounds.drawsNothing) {
                if (dependency == ViewDependency::Facing) {
                    supported = !drawsFixed && (!out.facing || SameViewFacing(*out.facing, facing));
                    if (out.facing) facing.tilts = facing.tilts || out.facing->tilts;
                    out.facing = facing;
                } else {
                    supported = !out.facing;
                    drawsFixed = true;
                }
            }
            if (!supported) {
                out = StaticMeshVariantSet();
                return false;
            }
            // 自己発光の面は、いまの組の状態で控える(ChangeModel で組ごとにまとまりと材質の番号が変わる)。
            std::shared_ptr<const EmissiveSourceSet> emissive = byDefinition
                ? CollectRowEmissiveSources(*session.plugin.renderDefinition, *combo.draw)
                : CollectEmissiveSources(session, MeshEmissiveOfMaterials(combo.mesh));
            const uint32_t variant = AddOrFindVariant(out, byDefinition, std::move(combo));
            out.variantOfBand.push_back(variant);
            // 灯具の点灯条件は、いまの組の状態で判定する(_NIGHTなどの値が組ごとに違うため)。
            out.headlightsOfVariant.push_back(CollectActiveHeadlights(session));
            out.emissiveOfVariant.push_back(std::move(emissive));
            // 灯具と自己発光の面の位置は配置の行列から1回だけ求めるので、向きを変える組では持てない。
            if (dependency == ViewDependency::Facing &&
                (out.headlightsOfVariant.back() || out.emissiveOfVariant.back())) {
                out = StaticMeshVariantSet();
                return false;
            }
        }
    }
    if (out.facing) ExpandVariantBounds(out, *out.facing, byDefinition ? session.plugin.renderDefinition.get() : nullptr);
    // 向きを変える組の範囲を広げたあとで、外接球を求める。
    for (size_t i = 0; i < out.drawOfVariant.size(); ++i) {
        StaticVariantDraw& draw = *out.drawOfVariant[i];
        if (draw.partWorlds.empty()) continue;
        draw.SetBoundRadius(out.variantBounds[i].aabbMin, out.variantBounds[i].aabbMax);
    }
    out.definition = session.plugin.renderDefinition;
    out.hasMovableParts = session.movablePartCount > 0;
    return true;
}

} // namespace rs::app
