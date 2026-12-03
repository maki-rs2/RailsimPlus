//
// StaticMeshVariantBake.cpp
//
#include "StaticMeshVariantBake.h"
#include "EmissiveSourceResolve.h"
#include "SceneryTemplateMesh.h"
#include "ParsedPluginCache.h"
#include "TrainPreviewModel.h"
#include "../../world/scene/SceneEntitySerialize.h"
#include "../../world/alignment/TrackGraph.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>
#include <utility>

#include "../../plugins/load/ModelMeshHelpers.h"
#include "../../plugins/load/runtime/DynamicJointPlacement.h"
#include "../../plugins/load/runtime/LabeledFrameResolver.h"
#include "../../plugins/load/runtime/StretchZyRuntime.h"
#include "../plugin_session/SharedStateAxes.h"

namespace rs::app {

namespace {

std::vector<rs::core::Mat4> CollectSessionPartWorlds(
    PluginSession& session, std::vector<rs::core::Mat4>& dynamicWorlds) {
    if (session.movablePartCount == 0)
        return rs::legacy_plugin::CollectStaticPartWorlds(session.plugin);
    // Move/Rotateの可動部は、スロット経路と同じ解決(ResolveDynamicPartWorlds)で位相を
    // 目標まで進め切った姿勢にする。
    const rs::legacy_pi::SwitchResolver resolve = session.Resolver();
    dynamicWorlds = ResolveSettledPartWorlds(
        session.plugin.def, session.moverRuntimes, resolve, session.SwitchGeneration());
    return rs::legacy_plugin::GatherAssemblyPartWorlds(session.plugin, dynamicWorlds);
}

// 現在のスイッチ状態を焼き込み、パートワールドとAABBまで済ませたメッシュを返す。
rs::render::Mesh BakeOne(PluginSession& session, const std::vector<int32_t>& switchOptions,
                         std::optional<int32_t> camDistBand,
                         std::optional<rs::world::SceneSharedSwitchValues> sharedState) {
    // .rs2レイアウト等が持つ配置時点のスイッチ確定値を焼き込む。全スイッチ既定0のままだと
    // ChangeTexture/ChangeModelがCase未選択のまま.x素のテンプレート参照を使い続け、
    // プレースホルダ表示になる。
    const rs::app::SwitchEvaluationInput bakeInput = session.ApplySwitchOptions(switchOptions, camDistBand, sharedState);
    session.BakeSwitchMaterials(bakeInput);
    return BakeSessionAssemblyMesh(session);
}

// 焼き上がりが同じメッシュがvariantsにあればその添字を、無ければ末尾へ足した添字を返す。
uint32_t AddOrFindVariant(StaticMeshVariantSet& set, rs::render::Mesh&& mesh) {
    for (size_t i = 0; i < set.variants.size(); ++i) {
        if (MeshesIdentical(set.variants[i], mesh)) return static_cast<uint32_t>(i);
    }
    set.variants.push_back(std::move(mesh));
    return static_cast<uint32_t>(set.variants.size() - 1);
}

// 現在のスイッチ状態で点灯条件が真の灯具と、そのときの部品行列(def.parts と同じ並び)。
// 可動部がなければ定義の行列、あれば静的な焼き込みと同じ「位相を目標まで進め切った姿勢」。
std::shared_ptr<const std::vector<StaticHeadlight>> CollectActiveHeadlights(PluginSession& session) {
    if (session.headlightAttachments.empty()) return nullptr;
    std::vector<rs::core::Mat4> partWorlds(session.plugin.def.parts.size(), rs::core::Mat4::Identity());
    const rs::legacy_pi::SwitchResolver resolve = session.Resolver();
    if (session.movablePartCount > 0) {
        partWorlds = ResolveSettledPartWorlds(session.plugin.def, session.moverRuntimes, resolve,
                                              session.SwitchGeneration());
    } else {
        for (size_t i = 0; i < partWorlds.size(); ++i)
            std::memcpy(partWorlds[i].m, session.plugin.def.parts[i].worldMat, sizeof(partWorlds[i].m));
    }
    std::vector<StaticHeadlight> lights;
    for (const HeadlightAttachment& attachment : session.headlightAttachments) {
        if (attachment.partDefIndex < 0 || static_cast<size_t>(attachment.partDefIndex) >= partWorlds.size())
            continue;
        if (!rs::legacy_pi::IsTriggerActive(attachment.trig, resolve)) continue;
        lights.push_back({attachment, partWorlds[static_cast<size_t>(attachment.partDefIndex)]});
    }
    if (lights.empty()) return nullptr;
    return std::make_shared<const std::vector<StaticHeadlight>>(std::move(lights));
}

// いま焼いた組の自己発光の面の光源の元(個体の座標)。部品の行列は焼き込み(BakeSessionAssemblyMesh)と同じ
// CollectSessionPartWorlds、Emissive は焼いたメッシュの材質(スイッチの状態を焼き込み済み)を使う。
std::shared_ptr<const EmissiveSourceSet> CollectBakedEmissive(PluginSession& session, const rs::render::Mesh& baked) {
    if (!session.plugin.emissiveClusters) return nullptr;
    std::vector<rs::core::Mat4> dynamicWorlds;
    const std::vector<rs::core::Mat4> partWorlds = CollectSessionPartWorlds(session, dynamicWorlds);
    std::vector<std::array<float, 3>> emissive(baked.materials.size());
    for (size_t i = 0; i < baked.materials.size(); ++i) emissive[i] = LitEmissive(baked.materials[i]);
    EmissiveSourceSet set;
    // 焼いた結果は残り続けるので、出来上がるまで待つ。
    AppendEmissiveSources(session.plugin.emissiveClusters->Wait(), emissive,
                          [&partWorlds](std::size_t, const rs::render::EmissiveCluster& cluster) -> const rs::core::Mat4* {
                              return cluster.partIndex < partWorlds.size() ? &partWorlds[cluster.partIndex] : nullptr;
                          },
                          set.sources);
    if (set.sources.empty()) return nullptr;
    for (const EmissiveSource& source : set.sources) {
        set.radius = std::max(set.radius, source.position.Length() + source.halfU.Length() + source.halfV.Length());
    }
    return std::make_shared<const EmissiveSourceSet>(std::move(set));
}

// 現在のスイッチ状態で発動条件が真のSetAnimationがあるか。静的バッチは時間で材質を更新できない。
bool AnySetAnimationActive(const PluginSession& session) {
    const rs::legacy_pi::SwitchResolver resolve = session.Resolver();
    bool active = false;
    for (const rs::legacy_pi::ModelPart& part : session.plugin.def.parts) {
        part.ForEachSetAnimation([&](const rs::legacy_pi::SetAnimationCustomizer& animation) {
            active = active || rs::legacy_pi::IsTriggerActive(animation.trig, resolve);
        });
    }
    return active;
}

// 描くパーツ(合成メッシュに入っているパーツと、点灯する灯具のパーツ)の番号。StretchZY があれば、頂点が
// 複数のパーツの姿勢で決まるので、全パーツを描くとみなして stretch を真にする。
std::vector<size_t> CollectDrawnParts(const PluginSession& session, const rs::legacy_pi::SwitchResolver& resolve,
                                      bool& stretch) {
    const size_t partCount = session.plugin.def.parts.size();
    std::vector<size_t> drawn;
    stretch = false;
    const auto add = [&drawn, partCount](int part) {
        if (part >= 0 && static_cast<size_t>(part) < partCount) drawn.push_back(static_cast<size_t>(part));
    };
    for (const rs::legacy_plugin::LoadedPlugin::PartPlacement& placement : session.plugin.assemblyPlacements) {
        if (placement.partDefIndex < 0) stretch = true;
        add(placement.partDefIndex);
    }
    if (stretch) {
        for (size_t part = 0; part < partCount; ++part) add(static_cast<int>(part));
    }
    for (const HeadlightAttachment& attachment : session.headlightAttachments) {
        if (rs::legacy_pi::IsTriggerActive(attachment.trig, resolve)) add(attachment.partDefIndex);
    }
    return drawn;
}

bool NearlyEqual(const rs::core::Mat4& a, const rs::core::Mat4& b) {
    constexpr float kTolerance = 1e-3f;
    for (int c = 0; c < 16; ++c) {
        if (std::abs(a.m[c] - b.m[c]) > kTolerance) return false;
    }
    return true;
}

// 描くパーツの姿勢が、カメラ・光にどう従うか。
enum class ViewDependency {
    None,        // 変わらない
    Facing,      // 全部が1つの中心に固定されたまま向きを変える
    Unsupported, // 静的バッチの配置の行列では表せない
};

// 取り付け先のたどり方は種類が多いので、基準姿勢を与えて同じ解決で姿勢を求め、比べる。
// Facing のときは facing に中心の指定を入れる。
ViewDependency ClassifyViewDependency(PluginSession& session, ViewFacing& facing) {
    const rs::legacy_pi::SwitchResolver resolve = session.Resolver();
    // 焼き込みと同じ恒等の基準姿勢と、向きも位置もどの軸でも一致しない2通り。
    const SystemJointFrames frames[3] = {
        SystemJointFrames{},
        MakeSystemJointFramesWorld({13.0, 7.0, -29.0}, {0.48, -0.60, 0.64}, {0.0, 1.0, 0.0}, {0.36, -0.80, 0.48}),
        MakeSystemJointFramesWorld({-41.0, 31.0, 17.0}, {-0.80, -0.36, -0.48}, {0.0, 1.0, 0.0}, {-0.64, -0.60, -0.48})};
    std::vector<rs::core::Mat4> worlds[3];
    for (int i = 0; i < 3; ++i) {
        worlds[i] = ResolveDynamicPartWorlds(session.plugin.def, session.moverRuntimes, resolve,
                                             session.SwitchGeneration(), 0.0f, 0.0f, 0.0, nullptr, &frames[i]);
    }
    bool stretch = false;
    const std::vector<size_t> drawn = CollectDrawnParts(session, resolve, stretch);
    const bool moves = std::any_of(drawn.begin(), drawn.end(), [&worlds](size_t part) {
        return !NearlyEqual(worlds[0][part], worlds[1][part]) || !NearlyEqual(worlds[0][part], worlds[2][part]);
    });
    if (!moves) return ViewDependency::None;
    if (stretch) return ViewDependency::Unsupported;

    std::vector<std::string> labels;
    for (const rs::legacy_pi::ModelPart& part : session.plugin.def.parts) labels.push_back(part.label);
    for (const rs::legacy_pi::ModelPart& part : session.plugin.def.parts) {
        // パーツの解決と同じく、取り付け指定が複数あれば最後のものを使う。
        if (part.isZyPart || part.joints3d.empty()) continue;
        ViewFacing candidate;
        if (!MakeViewFacing(part.joints3d.back(), labels, worlds[0], candidate)) continue;
        // 描くパーツが全部、この中心の行列を掛けるだけで解決の結果と一致すれば、固定されている。
        bool rigid = true;
        for (int i = 1; i < 3 && rigid; ++i) {
            const rs::core::Mat4 rotation = ViewFacingRotation(candidate, frames[i]);
            rigid = std::all_of(drawn.begin(), drawn.end(), [&](size_t drawnPart) {
                return NearlyEqual(rs::core::Mat4::Mul(worlds[0][drawnPart], rotation), worlds[i][drawnPart]);
            });
            // 鉛直の軸まわりの回転なら、Y軸は動かない。
            constexpr float kUprightTolerance = 1e-3f;
            candidate.tilts = candidate.tilts || std::abs(rotation.m[5] - 1.0f) > kUprightTolerance;
        }
        if (!rigid) continue;
        facing = candidate;
        return ViewDependency::Facing;
    }
    return ViewDependency::Unsupported;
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
    return {CollectBakedEmissive(session, baked), CollectActiveHeadlights(session)};
}

rs::render::Mesh BakeDefaultAssemblyMesh(PluginSession& session) {
    const rs::app::SwitchEvaluationInput bakeInput = session.ApplySwitchOptions({}, std::nullopt, std::nullopt);
    session.BakeSwitchMaterials(bakeInput);
    if (!session.plugin.hasAssembly) return {};
    return BakeSessionAssemblyMesh(session);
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
            rs::render::Mesh mesh = BakeOne(session, switchOptions, bandStart, sharedState);
            // 実行中に変わるのはバンドと共有状態だけなので、全部の組で動かなければ、このスイッチ値の
            // 配置でアニメは動かない。スイッチ値が変わると別の組として判定し直す。
            const bool animated = AnySetAnimationActive(session);
            ViewFacing facing;
            const ViewDependency dependency = !animated && eligibility.referencesViewFrame
                ? ClassifyViewDependency(session, facing) : ViewDependency::None;
            bool supported = !animated && dependency != ViewDependency::Unsupported;
            // 配置の行列は組(バンド・状態)を移っても同じ作り方なので、描くメッシュがある組は、全部が向きを
            // 変えないか、全部が同じ中心で向きを変えるかのどちらか。何も描かない組はどちらでもよい。
            if (supported && !mesh.Empty()) {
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
            const uint32_t variant = AddOrFindVariant(out, std::move(mesh));
            out.variantOfBand.push_back(variant);
            // 灯具の点灯条件は、いま焼いた組の状態で判定する(_NIGHTなどの値が組ごとに違うため)。
            out.headlightsOfVariant.push_back(CollectActiveHeadlights(session));
            // 自己発光の面も、いま焼いた組の状態で控える(ChangeModel で組ごとにまとまりと材質の番号が変わる)。
            out.emissiveOfVariant.push_back(CollectBakedEmissive(session, out.variants[variant]));
            // 灯具と自己発光の面の位置は配置の行列から1回だけ求めるので、向きを変える組では持てない。
            if (dependency == ViewDependency::Facing &&
                (out.headlightsOfVariant.back() || out.emissiveOfVariant.back())) {
                out = StaticMeshVariantSet();
                return false;
            }
        }
    }
    if (out.facing) {
        for (rs::render::Mesh& variant : out.variants) ExpandFacingBounds(*out.facing, variant);
    }
    return true;
}

std::string SceneryTemplateMeshKey(const std::vector<rs::world::SceneEntity>& entities) {
    std::string key = MakePluginMeshKey("scenery_template");
    for (const rs::world::SceneEntity& entity : entities) key += rs::world::SceneEntityToJson(entity).dump();
    return key;
}

rs::render::Mesh BuildSceneryTemplateMesh(const std::vector<rs::world::SceneEntity>& entities,
                                         std::stop_token stopToken) {
    std::vector<rs::render::Mesh> meshes;
    std::vector<rs::core::Mat4> worlds;
    const rs::world::TrackGraph graph;
    // 画像キーに含む定義の更新を反映し、同じ合成内の個体だけで解析結果を共用する。
    ParsedPluginCache parsed;
    PluginSession session;
    for (const rs::world::SceneEntity& entity : entities) {
        if (stopToken.stop_requested()) return {};
        parsed.LoadInto(session, entity.folderUtf8);
        if (!session.plugin.ok) continue;
        const rs::app::SwitchEvaluationInput bakeInput = session.ApplySwitchOptions(entity.switchOptions);
        session.BakeSwitchMaterials(bakeInput);
        if (!session.plugin.hasAssembly) continue;
        meshes.push_back(BakeSessionAssemblyMesh(session));
        worlds.push_back(rs::world::ResolveWorldMatrix(entity.placement, graph));
    }
    std::vector<const rs::render::Mesh*> sources;
    for (const rs::render::Mesh& mesh : meshes) sources.push_back(&mesh);
    rs::render::Mesh merged = MergeMeshesByPart(sources);
    rs::legacy_plugin::BakeStaticPartWorlds(merged, worlds);
    return merged;
}

} // namespace rs::app
