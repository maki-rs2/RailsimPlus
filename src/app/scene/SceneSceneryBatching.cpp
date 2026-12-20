#include "SceneSceneryBatching.h"

#include <algorithm>
#include <map>
#include <string_view>

#include <spdlog/spdlog.h>

#include "../../platform/EnvironmentVariable.h"
#include "../gpu/App.h"
#include "../plugin_session/PluginSession.h"
#include "../plugin_session/SessionFrameStep.h"

namespace rs::app {
namespace {

using Reason = TrainBatchFallbackReason;

// 計測のログを出す間隔(フレーム数)。
constexpr size_t kProfileWindowFrames = 120;

uint64_t InstanceKeyOf(size_t slotIndex, const SceneSlotPool::Slot& slot) {
    return rs::render::CombineContinuityKey(static_cast<uint64_t>(slotIndex), slot.residency.generation);
}

} // namespace

void SceneSceneryBatching::BeginFrame(size_t slotCount) {
    currentFrameStats_ = {};
    accepted_.clear();
    ++frameSerial_;
    if (entries_.size() != slotCount) entries_.resize(slotCount);
}

std::optional<TrainBatchFallbackReason> SceneSceneryBatching::TryAddInstance(
    App& app, size_t slotIndex, SceneSlotPool::Slot& slot) {
    const auto reject = [this](Reason reason) {
        ++currentFrameStats_.slotDrawn[static_cast<size_t>(reason)];
        return std::optional<Reason>(reason);
    };
    SlotEntry& entry = entries_[slotIndex];
    SlotDrawCandidate candidate = MakeSlotDrawCandidate(
        slot.session, slot.isTrainCar, EnsureSlotRow(slot));
    candidate.highlighted = app.IsSlotHighlighted(static_cast<UINT>(slotIndex));
    const std::string batchKey = SlotBatchKey(slot);
    candidate.hasBatchKey = !batchKey.empty();
    if (const std::optional<Reason> reason = FirstSlotDrawReason(candidate)) return reject(*reason);
    const rs::legacy_plugin::PluginRenderDefinition& definition = *candidate.definition;

    if (failedBatchKeys_.contains(batchKey)) return reject(Reason::Upload);
    if (!EnsureDefinitionBatch(app, batchKey, slot.session, definition, currentFrameStats_.resolve)) {
        failedBatchKeys_.insert(batchKey);
        spdlog::warn("[scenery_batching] EnsureBatchに失敗しました(以後このキーは再試行しません): key={}", batchKey);
        return reject(Reason::Upload);
    }
    const SlotRowResult result = ResolveSlotBatchRow(app, batchKey, slot, definition, entry.cache, currentFrameStats_.resolve);
    if (result.status != SlotRowStatus::Ready) return reject(SlotRowFailureReason(result.status));
    entry.timedAnimation = slot.session.hasTimedAnimation;
    if (result.changed) ++entry.resolveSerial;
    accepted_[batchKey].push_back(slotIndex);
    ++currentFrameStats_.batchedSlots;
    return std::nullopt;
}

bool SceneSceneryBatching::Rebuild(App& app, const std::string& batchKey, const std::vector<size_t>& members,
                                   const std::vector<SceneSlotPool::Slot>& slots) {
    rs::render::TrainInstanceBatch* batch = app.TrainInstanceBatches().FindBatch(batchKey);
    if (batch == nullptr) return false;
    batch->ClearInstances();
    std::map<size_t, std::vector<uint32_t>> groups;
    for (const size_t slotIndex : members) {
        const SceneSlotPool::Slot& slot = slots[slotIndex];
        const SlotEntry& entry = entries_[slotIndex];
        const uint32_t instanceIndex = static_cast<uint32_t>(batch->InstanceCount());
        const std::vector<rs::render::PartXform> parts = BuildDefinitionPartXforms(
            slot.session.plugin.def.parts.size(), slot.sceneryPick.latestDynamicWorlds, slot.cachedEntityWorld);
        if (!batch->AddInstance(parts, entry.cache.resolved.values, InstanceKeyOf(slotIndex, slot))) {
            ++currentFrameStats_.addFailures;
            continue;
        }
        groups[entry.cache.submeshSequence].push_back(instanceIndex);
    }
    std::vector<rs::render::TrainDrawGroup> drawGroups;
    drawGroups.reserve(groups.size());
    for (const auto& [sequence, instances] : groups) drawGroups.push_back({instances, batch->SubmeshSequence(sequence)});
    if (batch->SetDrawGroups(drawGroups)) return true;
    spdlog::error("[scenery_batching] 描画のまとまりを設定できませんでした");
    return false;
}

void SceneSceneryBatching::EndFrame(App& app, const std::vector<SceneSlotPool::Slot>& slots) {
    rs::render::TrainInstanceBatchManager& batches = app.TrainInstanceBatches();
    std::unordered_set<std::string> liveKeys;
    liveKeys.reserve(accepted_.size());
    for (const auto& [batchKey, members] : accepted_) {
        liveKeys.insert(batchKey);
        const rs::render::TrainInstanceBatch* batch = batches.FindBatch(batchKey);
        if (batch == nullptr) continue;
        // 個体の並び・行・バッチの世代(stable)と、姿勢・時間で動くアニメ(motion)を別々の指紋にして、
        // 積み直した理由を分けて数える。
        uint64_t stable = rs::render::CombineContinuityKey(rs::render::kContinuitySeed, batch->Generation());
        uint64_t motion = rs::render::kContinuitySeed;
        for (const size_t slotIndex : members) {
            const SceneSlotPool::Slot& slot = slots[slotIndex];
            const SlotEntry& entry = entries_[slotIndex];
            stable = rs::render::CombineContinuityKey(stable, InstanceKeyOf(slotIndex, slot));
            stable = rs::render::CombineContinuityKey(stable, entry.resolveSerial);
            motion = rs::render::CombineContinuityKey(motion, slot.sceneryDraw.poseRevision);
            if (entry.timedAnimation) motion = rs::render::CombineContinuityKey(motion, frameSerial_);
        }
        BatchState& state = states_[batchKey];
        if (state.built && state.stableFingerprint == stable && state.motionFingerprint == motion) {
            ++currentFrameStats_.unchanged;
            continue;
        }
        if (state.built && state.stableFingerprint == stable) ++currentFrameStats_.rebuiltMotion;
        else ++currentFrameStats_.rebuiltOther;
        state.built = Rebuild(app, batchKey, members, slots);
        state.stableFingerprint = stable;
        state.motionFingerprint = motion;
    }
    currentFrameStats_.batches = accepted_.size();
    // 個体がいなくなったバッチは、前の個体を残さないよう1回だけ空にする。
    for (auto it = states_.begin(); it != states_.end();) {
        if (batches.FindBatch(it->first) == nullptr) {
            it = states_.erase(it);
            continue;
        }
        if (it->second.built && !accepted_.contains(it->first)) {
            batches.FindBatch(it->first)->ClearInstances();
            it->second.built = false;
        }
        ++it;
    }
    if (batches.PruneUnused(liveKeys, kBatchPruneGraceFrames, IsSceneryBatchKey) > 0) failedBatchKeys_.clear();
    if (rs::platform::LoadProfileEnabled()) LogProfile();
}

void SceneSceneryBatching::LogProfile() {
    const FrameStats& frame = currentFrameStats_;
    windowTotals_.slots += frame.slots;
    windowTotals_.noPose += frame.noPose;
    windowTotals_.batchedSlots += frame.batchedSlots;
    size_t drawnBySlot = 0;
    for (const size_t count : frame.slotDrawn) drawnBySlot += count;
    // 数えた個体のどれにも入らずに消えたスロット(0であるべき)。
    const size_t accounted = frame.batchedSlots + drawnBySlot + frame.noPose;
    unaccountedSlots_ += frame.slots > accounted ? frame.slots - accounted : accounted - frame.slots;
    for (size_t i = 0; i < frame.slotDrawn.size(); ++i) windowTotals_.slotDrawn[i] += frame.slotDrawn[i];
    windowTotals_.rebuiltMotion += frame.rebuiltMotion;
    windowTotals_.rebuiltOther += frame.rebuiltOther;
    windowTotals_.unchanged += frame.unchanged;
    windowTotals_.addFailures += frame.addFailures;
    windowTotals_.resolve.ensureBatchFailures += frame.resolve.ensureBatchFailures;
    // 積み直したバッチ数を、フレームごとの最大でも見る(止まった個体のバッチが毎フレーム積み直されていないか)。
    maxRebuiltOtherPerFrame_ = std::max(maxRebuiltOtherPerFrame_, frame.rebuiltOther);
    maxRebuiltMotionPerFrame_ = std::max(maxRebuiltMotionPerFrame_, frame.rebuiltMotion);
    if (++windowFrames_ < kProfileWindowFrames) return;
    const double frames = static_cast<double>(windowFrames_);
    std::string reasons;
    for (size_t i = 0; i < windowTotals_.slotDrawn.size(); ++i) {
        if (windowTotals_.slotDrawn[i] == 0) continue;
        reasons += std::string(" ") + std::string(magic_enum::enum_name(static_cast<Reason>(i))) + "=" +
                   std::to_string(static_cast<double>(windowTotals_.slotDrawn[i]) / frames);
    }
    if (windowTotals_.slots > 0 || windowTotals_.batchedSlots > 0 || !reasons.empty() || frame.batches > 0)
        spdlog::info("[scenery_batching] frames={} slots/frame={:.2f} noPose/frame={:.2f} unaccounted={} "
                     "batchedSlots/frame={:.2f} slotDrawn/frame:{} batches={} "
                     "rebuiltMotion={}(max/frame {}) rebuiltOther={}(max/frame {}) unchanged/frame={:.2f} "
                     "addFailures={} ensureFailures={}",
                     windowFrames_, static_cast<double>(windowTotals_.slots) / frames,
                     static_cast<double>(windowTotals_.noPose) / frames, unaccountedSlots_,
                     static_cast<double>(windowTotals_.batchedSlots) / frames,
                     reasons.empty() ? " none" : reasons, frame.batches, windowTotals_.rebuiltMotion,
                     maxRebuiltMotionPerFrame_, windowTotals_.rebuiltOther, maxRebuiltOtherPerFrame_,
                     static_cast<double>(windowTotals_.unchanged) / frames, windowTotals_.addFailures,
                     windowTotals_.resolve.ensureBatchFailures);
    windowTotals_ = {};
    unaccountedSlots_ = 0;
    windowFrames_ = 0;
    maxRebuiltOtherPerFrame_ = 0;
    maxRebuiltMotionPerFrame_ = 0;
}

} // namespace rs::app
