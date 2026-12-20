//
// ViewportSceneryInstanceDiff.cpp - 情景の静的インスタンスの差分更新(スイッチ変更・配置変更)
//
#include <chrono>
#include <unordered_set>

#include <spdlog/spdlog.h>

#include "../../editor/tool/Editor.h"
#include "../../platform/EnvironmentVariable.h"
#include "../../render/resource/AsyncLoader.h"
#include "../../world/scene/ScenePlacement.h"
#include "../gpu/App.h"
#include "../scene/StaticInstanceKey.h"
#include "ViewportSceneryInstances.h"

namespace rs::app {

namespace {

const rs::world::SceneEntity* FindDrawnEntity(const EditorViewportContext& ctx, const rs::world::Guid& id) {
    const rs::world::SceneEntity* entity = ctx.sceneRegistry.FindEntity(id);
    return entity != nullptr ? entity : ctx.sceneRenderer.SignalModels().FindEntity(id);
}

// 静的な情景のバッチに関係しない個体か。車両と、スロットだけで描く一時的な配置物
// (全再構築の ForEachDrawnEntity が外すもの。判定は MayUseStaticInstancing)。
bool IsOutsideStaticScenery(const rs::world::SceneEntity& entity) {
    return entity.category == rs::world::SceneEntityCategory::Car || !rs::world::MayUseStaticInstancing(entity);
}

void PushUnique(std::vector<PendingInstanceBatch>& pending, const PendingInstanceBatch& batch) {
    for (const PendingInstanceBatch& p : pending) {
        if (p.key == batch.key) return;
    }
    pending.push_back(batch);
}

// 新規バッチ全部を1回のRunUploadCommandsにまとめて作る。
void UploadPendingBatches(const EditorViewportContext& ctx, const std::vector<PendingInstanceBatch>& pending) {
    if (pending.empty()) return;
    ctx.app.RunUploadCommands([&](ID3D12Device* device, DirectX::ResourceUploadBatch& upload) {
        StaticDefinitionBatches& definitions = ctx.sceneRenderer.StaticDefinitions();
        rs::render::TrainInstanceBatchManager& definitionBatches = ctx.app.InstanceBatches().DefinitionBatches();
        std::vector<std::string> texturePaths;
        for (const PendingInstanceBatch& p : pending) {
            if (p.byDefinition)
                definitions.CollectTexturePaths(definitionBatches, p.key, texturePaths);
            else
                ctx.app.InstanceBatches().CollectNewBatchTexturePaths(p.key, *p.mesh, texturePaths);
        }
        rs::render::PrefetchImages(texturePaths);
        for (const PendingInstanceBatch& p : pending) {
            if (p.byDefinition)
                definitions.EnsureBatch(device, upload, definitionBatches, p.key);
            else
                ctx.app.InstanceBatches().EnsureBatch(device, upload, p.key, *p.mesh);
        }
    });
}

// 仮のキーが属する定義のバッチか行の描画資源が未作成なら、pending へ積む。
void QueueDefinitionUpload(const EditorViewportContext& ctx, const std::string& virtualKey,
                           std::vector<PendingInstanceBatch>& pending) {
    StaticDefinitionBatches& definitions = ctx.sceneRenderer.StaticDefinitions();
    const std::string definitionKey = definitions.BatchKeyOf(virtualKey);
    if (!definitionKey.empty() && definitions.NeedsUpload(ctx.app.InstanceBatches().DefinitionBatches(), definitionKey))
        PushUnique(pending, {definitionKey, nullptr, true});
}

// 組のバリアントの仮のキーを定義のバッチへ登録し、未作成の資源を pending へ積む。
// 定義単位で描く組(DrawsByDefinition)だけを渡すこと。
void RegisterDefinitionVariants(const EditorViewportContext& ctx, const std::string& baseKey,
                                const StaticMeshVariantSet& variants, std::vector<PendingInstanceBatch>& pending) {
    const size_t variantCount = variants.VariantCount();
    for (size_t i = 0; i < variantCount; ++i) {
        if (variants.VariantEmpty(i)) continue;
        const std::string variantKey = MakeStaticVariantKey(baseKey, i, variantCount);
        ctx.sceneRenderer.StaticDefinitions().Register(variantKey, variants, i);
        QueueDefinitionUpload(ctx, variantKey, pending);
    }
}

// 帯・共有状態・向きで管理する組へ、個体を入れる(グループが無ければ作る)。
void AddBandedMember(const EditorViewportContext& ctx, const rs::world::SceneEntity& entity) {
    const StaticMeshVariantSet* variants = nullptr;
    if (!ctx.sceneRenderer.TryGetStaticInstanceVariants(entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), &variants,
                                                        entity.isSignalModel, entity.definitionFile) ||
        variants->AllVariantsEmpty())
        return;
    StaticBandedSceneryInstances& banded = ctx.sceneRenderer.BandedStaticInstances();
    const std::string baseKey = SceneRenderer::MakeStaticInstanceKey(entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), entity.isSignalModel,
                                                                     entity.definitionFile);
    const std::optional<size_t> found = banded.FindGroup(baseKey);
    const size_t group = found ? *found : banded.AddGroup(baseKey, *variants);
    const rs::core::Mat4 world = rs::world::ResolveWorldMatrix(entity.placement, ctx.editor.graph);
    banded.AddMember(group, world.m, entity.guid);
    UpdateHeadlightRoster(ctx, entity);
}

// スイッチ変更の差分更新が集める、積み直す対象。
struct SwitchDiff {
    std::unordered_set<std::string> affectedKeys;   // 個体を積み直す、帯を持たない組のキー
    std::unordered_set<std::string> affectedFolders;
    std::vector<PendingInstanceBatch> pending;      // GPU側に未作成のバッチ
    std::vector<rs::world::Guid> bandedAdds;        // 帯を持つ新しい組へ入れ直す個体
    bool bandedTouched = false;                     // 帯の管理から個体を抜いた
};

// 変更1件を集める。差分更新で受けられなければ偽。
bool CollectSwitchChange(const EditorViewportContext& ctx, const rs::world::SceneRegistry::SwitchChange& change,
                         SwitchDiff& diff) {
    const rs::world::SceneEntity* entity = FindDrawnEntity(ctx, change.entityId);
    if (entity != nullptr && IsOutsideStaticScenery(*entity)) return true;
    if (entity == nullptr || entity->category != rs::world::SceneEntityCategory::Scenery) return false;
    const TrackPluginEntry* pierEntry = nullptr;
    if (IsOrphanPier(ctx, *entity, pierEntry)) return false;
    // 新しい組が静的にできなくなっても古い灯具が残らないよう、一度外す(積み直しで入れ直す)。
    ctx.sceneRenderer.StaticHeadlights().Erase(entity->guid);
    // 古い組が帯を持っていれば、帯の管理から抜く(持っていなければ何もしない)。
    if (ctx.sceneRenderer.BandedStaticInstances().RemoveMember(entity->guid)) diff.bandedTouched = true;
    const std::vector<int32_t>* optionSets[2] = {&change.previousSwitchOptions, &ctx.sceneRegistry.DisplaySwitchOptions(*entity)};
    for (int side = 0; side < 2; ++side) {
        const StaticMeshVariantSet* variants = nullptr;
        // 静的化の判定を通らない組(スロット経路)はバッチを持たない。全再構築と同じく対象外。
        if (!ctx.sceneRenderer.TryGetStaticInstanceVariants(entity->folderUtf8, *optionSets[side], &variants,
                                                            entity->isSignalModel, entity->definitionFile))
            continue;
        const std::string key = SceneRenderer::MakeStaticInstanceKey(entity->folderUtf8, *optionSets[side], entity->isSignalModel,
                                                                     entity->definitionFile);
        if (variants->NeedsMembers()) {
            // 帯を持つ組・向きを変える組は、定義単位で描くものだけ受ける。新しい組のときだけ入れ直す。
            if (!variants->DrawsByDefinition()) return false;
            if (side == 1) {
                RegisterDefinitionVariants(ctx, key, *variants, diff.pending);
                diff.bandedAdds.push_back(entity->guid);
            }
            continue;
        }
        if (variants->VariantCount() != 1) return false;
        diff.affectedKeys.insert(key);
        diff.affectedFolders.insert(entity->folderUtf8);
        // 新キー側だけ、バッチが無ければ作る(旧キーのバッチは他の個体が使っていれば既にある)。
        // 全パーツ非表示で空のバリアントは、全再構築と同じくバッチを作らない。
        if (ctx.sceneRenderer.StaticDefinitions().Register(key, *variants, 0)) {
            QueueDefinitionUpload(ctx, key, diff.pending);
        } else if (side == 1 && !variants->VariantEmpty(0) && !ctx.app.InstanceBatches().HasBatch(key)) {
            PushUnique(diff.pending, {key, &variants->variants[0]});
        }
    }
    return true;
}

} // namespace

bool ApplySwitchChangesToSceneryInstances(
    const EditorViewportContext& ctx,
    const std::vector<rs::world::SceneRegistry::SwitchChange>& changes) {
    if (changes.empty()) return true;
    const bool kProfileSwitch = rs::platform::LoadProfileEnabled();
    const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();

    SwitchDiff diff;
    for (const rs::world::SceneRegistry::SwitchChange& change : changes) {
        if (!CollectSwitchChange(ctx, change, diff)) return false;
    }
    UploadPendingBatches(ctx, diff.pending);

    // 影響キーのバッチだけ配置を空にして、同じキーの個体を積み直す。影響キーが無ければ、全件をたどらない。
    // 旧キーのバッチが空になっても解放しない(次の全再構築のPruneに任せる)。
    int readdedCount = 0;
    if (!diff.affectedKeys.empty()) {
        ctx.sceneRenderer.StaticDefinitions().ClearInstances(ctx.app.InstanceBatches(), diff.affectedKeys);
        ForEachDrawnEntity(ctx, [&](const rs::world::SceneEntity& entity) {
            if (entity.category != rs::world::SceneEntityCategory::Scenery) return;
            if (diff.affectedFolders.count(entity.folderUtf8) == 0) return;
            const std::string key = SceneRenderer::MakeStaticInstanceKey(entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), entity.isSignalModel,
                                                                         entity.definitionFile);
            if (diff.affectedKeys.count(key) == 0) return;
            AddStaticSceneryInstance(ctx, entity, key);
            ++readdedCount;
        });
    }
    // 帯を持つ新しい組へ入れ直す。帯の割り当ては、次の帯の更新(ApplyPending)で更新間隔を待たずに決まる。
    std::unordered_set<rs::world::Guid, rs::world::GuidHash> bandedDone;
    for (const rs::world::Guid& id : diff.bandedAdds) {
        const rs::world::SceneEntity* entity = FindDrawnEntity(ctx, id);
        if (entity != nullptr && bandedDone.insert(id).second) AddBandedMember(ctx, *entity);
    }

    // 帯の割り当てと積み直しは、全再構築と同じく今のフレームのうちに済ませる(帯の更新はこのフレームの先に走り終えている)。
    if (diff.bandedTouched || !bandedDone.empty()) ctx.sceneRenderer.ApplyBandedStaticInstances(ctx.app);

    if (kProfileSwitch) {
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - t0).count();
        spdlog::info("[switchprof] instDiff={:.2f}ms changes={} keys={} newBatches={} readded={} banded={}", ms,
                     changes.size(), diff.affectedKeys.size(), diff.pending.size(), readdedCount, bandedDone.size());
    }
    return true;
}

bool ApplyPlacementChangesToSceneryInstances(
    const EditorViewportContext& ctx,
    const std::vector<rs::world::SceneRegistry::PlacementChange>& changes) {
    if (changes.empty()) return true;
    std::unordered_set<std::string> affectedKeys;
    std::unordered_set<std::string> affectedFolders;
    bool bandedMoved = false;
    for (const auto& change : changes) {
        const rs::world::SceneEntity* entity = FindDrawnEntity(ctx, change.entityId);
        if (entity != nullptr && IsOutsideStaticScenery(*entity)) continue;
        if (entity == nullptr || entity->category != rs::world::SceneEntityCategory::Scenery) return false;
        const TrackPluginEntry* pierEntry = nullptr;
        if (IsOrphanPier(ctx, *entity, pierEntry)) return false;
        const StaticMeshVariantSet* variants = nullptr;
        if (!ctx.sceneRenderer.TryGetStaticInstanceVariants(entity->folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(*entity), &variants, entity->isSignalModel, entity->definitionFile))
            continue;
        // 帯を持つ配置と向きを変える配置は、バリアント管理の中の位置と行列を差し替えるだけで済む
        // (ドラッグで毎回全再構築にしない)。全パーツ非表示の組は管理に入れていないので何もしない。
        if (variants->NeedsMembers()) {
            if (variants->AllVariantsEmpty()) continue;
            // 帯・共有状態で切り替わる組は、定義単位で描く組だけ受ける(向きを変える組は、今までどおりバリアント別のバッチの組も受ける)。
            if (!variants->facing && !variants->DrawsByDefinition()) return false;
            const rs::core::Mat4 world = rs::world::ResolveWorldMatrix(entity->placement, ctx.editor.graph);
            if (!ctx.sceneRenderer.BandedStaticInstances().MoveMember(entity->guid, world.m)) return false;
            bandedMoved = true;
            continue;
        }
        if (variants->VariantCount() != 1) return false;
        affectedKeys.insert(SceneRenderer::MakeStaticInstanceKey(entity->folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(*entity), entity->isSignalModel,
                                                                 entity->definitionFile));
        affectedFolders.insert(entity->folderUtf8);
        ctx.sceneRenderer.StaticHeadlights().Erase(entity->guid);
    }
    // 影響キーが無い(帯の個体が動いただけ)ときは、バッチの積み直しも全件の走査も要らない。
    if (!affectedKeys.empty()) {
        ctx.sceneRenderer.StaticDefinitions().ClearInstances(ctx.app.InstanceBatches(), affectedKeys);
        ForEachDrawnEntity(ctx, [&](const rs::world::SceneEntity& entity) {
            if (entity.category != rs::world::SceneEntityCategory::Scenery ||
                affectedFolders.count(entity.folderUtf8) == 0) return;
            const std::string key = SceneRenderer::MakeStaticInstanceKey(entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), entity.isSignalModel,
                                                                         entity.definitionFile);
            if (affectedKeys.count(key) != 0) AddStaticSceneryInstance(ctx, entity, key);
        });
    }
    if (bandedMoved) ctx.sceneRenderer.ApplyBandedStaticInstances(ctx.app); // 切り替えと同じく、今のフレームで積み直す
    return true;
}

} // namespace rs::app
