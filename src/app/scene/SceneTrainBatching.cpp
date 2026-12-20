#include "SceneTrainBatching.h"

#include "../gpu/App.h"
#include "../plugin_session/PluginRuntimeApplier.h"
#include "../diagnostics/TrainRowProfile.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <unordered_map>
#include <utility>

#include <spdlog/spdlog.h>

namespace rs::app {
namespace {
// 車両のバッチだけを対象にする(情景のバッチは別の持ち主が空にし、捨てる)。
bool IsTrainBatchKey(const std::string& key) { return !IsSceneryBatchKey(key); }
}

bool BuildTrainRowSubmeshes(const rs::legacy_plugin::PluginRenderDefinition& definition,
                            const rs::legacy_plugin::PluginRenderRow& row,
                            const rs::render::TrainInstanceBatch& batch,
                            std::vector<rs::render::SubMesh>& output) {
    output.clear();
    std::vector<rs::render::SubMesh> semiParts;
    for (const rs::render::SubMesh& source : definition.mesh.submeshes) {
        const auto part = std::find_if(row.parts.begin(), row.parts.end(), [&source](const auto& item) {
            return source.materialIndex >= item.materialFirst && source.materialIndex - item.materialFirst < item.materials.size();
        });
        if (part == row.parts.end()) continue;
        const rs::render::Material& material = part->materials[source.materialIndex - part->materialFirst];
        const rs::render::TextureAlphaStats texture = batch.TextureAlphaFor(material);
        if (!material.texturePath.empty() && !texture.valid) return false;
        std::vector<rs::render::SubMesh> classified;
        rs::render::AppendClassifiedSubmesh(source, &material, texture, rs::render::AlphaZeroKBuildEnabled(), classified);
        output.push_back(classified.front());
        if (classified.size() == 2) semiParts.push_back(classified.back());
    }
    output.insert(output.end(), semiParts.begin(), semiParts.end());
    rs::render::SortSubmeshesByMaterialAlpha(output, [&definition](uint32_t index) {
        return definition.mesh.SortAlphaAt(index);
    });
    return true;
}

void SceneTrainBatching::BeginFrame(App& app, const std::vector<SceneSlotPool::Slot>& slots) {
    app.TrainInstanceBatches().ClearInstancesIn(IsTrainBatchKey);
    currentFrameStats_ = {};
    frameGroups_.clear();
    batchInstanceCounts_.clear();
    slotBatchKeys_.assign(slots.size(), {});
    slotStaticOverrideCaches_.resize(slots.size());

    std::unordered_set<std::string> contentKeys;
    std::unordered_set<std::string> folders;
    const std::chrono::steady_clock::time_point indexStart = std::chrono::steady_clock::now();
    for (size_t slotIndex = 0; slotIndex < slots.size(); ++slotIndex) {
        const SceneSlotPool::Slot& slot = slots[slotIndex];
        if (!slot.used || !slot.isTrainCar || !slot.carSnapshot.carSnapshotValid) {
            slotStaticOverrideCaches_[slotIndex] = {};
            continue;
        }

        const std::string batchKey = SlotBatchKey(slot);
        if (batchKey.empty()) {
            slotStaticOverrideCaches_[slotIndex] = {};
            continue;
        }
        slotBatchKeys_[slotIndex] = batchKey;
        ++batchInstanceCounts_[batchKey];
        if (countKeyKinds_) {
            contentKeys.insert(slot.residency.contentKey);
            folders.insert(slot.residency.folderUtf8);
        }
        ++currentFrameStats_.indexedSlots;
    }
    currentFrameStats_.indexTime = std::chrono::steady_clock::now() - indexStart;
    currentFrameStats_.distinctKeys = batchInstanceCounts_.size();
    currentFrameStats_.distinctContentKeys = contentKeys.size();
    currentFrameStats_.distinctFolders = folders.size();
    currentFrameStats_.keysWithCount1 = 0;
    currentFrameStats_.keysWithCount2 = 0;
    currentFrameStats_.keysWithCount3to4 = 0;
    currentFrameStats_.keysWithCount5plus = 0;
    for (const std::pair<const std::string, size_t>& entry : batchInstanceCounts_) {
        if (entry.second == 1) ++currentFrameStats_.keysWithCount1;
        else if (entry.second == 2) ++currentFrameStats_.keysWithCount2;
        else if (entry.second <= 4) ++currentFrameStats_.keysWithCount3to4;
        else ++currentFrameStats_.keysWithCount5plus;
    }
}

bool SceneTrainBatching::TryAddInstance(App& app, size_t slotIndex, SceneSlotPool::Slot& slot) {
    const std::chrono::steady_clock::time_point eligibilityStart =
        std::chrono::steady_clock::now();
    ++currentFrameStats_.eligibilityChecks;
    const auto reject = [&slot](TrainBatchFallbackReason reason) {
        RecordTrainBatchFallback(slot.entityId, reason);
        return false;
    };
    const rs::legacy_plugin::PluginRenderRow* row = EnsureSlotRow(slot);
    SlotDrawCandidate candidate = MakeSlotDrawCandidate(slot.session, slot.isTrainCar, row);
    candidate.fadeAlpha = slot.carSnapshot.carFadeAlpha;
    candidate.highlighted = app.IsSlotHighlighted(static_cast<UINT>(slotIndex));
    candidate.hasBatchKey = slotIndex < slotBatchKeys_.size() && !slotBatchKeys_[slotIndex].empty();
    if (const std::optional<TrainBatchFallbackReason> reason = FirstSlotDrawReason(candidate))
        return reject(*reason);
    const rs::legacy_plugin::PluginRenderDefinition& definition = *candidate.definition;
    const std::string& batchKey = slotBatchKeys_[slotIndex];

    currentFrameStats_.eligibilityTime += std::chrono::steady_clock::now() - eligibilityStart;
    if (failedBatchKeys_.contains(batchKey)) return reject(TrainBatchFallbackReason::Upload);
    if (!EnsureDefinitionBatch(app, batchKey, slot.session, definition, currentFrameStats_)) {
        // 内容(mesh/switch確定値等)が変わらない限り再試行しても結果は同じなので、
        // このキーを恒久失敗として記録し、以後はEnsureBatchを呼ばずに即falseへ回す。
        failedBatchKeys_.insert(batchKey);
        spdlog::warn("[train_batching] EnsureBatchに失敗しました(以後このキーは再試行しません): key={}",
                    batchKey);
        return reject(TrainBatchFallbackReason::Upload);
    }
    SlotBatchRowCache& cache = slotStaticOverrideCaches_[slotIndex];
    const SlotRowResult resolved = ResolveSlotBatchRow(app, batchKey, slot, definition, cache, currentFrameStats_);
    if (resolved.status != SlotRowStatus::Ready) return reject(SlotRowFailureReason(resolved.status));
    rs::render::TrainInstanceBatchManager& batches = app.TrainInstanceBatches();
    rs::render::TrainInstanceBatch& batch = *batches.FindBatch(batchKey);
    const std::chrono::steady_clock::time_point addInstanceStart = std::chrono::steady_clock::now();
    // 車両の識別は「スロット番号とスロットの世代」。同じ番号に別の車両が入れば世代が進む。
    const uint64_t instanceKey = rs::render::CombineContinuityKey(
        static_cast<uint64_t>(slotIndex), slot.residency.generation);
    const uint32_t instanceIndex = static_cast<uint32_t>(batch.InstanceCount());
    const bool added = batches.AddInstance(batchKey, BuildCarDefinitionPartTransforms(slot), cache.resolved.values, instanceKey);
    currentFrameStats_.addInstanceTime += std::chrono::steady_clock::now() - addInstanceStart;
    if (!added) return reject(TrainBatchFallbackReason::Upload);
    frameGroups_[batchKey][cache.submeshSequence].push_back(instanceIndex);
    if (TrainRowsEnabled())
        ProfileTrainRow(slot.entityId, slot.residency.generation, slot.session, /*batched=*/true);
    app.SetSceneSlotVisible(static_cast<UINT>(slotIndex), false);
    return true;
}

void SceneTrainBatching::EndFrame(App& app) {
    for (const auto& [key, sequences] : frameGroups_) {
        rs::render::TrainInstanceBatch& batch = *app.TrainInstanceBatches().FindBatch(key);
        std::vector<rs::render::TrainDrawGroup> groups;
        for (const auto& [sequence, instances] : sequences) {
            const std::span<const rs::render::SubMesh> submeshes = batch.SubmeshSequence(sequence);
            groups.push_back({instances, submeshes});
            for (const rs::render::SubMesh& submesh : submeshes)
                currentFrameStats_.estimatedDraws += submesh.NeedsTwoPassDraw() ? 2 : 1;
        }
        currentFrameStats_.drawGroups += groups.size();
        if (!batch.SetDrawGroups(groups)) spdlog::error("[train_batching] 描画のまとまりを設定できませんでした");
    }
    std::unordered_set<std::string> liveKeys;
    liveKeys.reserve(batchInstanceCounts_.size());
    for (const std::pair<const std::string, size_t>& entry : batchInstanceCounts_)
        liveKeys.insert(entry.first);
    const size_t erasedCount = app.TrainInstanceBatches().PruneUnused(liveKeys, kBatchPruneGraceFrames, IsTrainBatchKey);
    // Prune で実際にバッチが破棄された場合のみ負のキャッシュをクリアする。
    // failedBatchKeys_(TryAddInstance内、EnsureBatch失敗時に登録)はSRVプール枯渇による
    // 失敗も「内容不変なら再試行しても無駄」として恒久失敗扱いにしているため、Pruneで
    // プールに空きができても、負のキャッシュが残ったままだと二度と再試行されず、
    // Pruneの効果が意味を成さなくなる。破棄が起きた時だけクリアすることで、
    // 通常フレーム(何も破棄されない大多数のフレーム)では無駄な再試行の波を起こさない。
    if (erasedCount > 0) failedBatchKeys_.clear();
}

} // namespace rs::app
