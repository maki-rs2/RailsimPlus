//
// SwitchFlipSmokeDriver.cpp
//
#include "SwitchFlipSmokeDriver.h"

#include <chrono>
#include <cstddef>
#include <unordered_map>

#include <spdlog/spdlog.h>

#include "../gpu/App.h"
#include "../scene/SceneRenderer.h"
#include "../scene/SignalModelSet.h"
#include "../action/SwitchEditService.h"
#include "../../plugins/schema/PluginSchema.h"
#include "../../world/alignment/GuidJson.h"
#include "../../world/scene/SceneRegistry.h"

namespace rs::app {

namespace {
constexpr int kSwitchFlipFrames[] = {60, 80, 100, 120, 140};
// 奇数回目の切替で、切替の前後これだけのフレームの間、車両のスロットをハイライトにする。
constexpr int kHighlightFramesBefore = 3;
constexpr int kHighlightFramesAfter = 3;
// 切替結果を出すのは、切替の次のフレームの描画が終わったあと(=切替の2フレーム後)。
constexpr int kResultDelayFrames = 2;
constexpr float kProbeHighlightTint[4] = {1.0f, 0.9f, 0.2f, 0.3f};

bool IsHighlightedFlip(int flipIndex) { return flipIndex % 2 == 1; }
} // namespace

void SwitchFlipSmokeDriver::MaybeLogMeasuredSync(int frame, double syncMs) {
    if (switchFlipMeasureFrame_ >= 0 && frame == switchFlipMeasureFrame_) {
        spdlog::info("[switch-flip-smoke] frame={} スイッチ反映Sync所要={:.2f}ms", frame, syncMs);
        switchFlipMeasureFrame_ = -1;
    }
}

void SwitchFlipSmokeDriver::MaybeFlip(int frame, rs::world::SceneRegistry& sceneRegistry,
                                      SceneRenderer& sceneRenderer, App& app) {
    if (!active_ || switchFlipNextIndex_ >= static_cast<int>(std::size(kSwitchFlipFrames)) ||
        frame != kSwitchFlipFrames[switchFlipNextIndex_]) {
        return;
    }
    // 初回のみターゲット(スロット経路=IsStaticInstancedがfalseを返す
    // Sceneryエンティティ、かつ選択肢2つ以上のスイッチを持つもの)を選定する。
    // 症状(同一フォルダが複数配置されそれぞれ異なるスイッチ値を持つ情報表示系
    // プラグイン)に寄せるため、同一folderUtf8が2件以上あるものを優先する
    // (1件しかないと単なるterrain設定用スイッチ等を拾ってしまうため)。
    if (rs::world::GuidIsNil(switchFlipEntityId_)) {
        std::unordered_map<std::string, int> folderCounts;
        for (const rs::world::SceneEntity& candidate : sceneRegistry.Entities()) {
            if (candidate.category != rs::world::SceneEntityCategory::Scenery) continue;
            ++folderCounts[candidate.folderUtf8];
        }

        auto tryPick = [&](bool requireDuplicateFolder) {
            for (const rs::world::SceneEntity& candidate : sceneRegistry.Entities()) {
                if (candidate.category != rs::world::SceneEntityCategory::Scenery) continue;
                if (requireDuplicateFolder && folderCounts[candidate.folderUtf8] < 2) continue;
                if (sceneRenderer.IsStaticInstanced(candidate.folderUtf8, sceneRegistry.DisplaySwitchOptions(candidate)))
                    continue; // 静的インスタンス化経路は対象外
                const std::vector<rs::legacy_pi::SwitchDef>* switchDefs =
                    sceneRenderer.TryGetSwitchDefs(candidate.folderUtf8);
                if (!switchDefs) continue;
                std::vector<size_t> multiValueIndices;
                for (size_t i = 0; i < switchDefs->size(); ++i) {
                    if ((*switchDefs)[i].entries.size() >= 2) multiValueIndices.push_back(i);
                }
                if (multiValueIndices.empty()) continue;
                switchFlipEntityId_ = candidate.guid;
                switchFlipFolderUtf8_ = candidate.folderUtf8;
                switchFlipSwitchIndices_ = multiValueIndices;
                spdlog::info("[switch-flip-smoke] frame={} target選定(同一folder{}件) "
                             "id={} folder={} switchable数={}",
                             frame, folderCounts[candidate.folderUtf8], rs::world::GuidToHex(switchFlipEntityId_),
                             switchFlipFolderUtf8_, switchFlipSwitchIndices_.size());
                return true;
            }
            return false;
        };
        if (!tryPick(/*requireDuplicateFolder=*/true)) tryPick(/*requireDuplicateFolder=*/false);

        if (rs::world::GuidIsNil(switchFlipEntityId_)) {
            // 対象データが無い環境(プラグイン未配置のレイアウト等)でも異常終了させず、
            // 警告だけ出してNフレーム完走→exit code 0で終える(以降の切替試行は
            // switchFlipEntityIdが無効値のままスキップされ続ける)。
            spdlog::warn("[switch-flip-smoke] frame={} スロット経路の対象エンティティが見つかりません(切替を省略します)",
                         frame);
        }
    }

    if (!rs::world::GuidIsNil(switchFlipEntityId_)) {
        const rs::world::SceneEntity* target = sceneRegistry.FindEntity(switchFlipEntityId_);
        const std::vector<rs::legacy_pi::SwitchDef>* switchDefs =
            sceneRenderer.TryGetSwitchDefs(switchFlipFolderUtf8_);
        if (target && switchDefs && !switchFlipSwitchIndices_.empty()) {
            const size_t switchIndex =
                switchFlipSwitchIndices_[static_cast<size_t>(switchFlipNextIndex_) %
                                         switchFlipSwitchIndices_.size()];
            const size_t entryCount = (*switchDefs)[switchIndex].entries.size();
            const int32_t currentValue =
                switchIndex < target->switchOptions.size() ? target->switchOptions[switchIndex] : 0;
            const int32_t newValue =
                static_cast<int32_t>((static_cast<size_t>(currentValue) + 1) % entryCount);
            spdlog::info("[switch-flip-smoke] frame={} id={} switch[{}]({}) {} -> {}", frame,
                         rs::world::GuidToHex(switchFlipEntityId_), switchIndex, (*switchDefs)[switchIndex].name,
                         currentValue, newValue);
            SwitchEditService({.registry = &sceneRegistry,
                .switchDefs = [&sceneRenderer](const std::string& folder) {
                    return sceneRenderer.TryGetSwitchDefs(folder);
                }}).Set(switchFlipEntityId_, SwitchLayer::Saved, switchIndex, newValue);
            switchFlipMeasureFrame_ = frame + 1;
        }
    }
    FlipCar(frame, sceneRegistry, sceneRenderer, app);
    FlipStatic(frame, sceneRegistry, sceneRenderer, app);
    ++switchFlipNextIndex_;
}

void SwitchFlipSmokeDriver::PickCarTarget(int frame, SceneRenderer& sceneRenderer,
                                          rs::world::SceneRegistry& sceneRegistry) {
    carTargetSearched_ = true;
    for (const rs::world::SceneEntity& candidate : sceneRegistry.Entities()) {
        if (candidate.category != rs::world::SceneEntityCategory::Car) continue;
        UINT slotIndex = 0;
        if (!sceneRenderer.FindHighlightSlotForEntity(candidate.guid, slotIndex)) continue;
        const std::vector<rs::legacy_pi::SwitchDef>* switchDefs =
            sceneRenderer.TryGetSwitchDefs(candidate.folderUtf8);
        if (!switchDefs) continue;
        std::vector<size_t> multiValueIndices;
        for (size_t i = 0; i < switchDefs->size(); ++i) {
            if ((*switchDefs)[i].entries.size() >= 2) multiValueIndices.push_back(i);
        }
        if (multiValueIndices.empty()) continue;
        carFlipEntityId_ = candidate.guid;
        carFlipFolderUtf8_ = candidate.folderUtf8;
        carFlipSwitchIndices_ = multiValueIndices;
        spdlog::info("[switch-flip-smoke] frame={} 車両target選定 id={} folder={} slot={} switchable数={}",
                     frame, rs::world::GuidToHex(carFlipEntityId_), carFlipFolderUtf8_, slotIndex,
                     carFlipSwitchIndices_.size());
        return;
    }
    spdlog::warn("[switch-flip-smoke] frame={} 車両の対象エンティティが見つかりません(車両の切替を省略します)",
                 frame);
}

void SwitchFlipSmokeDriver::FlipCar(int frame, rs::world::SceneRegistry& sceneRegistry,
                                    SceneRenderer& sceneRenderer, App& app) {
    if (!carTargetSearched_) PickCarTarget(frame, sceneRenderer, sceneRegistry);
    if (rs::world::GuidIsNil(carFlipEntityId_)) return;
    const rs::world::SceneEntity* target = sceneRegistry.FindEntity(carFlipEntityId_);
    const std::vector<rs::legacy_pi::SwitchDef>* switchDefs =
        sceneRenderer.TryGetSwitchDefs(carFlipFolderUtf8_);
    if (!target || !switchDefs || carFlipSwitchIndices_.empty()) return;

    carBefore_ = {};
    if (const SceneSlotPool::Slot* slot = sceneRenderer.FindSlotForEntity(carFlipEntityId_)) {
        UINT slotIndex = 0;
        sceneRenderer.FindHighlightSlotForEntity(carFlipEntityId_, slotIndex);
        carBefore_ = {true, slotIndex, slot->residency.generation, app.SceneMeshUploadCount(slotIndex)};
    }
    const size_t switchIndex = carFlipSwitchIndices_[static_cast<size_t>(switchFlipNextIndex_) %
                                                     carFlipSwitchIndices_.size()];
    const size_t entryCount = (*switchDefs)[switchIndex].entries.size();
    const int32_t currentValue =
        switchIndex < target->switchOptions.size() ? target->switchOptions[switchIndex] : 0;
    const int32_t newValue = static_cast<int32_t>((static_cast<size_t>(currentValue) + 1) % entryCount);
    spdlog::info("[switch-flip-smoke] frame={} 車両 id={} switch[{}]({}) {} -> {} ハイライト={}", frame,
                 rs::world::GuidToHex(carFlipEntityId_), switchIndex, (*switchDefs)[switchIndex].name,
                 currentValue, newValue, IsHighlightedFlip(switchFlipNextIndex_) ? "あり" : "なし");
    SwitchEditService({.registry = &sceneRegistry,
        .switchDefs = [&sceneRenderer](const std::string& folder) {
            return sceneRenderer.TryGetSwitchDefs(folder);
        }}).Set(carFlipEntityId_, SwitchLayer::Saved, switchIndex, newValue);
    carResultFrame_ = frame + kResultDelayFrames;
    carFlipIndex_ = switchFlipNextIndex_;
}

void SwitchFlipSmokeDriver::FlipStatic(int frame, rs::world::SceneRegistry& sceneRegistry,
                                       SceneRenderer& sceneRenderer, App& app) {
    staticBefore_ = {app.InstanceBatches().CreatedBatchCount(), app.UploadCommandCount(), app.WaitedUploadCount()};
    staticFlipCount_ = 0;
    SignalModelSet& signalModels = sceneRenderer.SignalModels();
    const SwitchEditService edits({.registry = &sceneRegistry, .signalModels = &signalModels,
        .switchDefs = [&sceneRenderer](const std::string& folder) { return sceneRenderer.TryGetSwitchDefs(folder); }});
    // entity のスイッチを1つ、静的バッチで描く別の組になる値へ進める。書いたら true。
    const auto flip = [&](const rs::world::SceneEntity& entity, SwitchLayer layer) {
        const StaticMeshVariantSet* current = nullptr;
        if (!sceneRenderer.TryGetStaticInstanceVariants(entity.folderUtf8, sceneRegistry.DisplaySwitchOptions(entity), &current,
                                                        entity.isSignalModel, entity.definitionFile)) return false;
        const std::vector<rs::legacy_pi::SwitchDef>* defs = sceneRenderer.TryGetSwitchDefs(entity.folderUtf8);
        if (defs == nullptr) return false;
        for (size_t step = 0; step < defs->size(); ++step) {
            const size_t index = (static_cast<size_t>(switchFlipNextIndex_) + step) % defs->size();
            const size_t entryCount = (*defs)[index].entries.size();
            if (entryCount < 2) continue;
            std::vector<int32_t> options = sceneRegistry.DisplaySwitchOptions(entity);
            if (options.size() <= index) options.resize(index + 1, 0);
            const int32_t value = static_cast<int32_t>((static_cast<size_t>(options[index]) + 1) % entryCount);
            const int32_t before = options[index];
            options[index] = value;
            const StaticMeshVariantSet* next = nullptr;
            if (!sceneRenderer.TryGetStaticInstanceVariants(entity.folderUtf8, options, &next, entity.isSignalModel,
                                                            entity.definitionFile) || next == current) continue;
            spdlog::info("[switch-flip-smoke] frame={} 静的{} id={} switch[{}]({}) {} -> {}", frame,
                         entity.isSignalModel ? "(信号)" : "", rs::world::GuidToHex(entity.guid), index,
                         (*defs)[index].name, before, value);
            edits.Set(entity.guid, layer, index, value);
            return true;
        }
        return false;
    };
    // 対象は最初の切替のときに、実際に切り替えられる個体の中から選ぶ。
    for (StaticTarget& target : staticTargets_) {
        const bool signal = &target == &staticTargets_[1];
        const std::vector<rs::world::SceneEntity>& entities =
            signal ? signalModels.Entities() : sceneRegistry.Entities();
        const SwitchLayer layer = signal ? SwitchLayer::RunOverride : SwitchLayer::Saved;
        if (rs::world::GuidIsNil(target.id) && !target.searched) {
            target.searched = true;
            for (const rs::world::SceneEntity& candidate : entities) {
                if (candidate.category != rs::world::SceneEntityCategory::Scenery ||
                    !rs::world::MayUseStaticInstancing(candidate) || !flip(candidate, layer)) continue;
                target.id = candidate.guid;
                ++staticFlipCount_;
                break;
            }
            if (rs::world::GuidIsNil(target.id))
                spdlog::warn("[switch-flip-smoke] frame={} 静的バッチの切替対象({})が見つかりません(候補の個体{}件)", frame,
                             signal ? "信号" : "情景", entities.size());
            continue;
        }
        if (rs::world::GuidIsNil(target.id)) continue;
        const rs::world::SceneEntity* entity = signal ? signalModels.FindEntity(target.id) : sceneRegistry.FindEntity(target.id);
        if (entity != nullptr && flip(*entity, layer)) ++staticFlipCount_;
    }
    staticResultFrame_ = frame + kResultDelayFrames;
    staticFlipIndex_ = switchFlipNextIndex_;
}

void SwitchFlipSmokeDriver::LogStaticResult(int frame, double sinceLastMs, App& app) {
    if (staticResultFrame_ < 0) return;
    if (frame == staticResultFrame_ - 1) staticNextFrameMs_ = sinceLastMs;
    if (frame != staticResultFrame_) return;
    staticResultFrame_ = -1;
    spdlog::info("[switch-flip-smoke] frame={} 静的の結果 切替={} 書いた対象={} 次のフレーム所要={:.2f}ms "
                 "その次={:.2f}ms 新しく作ったバッチ={} アップロード={}回(うち同期={}回)",
                 frame, staticFlipIndex_, staticFlipCount_, staticNextFrameMs_, sinceLastMs,
                 app.InstanceBatches().CreatedBatchCount() - staticBefore_.createdBatches,
                 app.UploadCommandCount() - staticBefore_.uploads,
                 app.WaitedUploadCount() - staticBefore_.waitedUploads);
}

void SwitchFlipSmokeDriver::StartFullRebuildCheck(int frame, rs::world::SceneRegistry& sceneRegistry, App& app) {
    // 構造の変更は、差分更新でなく全再構築へ回る。個体の置換は本番でも使う入口で、値は変えない。
    for (const StaticTarget& target : staticTargets_) {
        const rs::world::SceneEntity* entity = rs::world::GuidIsNil(target.id) ? nullptr : sceneRegistry.FindEntity(target.id);
        if (entity == nullptr) continue;
        diffInstanceCounts_ = app.InstanceBatches().DefinitionBatches().InstanceCountsByKey();
        sceneRegistry.ReplaceEntityPlugin(entity->guid, entity->folderUtf8, entity->switchOptions);
        rebuildCheckFrame_ = frame;
        rebuildCheckFlipIndex_ = switchFlipNextIndex_;
        return;
    }
    spdlog::warn("[switch-flip-smoke] frame={} 全再構築との照合: SceneRegistry の対象が無いので省略します", frame);
}

void SwitchFlipSmokeDriver::FinishFullRebuildCheck(int frame, App& app, bool placementPending) {
    if (rebuildCheckFrame_ < 0 || frame <= rebuildCheckFrame_ + kResultDelayFrames || placementPending) return;
    rebuildCheckFrame_ = -1;
    if (rebuildCheckFlipIndex_ != switchFlipNextIndex_) {
        spdlog::warn("[switch-flip-smoke] frame={} 全再構築との照合: 途中で次の切替が入ったので省略します", frame);
        return;
    }
    const std::map<std::string, size_t> rebuilt = app.InstanceBatches().DefinitionBatches().InstanceCountsByKey();
    size_t differing = 0;
    for (const auto& [key, count] : diffInstanceCounts_) {
        const auto found = rebuilt.find(key);
        const size_t other = found == rebuilt.end() ? 0 : found->second;
        if (other == count) continue;
        ++differing;
        if (differing <= 5) spdlog::error("[switch-flip-smoke] 配置数が違うバッチ key={} 差分更新={} 全再構築={}", key, count, other);
    }
    for (const auto& [key, count] : rebuilt) {
        if (diffInstanceCounts_.contains(key)) continue;
        ++differing;
        if (differing <= 5) spdlog::error("[switch-flip-smoke] 配置数が違うバッチ key={} 差分更新=0 全再構築={}", key, count);
    }
    spdlog::info("[switch-flip-smoke] frame={} 全再構築との照合 バッチ={}件 違い={}件 RESULT: {}", frame,
                 diffInstanceCounts_.size(), differing, differing == 0 ? "PASS" : "FAIL");
}

void SwitchFlipSmokeDriver::TickCarProbe(int frame, SceneRenderer& sceneRenderer,
                                         rs::world::SceneRegistry& sceneRegistry, App& app, bool placementPending) {
    if (!active_) return;
    const double nowSeconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const double sinceLastMs = (nowSeconds - lastProbeSeconds_) * 1000.0;
    lastProbeSeconds_ = nowSeconds;
    const bool staticResultFrame = frame == staticResultFrame_;
    LogStaticResult(frame, sinceLastMs, app);
    if (staticResultFrame && rebuildCheckFrame_ < 0) StartFullRebuildCheck(frame, sceneRegistry, app);
    FinishFullRebuildCheck(frame, app, placementPending);
    if (rs::world::GuidIsNil(carFlipEntityId_)) return;

    // ハイライトは、選択が無いときにUIが毎フレーム消すので、描画の前に毎フレーム立て直す。
    bool wantHighlight = false;
    for (int flipIndex = 0; flipIndex < static_cast<int>(std::size(kSwitchFlipFrames)); ++flipIndex) {
        if (!IsHighlightedFlip(flipIndex)) continue;
        const int flipFrame = kSwitchFlipFrames[flipIndex];
        if (frame >= flipFrame - kHighlightFramesBefore && frame <= flipFrame + kHighlightFramesAfter)
            wantHighlight = true;
    }
    UINT slotIndex = 0;
    if (wantHighlight && sceneRenderer.FindHighlightSlotForEntity(carFlipEntityId_, slotIndex)) {
        app.SetSlotHighlight(0, true, slotIndex, kProbeHighlightTint);
        carHighlightOn_ = true;
    } else if (carHighlightOn_) {
        const float noTint[4] = {0, 0, 0, 0};
        app.SetSlotHighlight(0, false, 0, noTint);
        carHighlightOn_ = false;
    }

    if (carResultFrame_ < 0 || frame != carResultFrame_) return;
    carResultFrame_ = -1;
    const SceneSlotPool::Slot* slot = sceneRenderer.FindSlotForEntity(carFlipEntityId_);
    UINT afterSlotIndex = 0;
    const bool hasSlot = slot != nullptr && sceneRenderer.FindHighlightSlotForEntity(carFlipEntityId_, afterSlotIndex);
    if (!hasSlot || !carBefore_.hasSlot) {
        spdlog::warn("[switch-flip-smoke] frame={} 車両の結果 切替={} スロット無し(切替前={} 切替後={})", frame,
                     carFlipIndex_, carBefore_.hasSlot ? "あり" : "なし", hasSlot ? "あり" : "なし");
        return;
    }
    const bool sameSlot = afterSlotIndex == carBefore_.slotIndex;
    const int uploads = sameSlot
        ? static_cast<int>(app.SceneMeshUploadCount(afterSlotIndex) - carBefore_.uploadCount) : -1;
    spdlog::info("[switch-flip-smoke] frame={} 車両の結果 切替={} スロット {}->{}({}) 世代 {}->{}({}) "
                 "保管中={} GPU上げ直し={}回 hasGpuMesh={} geometryDirty={} ハイライト中={} "
                 "テクスチャ枠の残り={} 切替次フレーム所要={:.2f}ms",
                 frame, carFlipIndex_, carBefore_.slotIndex, afterSlotIndex, sameSlot ? "同じ" : "変化",
                 carBefore_.generation, slot->residency.generation,
                 slot->residency.generation == carBefore_.generation ? "同じ" : "変化",
                 slot->residency.parked ? "はい" : "いいえ", uploads, slot->hasGpuMesh,
                 slot->carSnapshot.carGeometryDirty, IsHighlightedFlip(carFlipIndex_) ? "はい" : "いいえ",
                 app.ScenePipeline(afterSlotIndex).RemainingTextureSlots(), sinceLastMs);
}

} // namespace rs::app
