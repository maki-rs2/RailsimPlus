#include "SlotBatchRow.h"

#include <algorithm>
#include <array>

#include "../gpu/App.h"
#include "../gpu/SrvLayout.h"
#include "../plugin_session/PluginSession.h"
#include "../plugin_session/PreloadTextureSet.h"
#include "ParsedPluginCache.h"
#include "TrainRowDrawing.h"

#include "../../render/resource/AsyncLoader.h"
namespace rs::app {
namespace {

// バッチが画像を張った(使用フラグを画像の有無で立てた)あとに、EnvMap/BumpMap の指定が
// 成り立たない材質では法線/ORMの使用フラグを落とす。
void ApplyNormalOrmGate(const SceneMaterialOverrides::TextureOverride& textureOverride,
                        rs::render::InstanceMatOverride& value) {
    if (!textureOverride.allowNormal) value.flags[0] = 0.0f;
    if (!textureOverride.allowOrm) value.flags[1] = 0.0f;
}

bool ResolveBatchTextureOverrides(
    App& app, rs::render::TrainInstanceBatchManager& batches, const std::string& batchKey,
    SceneMaterialOverrides& overrides) {
    std::vector<size_t> missingTextureOverrides;
    for (const SceneMaterialOverrides::TextureOverride& textureOverride : overrides.textureOverrides) {
        if (textureOverride.valueIndex >= overrides.values.size()) return false;
        rs::render::InstanceMatOverride& value = overrides.values[textureOverride.valueIndex];
        if (!textureOverride.useTexture) {
            value.flags[0] = 0.0f;
            value.flags[1] = 0.0f;
            value.tex[1] = 0u;
            continue;
        }
        if (batches.ApplyPreloadedTextureOverride(batchKey, textureOverride.basePath,
                                                  textureOverride.normalPath,
                                                  textureOverride.pbrPath, value)) {
            ApplyNormalOrmGate(textureOverride, value);
            continue;
        }
        if (batches.TextureUnavailable(batchKey, textureOverride.basePath,
                                       textureOverride.normalPath, textureOverride.pbrPath)) return false;
        missingTextureOverrides.push_back(textureOverride.valueIndex);
    }
    if (missingTextureOverrides.empty()) return true;

    bool uploaded = true;
    // 描画フレームの途中なのでGPUの完了を待たない(同じキューに積むので、このフレームの描画より先に終わる)。
    app.RunUploadCommands(
        [&](ID3D12Device* device, DirectX::ResourceUploadBatch& upload) {
            for (const size_t valueIndex : missingTextureOverrides) {
                const SceneMaterialOverrides::TextureOverride& textureOverride =
                    *std::find_if(overrides.textureOverrides.begin(), overrides.textureOverrides.end(),
                                  [valueIndex](const SceneMaterialOverrides::TextureOverride& candidate) {
                                      return candidate.valueIndex == valueIndex;
                                  });
                if (!batches.PreloadTextureOverride(device, upload, batchKey, textureOverride.basePath,
                                                    textureOverride.normalPath, textureOverride.pbrPath,
                                                    overrides.values[valueIndex])) {
                    uploaded = false;
                    return;
                }
                ApplyNormalOrmGate(textureOverride, overrides.values[valueIndex]);
            }
        },
        UploadCompletion::NoWait);
    return uploaded;
}

} // namespace

std::string SlotBatchKey(const SceneSlotPool::Slot& slot) {
    return SlotDefinitionBatchKey(slot.isTrainCar ? kTrainBatchKeyPrefix : kScenerySlotBatchKeyPrefix,
                                  slot.session.plugin.renderDefinition.get());
}

bool CreateDefinitionBatch(App& app, const std::string& batchKey, const PluginSession& session,
                           const rs::legacy_plugin::PluginRenderDefinition& definition,
                           const PreloadTextureSet& preload) {
    rs::render::TrainInstanceBatchManager& batches = app.TrainInstanceBatches();
    // 切り替えで使う画像も先読みするので、それも含めた枠数が共通の上限を超える定義は
    // その数で枠を取る(切り替えのたびに枠不足で同期の読み込みへ落ちないように)。
    std::vector<std::array<std::string, 3>> groups;
    groups.reserve(PreloadEntryCount(preload));
    for (size_t i = 0; i < PreloadEntryCount(preload); ++i) groups.push_back(PreloadEntryPaths(preload, i));
    const UINT textureSlots = rs::render::CountTextureSlots(definition.mesh.materials, groups);
    const UINT maxTexturesOverride = textureSlots > kInstanceBatchMaxTextures ? textureSlots : 0;
    bool uploaded = false;
    // 同じキューの描画より先に上げるので、GPUの完了を待たない。
    app.RunUploadCommands(
        [&](ID3D12Device* device, DirectX::ResourceUploadBatch& upload) {
            uploaded = batches.EnsureBatch(device, upload, batchKey, definition.mesh,
                                           static_cast<UINT>(session.plugin.def.parts.size()),
                                           definition.dynamicMaterialIndices, maxTexturesOverride);
        },
        UploadCompletion::NoWait);
    return uploaded;
}

void PreloadDefinitionBatchTextures(App& app, const std::string& batchKey, const PreloadTextureSet& preload,
                                    size_t begin, size_t end) {
    rs::render::TrainInstanceBatchManager& batches = app.TrainInstanceBatches();
    const rs::render::TrainInstanceBatch* batch = batches.FindBatch(batchKey);
    if (batch == nullptr) return;
    end = std::min(end, PreloadEntryCount(preload));
    std::vector<std::array<std::string, 3>> entries;
    std::vector<std::string> decodePaths;
    for (size_t i = begin; i < end; ++i) {
        std::array<std::string, 3> paths = PreloadEntryPaths(preload, i);
        if (paths[0].empty()) continue;
        if (batch->NeedsImageDecode(paths[0], paths[1], paths[2]))
            decodePaths.insert(decodePaths.end(), paths.begin(), paths.end());
        entries.push_back(std::move(paths));
    }
    if (entries.empty()) return;
    rs::render::PrefetchImages(decodePaths);
    app.RunUploadCommands(
        [&](ID3D12Device* device, DirectX::ResourceUploadBatch& upload) {
            rs::render::InstanceMatOverride discard;
            for (const std::array<std::string, 3>& paths : entries)
                batches.PreloadTextureOverride(device, upload, batchKey, paths[0], paths[1], paths[2], discard);
        },
        UploadCompletion::NoWait);
}

bool EnsureDefinitionBatch(App& app, const std::string& batchKey, const PluginSession& session,
                           const rs::legacy_plugin::PluginRenderDefinition& definition,
                           SlotBatchResolveStats& stats) {
    if (app.TrainInstanceBatches().HasBatch(batchKey)) return true;
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    ++stats.ensureBatchCalls;
    const PreloadTextureSet preload = CollectPreloadTextures(definition);
    const bool uploaded = CreateDefinitionBatch(app, batchKey, session, definition, preload);
    // 切替先の画像を描画中に読み込まないよう、全候補の材質とアニメの画像を先に登録する。
    if (uploaded) {
        for (size_t begin = 0; begin < PreloadEntryCount(preload); begin += kPreloadEntriesPerStep)
            PreloadDefinitionBatchTextures(app, batchKey, preload, begin, begin + kPreloadEntriesPerStep);
    }
    stats.ensureBatchTime += std::chrono::steady_clock::now() - start;
    if (!uploaded) ++stats.ensureBatchFailures;
    return uploaded;
}

TrainBatchFallbackReason SlotRowFailureReason(SlotRowStatus status) {
    switch (status) {
        case SlotRowStatus::Unavailable: return TrainBatchFallbackReason::Unavailable;
        case SlotRowStatus::RowTexture: return TrainBatchFallbackReason::RowTexture;
        case SlotRowStatus::Upload:
        case SlotRowStatus::Ready: break;
    }
    return TrainBatchFallbackReason::Upload;
}

SlotRowResult ResolveSlotBatchRow(App& app, const std::string& batchKey, SceneSlotPool::Slot& slot,
                                  const rs::legacy_plugin::PluginRenderDefinition& definition,
                                  SlotBatchRowCache& cache, SlotBatchResolveStats& stats) {
    PluginSession& session = slot.session;
    const uint64_t residencyGeneration = slot.residency.generation;
    rs::render::TrainInstanceBatchManager& batches = app.TrainInstanceBatches();
    const std::vector<rs::render::MatData>* baseMaterialData = batches.MaterialData(batchKey);
    if (!baseMaterialData) return {SlotRowStatus::Unavailable, false};
    rs::render::TrainInstanceBatch& batch = *batches.FindBatch(batchKey);
    const bool force = cache.batchKey != batchKey || cache.batchGeneration != batch.Generation() ||
                       cache.residencyGeneration != residencyGeneration;
    // 行の画像が足りず見送った組は、バッチの画像が増えたフレームだけ解き直す(毎フレームは試さない)。
    const bool retryTextures = !cache.rowTexturesReady && cache.rowTextureProbe != batch.ResidentTextureCount();
    const bool changed = force || retryTextures || cache.switchGeneration != session.SwitchGeneration();
    if (changed) {
        // 行はバッチに依存しないので、呼び出し側が先に解いていればそのまま使う。
        const rs::legacy_plugin::PluginRenderRow& row = *EnsureSlotRow(slot);
        cache.placements = BuildSessionMaterialPlacements(definition, row);
        std::vector<rs::render::SubMesh> submeshes;
        cache.rowTexturesReady = BuildTrainRowSubmeshes(definition, row, batch, submeshes);
        if (cache.rowTexturesReady) cache.submeshSequence = batch.RegisterSubmeshSequence(submeshes);
        cache.rowTextureProbe = batch.ResidentTextureCount();
    }
    SessionRuntimeTimings timings;
    cache.resolved = ResolveSceneMaterialOverrides(
        session, {cache.placements, definition.dynamicMaterialIndices, definition.mesh.materials.size(), false},
        *baseMaterialData, cache.switchGeneration, cache.overrides, force, &timings);
    cache.batchKey = batchKey;
    cache.batchGeneration = batch.Generation();
    cache.residencyGeneration = residencyGeneration;
    stats.staticOverrideResolveTime += timings.materials;
    stats.animationOverlayTime += timings.animations;
    if (changed) ++stats.staticOverrideResolves;
    else ++stats.staticOverrideCacheHits;
    if (!cache.rowTexturesReady) return {SlotRowStatus::RowTexture, changed};
    const std::chrono::steady_clock::time_point textureStart = std::chrono::steady_clock::now();
    const bool textureOk = ResolveBatchTextureOverrides(app, batches, batchKey, cache.resolved);
    stats.textureOverrideTime += std::chrono::steady_clock::now() - textureStart;
    if (!textureOk) return {SlotRowStatus::Upload, changed};
    return {SlotRowStatus::Ready, changed};
}

bool UploadSlotMesh(App& app, SceneSlotPool::Slot& slot, size_t slotIndex,
                    const rs::legacy_plugin::PluginRenderRow* row) {
    PluginSession& session = slot.session;
    const bool firstUpload = !slot.hasGpuMesh;
    // 組み立てが要らない組は、定義と行から作ったメッシュ(姿勢を焼かない)を上げる。メッシュとキーの切り替えはここだけ。
    const bool byRow = !SlotNeedsAssembly(slot, row);
    rs::render::Mesh rowMesh;
    std::vector<uint32_t> materialMap;
    std::string geometryKey;
    if (byRow) {
        rowMesh = rs::legacy_plugin::BuildRowMesh(*session.plugin.renderDefinition, *row, {}, &materialMap);
        geometryKey = MakePluginRowGeometryKey(*session.plugin.renderDefinition, *row);
    } else {
        geometryKey = MakePluginGeometryKey(slot.residency.contentKey, session);
    }
    if (!app.UploadSceneMeshToGpu(static_cast<UINT>(slotIndex), geometryKey, byRow ? rowMesh : session.SceneUploadMesh()))
        return false;
    SceneSlotPool::SlotRowMesh& state = slot.rowMesh;
    state.materialResults.Reset();
    if (byRow) {
        state.geometryKey = geometryKey;
        state.requestedKey = geometryKey;
        state.materialMap = std::move(materialMap);
        state.placements = BuildSessionMaterialPlacements(*session.plugin.renderDefinition, *row);
    } else {
        state.geometryKey.clear();
        state.requestedKey.clear();
        state.materialMap.clear();
        state.placements.clear();
    }
    // バッチで描いていた個体を初めてスロットで描くときは、読込時のアップロードと同じく先読みする。
    // 定義と行から作ったメッシュは、候補が変わるたびに上げ直すので、そのたびに今の行の材質ランタイムで先読みする
    // (組み立てを作り直さないので、session.materialRuntimes は今の候補を指さない)。
    // 先読みを済ませた候補は控えて飛ばす。アニメの画像は候補によらないので、最初の上げのときだけ集める。
    if (firstUpload || byRow) {
        std::vector<SessionMaterialPlacement> newPlacements;
        std::vector<std::pair<std::string, size_t>> newCandidates;
        if (byRow) {
            // 定義の無い組は byRow にならないので、ここでだけ定義を参照する。
            const rs::legacy_plugin::PluginRenderDefinition& definition = *session.plugin.renderDefinition;
            for (size_t i = 0; i < row->parts.size(); ++i) {
                std::pair<std::string, size_t> candidate{definition.identityKey, row->parts[i].candidateLayoutIndex};
                if (state.preloadedCandidates.count(candidate) != 0) continue;
                newPlacements.push_back(state.placements[i]);
                newCandidates.push_back(std::move(candidate));
            }
        }
        if (firstUpload || !newPlacements.empty()) {
            rs::render::MeshPipeline& pipeline = app.ScenePipeline(static_cast<UINT>(slotIndex));
            const std::vector<SessionMaterialPlacement>* rowPlacements = byRow ? &newPlacements : nullptr;
            app.RunUploadCommands(
                [&](ID3D12Device* device, DirectX::ResourceUploadBatch& upload) {
                    PreloadSessionTextures(pipeline, device, upload, session, rowPlacements, firstUpload);
                },
                UploadCompletion::NoWait);
            state.preloadedCandidates.insert(newCandidates.begin(), newCandidates.end());
        }
    }
    slot.hasGpuMesh = true;
    return true;
}

std::optional<RowMaterialRoute> SlotRowMaterialRoute(const SceneSlotPool::Slot& slot) {
    if (slot.rowMesh.geometryKey.empty()) return std::nullopt;
    return RowMaterialRoute{slot.rowMesh.placements, slot.rowMesh.materialMap, &slot.rowMesh.materialResults};
}

bool SlotUsesAssemblyPartWorlds(const SceneSlotPool::Slot& slot, const rs::legacy_plugin::PluginRenderRow* row) {
    return SlotNeedsAssembly(slot, row) || (slot.hasGpuMesh && !SlotRowMaterialRoute(slot).has_value());
}

bool ReleaseIdleBatchedSlotMesh(App& app, SceneSlotPool::Slot& slot, size_t slotIndex) {
    // スロットで描いたあとバッチへ戻った個体が、GPUのメッシュを手放すまでの猶予フレーム数。
    // 付け外しが続くハイライトで、メッシュを上げ直し続けないようにする。
    constexpr unsigned kBatchedSlotMeshReleaseFrames = 120;
    if (!slot.hasGpuMesh || ++slot.batchedFramesWithMesh < kBatchedSlotMeshReleaseFrames) return false;
    const UINT gpuSlot = static_cast<UINT>(slotIndex);
    app.ReleaseSceneSlotMesh(gpuSlot);
    // 解放はスロットの表示の状態も初期へ戻すので、バッチで描く個体として隠し直す。
    app.SetSceneSlotVisible(gpuSlot, false);
    ReleaseSlotMeshState(slot);
    slot.batchedFramesWithMesh = 0;
    return true;
}

} // namespace rs::app
