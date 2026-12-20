#include "ViewportSceneryInstances.h"

#include <cstdlib>

#include "../../editor/tool/Editor.h"
#include "../../render/resource/AsyncLoader.h"
#include "../../world/scene/ScenePlacement.h"
#include "../../world/scene/SceneRegistry.h"
#include "../gpu/App.h"
#include "../scene/SceneRenderer.h"
#include "../../render/resource/RenderTuning.h"
#include "../scene/StaticInstanceKey.h"
#include "ViewportPierBatchPlan.h"

namespace rs::app {

bool IsOrphanPier(const EditorViewportContext& ctx, const rs::world::SceneEntity& entity,
                  const TrackPluginEntry*& outEntry) {
    outEntry = ctx.selector.FindTrackPluginEntry(entity.folderUtf8);
    return outEntry != nullptr && outEntry->type == rs::legacy_pi::PluginType::Pier;
}

// 静的バッチで描く個体の灯具と自己発光の面を、一覧(StaticHeadlightRoster)へ入れる。どちらも無い・全パーツ非表示・
// 静的にできない個体は一覧から外す。スイッチが変わった個体は、新しい組の灯具で入れ直す。
void UpdateHeadlightRoster(const EditorViewportContext& ctx, const rs::world::SceneEntity& entity) {
    const StaticMeshVariantSet* variants = nullptr;
    const bool drawn = ctx.sceneRenderer.TryGetStaticInstanceVariants(entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), &variants, entity.isSignalModel, entity.definitionFile);
    if (drawn && variants->HasAnyLocalLight() && !variants->AllVariantsEmpty())
        ctx.sceneRenderer.StaticHeadlights().Set(entity.guid, entity.isSignalModel, *variants);
    else
        ctx.sceneRenderer.StaticHeadlights().Erase(entity.guid);
}

// 非バリアント切り替えのSceneryを、解決済みのバッチキーへ1配置として積む。
// 全再構築(AddSceneryInstances)と差分更新(ApplySwitchChangesToSceneryInstances)で共通。
void AddStaticSceneryInstance(const EditorViewportContext& ctx, const rs::world::SceneEntity& entity,
                              const std::string& batchKey) {
    const rs::core::Mat4 world = rs::world::ResolveWorldMatrix(entity.placement, ctx.editor.graph);
    ctx.sceneRenderer.StaticDefinitions().AddInstance(ctx.app.InstanceBatches(), batchKey, world.m);
    UpdateHeadlightRoster(ctx, entity);
}

void AppendBatchLights(const std::unordered_map<std::string, ModelLights>& batchLights, const std::string& batchKey,
                       const rs::core::Mat4& world, const rs::render::LocalLightTuning& tuning, TrackLightList& list) {
    const auto found = batchLights.find(batchKey);
    if (found != batchLights.end()) AppendPlacedLights(found->second, world, tuning, list);
}

void CollectSceneryBatches(const EditorViewportContext& ctx,
                           std::unordered_set<std::string>& trackPluginSeen,
                           std::vector<PendingInstanceBatch>& pending,
                           std::unordered_map<std::string, ModelLights>& batchLights,
                           BandedGroupIndexMap& bandedGroups, int& outBatchCount) {
    // PierLinkに紐付かない孤立Pier(Scenery経路に落ちた個体)は、trackPluginItemsループの
    // Pier分岐と同じ高さ丸め規則(ComputePierBatchPlan)で扱う必要がある
    // (地面基準の固定シャフト高さのまま置くと接合点から上に浮く/埋まる)。ピッキングAABBは固定高さの
    // ままである(SceneSceneryPicker.cpp)。
    std::unordered_set<std::string> scenerySeen;
    std::unordered_set<std::string> definitionBatchesSeen;
    // 信号のモデル(isSignalModel)は駅の接近も停車も無いので、駅舎の実行時スイッチを0とみなして静的判定する
    // (TryGetStaticInstanceVariants が個体の印で別に判定する)。
    ForEachDrawnEntity(ctx, [&](const rs::world::SceneEntity& entity) {
        if (entity.category != rs::world::SceneEntityCategory::Scenery) return;
        const TrackPluginEntry* pierEntry = nullptr;
        if (IsOrphanPier(ctx, entity, pierEntry)) {
            const rs::core::Mat4 world = rs::world::ResolveWorldMatrix(entity.placement, ctx.editor.graph);
            const PierBatchPlan plan = ComputePierBatchPlan(entity.folderUtf8, pierEntry, world);
            if (plan.skip) return;
            if (!trackPluginSeen.insert(plan.key).second) return;
            const rs::render::Mesh* mesh = nullptr;
            if (!ctx.sceneRenderer.TryGetPierAssemblyMesh(entity.folderUtf8, plan.roundedHeight, &mesh,
                                                          &batchLights[plan.key]))
                return;
            ++outBatchCount;
            pending.push_back({plan.key, mesh});
            return;
        }
        const std::string baseKey = rs::app::SceneRenderer::MakeStaticInstanceKey(
            entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), entity.isSignalModel, entity.definitionFile);
        if (!scenerySeen.insert(baseKey).second) return;
        const StaticMeshVariantSet* variants = nullptr;
        if (!ctx.sceneRenderer.TryGetStaticInstanceVariants(entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), &variants, entity.isSignalModel, entity.definitionFile))
            return;
        // _CAMDISTか共有状態(_NIGHT/_SEASON/_SHADOW/_ENVMAP)でバリアントが切り替わる集合と、カメラ・光の方を
        // 向く集合は、配置をバリアント管理へ預ける。バッチキーはバリアントごとに分かれる。
        const bool banded = variants->NeedsMembers() && !variants->AllVariantsEmpty();
        if (banded) {
            bandedGroups[baseKey] =
                ctx.sceneRenderer.BandedStaticInstances().AddGroup(baseKey, *variants);
        }
        const size_t variantCount = variants->VariantCount();
        StaticDefinitionBatches& definitions = ctx.sceneRenderer.StaticDefinitions();
        for (size_t i = 0; i < variantCount; ++i) {
            // ChangeModel=""(空モデル選択)で全パーツ非表示になるSwitchOption組み合わせや
            // _CAMDISTのバンドや共有状態の状態は、組立メッシュが空になる。これは正常な非表示であり、
            // EnsureBatchへ渡すとMeshPipeline::UploadMeshがvertices空でfalseを返し、
            // リビルドのたびに"UploadModel failed"警告が出続けるため、バッチ生成自体を
            // スキップする(架線柱パーツで実発生)。
            if (variants->VariantEmpty(i)) continue;
            ++outBatchCount;
            const std::string variantKey = MakeStaticVariantKey(baseKey, i, variantCount);
            // 定義単位で描く組は、バリアントごとのバッチを作らず、定義のバッチ(1定義につき1つ)へ預ける。
            if (definitions.Register(variantKey, *variants, i)) {
                const std::string definitionKey = definitions.BatchKeyOf(variantKey);
                if (!definitionKey.empty() && definitionBatchesSeen.insert(definitionKey).second)
                    pending.push_back({definitionKey, nullptr, true});
                continue;
            }
            pending.push_back({variantKey, &variants->variants[i]});
        }
    });
}

int AddSceneryInstances(const EditorViewportContext& ctx,
                        const std::unordered_map<std::string, bool>& batchOk,
                        const std::unordered_map<std::string, ModelLights>& batchLights,
                        const BandedGroupIndexMap& bandedGroups) {
    int instancedCount = 0;
    ctx.sceneRenderer.StaticHeadlights().Clear();
    const rs::render::LocalLightTuning tuning =
        rs::render::LocalLightTuningFrom(rs::render::RenderTuning::Embedded());
    ForEachDrawnEntity(ctx, [&](const rs::world::SceneEntity& entity) {
        if (entity.category != rs::world::SceneEntityCategory::Scenery) return;
        const TrackPluginEntry* pierEntry = nullptr;
        const bool isOrphanPier = IsOrphanPier(ctx, entity, pierEntry);
        std::string batchKey;
        if (isOrphanPier) {
            rs::core::Mat4 world = rs::world::ResolveWorldMatrix(entity.placement, ctx.editor.graph);
            const PierBatchPlan plan = ComputePierBatchPlan(entity.folderUtf8, pierEntry, world);
            if (plan.skip) return;
            batchKey = plan.key;
            ZeroPierWorldY(world);
            const std::unordered_map<std::string, bool>::const_iterator pierIt = batchOk.find(batchKey);
            if (pierIt == batchOk.end() || !pierIt->second) return;
            ctx.app.InstanceBatches().AddInstance(batchKey, world.m);
            AppendBatchLights(batchLights, batchKey, world, tuning, ctx.sceneRenderer.TrackLightSources().placements);
            ++instancedCount;
            return;
        } else {
            batchKey = rs::app::SceneRenderer::MakeStaticInstanceKey(entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity),
                                                                      entity.isSignalModel, entity.definitionFile);
            const BandedGroupIndexMap::const_iterator group = bandedGroups.find(batchKey);
            if (group != bandedGroups.end()) {
                // 配置はバンド管理へ預け、積み込みは視点に合わせて行われる。
                const rs::core::Mat4 world =
                    rs::world::ResolveWorldMatrix(entity.placement, ctx.editor.graph);
                ctx.sceneRenderer.BandedStaticInstances().AddMember(group->second, world.m, entity.guid);
                UpdateHeadlightRoster(ctx, entity);
                ++instancedCount;
                return;
            }
        }
        // 定義のバッチで描く個体は、定義のバッチの作成結果を見る。
        const std::string definitionKey = ctx.sceneRenderer.StaticDefinitions().BatchKeyOf(batchKey);
        const std::unordered_map<std::string, bool>::const_iterator it =
            batchOk.find(definitionKey.empty() ? batchKey : definitionKey);
        if (it == batchOk.end() || !it->second) return;
        AddStaticSceneryInstance(ctx, entity, batchKey);
        ++instancedCount;
    });
    return instancedCount;
}

} // namespace rs::app
