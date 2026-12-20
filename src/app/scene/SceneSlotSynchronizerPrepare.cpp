#include "SceneSlotSynchronizer.h"

#include <algorithm>

#include "../gpu/App.h"
#include "../plugin_session/PreloadTextureSet.h"
#include "SlotBatchRow.h"

namespace rs::app {

void DefinitionBatchPreparation::Collect(App& app, const std::vector<SceneSlotPool::Slot>& slots,
                                         std::unordered_set<std::string>& unfinished) {
    *this = {};
    std::unordered_set<std::string> seen;
    for (size_t i = 0; i < slots.size(); ++i) {
        const SceneSlotPool::Slot& slot = slots[i];
        if (!slot.used || slot.residency.category == rs::world::SceneEntityCategory::TrackPlugin) continue;
        // 描く段がバッチを使う組だけを集める(読込時に GPU のメッシュを上げない判定と同じ)。
        if (!CanDrawSlotByBatch(slot.session, slot.isTrainCar)) continue;
        if (RowSlotDrawsNothing(slot, EnsureSlotRow(slot))) continue;
        std::string batchKey = SlotBatchKey(slot);
        if (batchKey.empty() || !seen.insert(batchKey).second) continue;
        if (app.TrainInstanceBatches().HasBatch(batchKey) && !unfinished.contains(batchKey)) continue;
        items_.push_back({std::move(batchKey), i});
    }
    std::erase_if(unfinished, [&seen](const std::string& key) { return !seen.contains(key); });
}

void DefinitionBatchPreparation::Step(App& app, const std::vector<SceneSlotPool::Slot>& slots,
                                      std::unordered_set<std::string>& unfinished) {
    if (Done()) return;
    const Item& item = items_[itemIndex_];
    const PluginSession& session = slots[item.slotIndex].session;
    const rs::legacy_plugin::PluginRenderDefinition& definition = *session.plugin.renderDefinition;
    if (!preload_) preload_ = std::make_shared<const PreloadTextureSet>(CollectPreloadTextures(definition));
    if (!app.TrainInstanceBatches().HasBatch(item.batchKey)) {
        // 作れなかったキーは、描く段がもう一度試して失敗を記録する。
        if (!CreateDefinitionBatch(app, item.batchKey, session, definition, *preload_)) {
            FinishItem(unfinished);
            return;
        }
        unfinished.insert(item.batchKey);
        entryIndex_ = 0;
        return;
    }
    const size_t end = std::min(entryIndex_ + kPreloadEntriesPerStep, PreloadEntryCount(*preload_));
    PreloadDefinitionBatchTextures(app, item.batchKey, *preload_, entryIndex_, end);
    entryIndex_ = end;
    if (entryIndex_ >= PreloadEntryCount(*preload_)) FinishItem(unfinished);
}

void DefinitionBatchPreparation::FinishItem(std::unordered_set<std::string>& unfinished) {
    unfinished.erase(items_[itemIndex_].batchKey);
    ++itemIndex_;
    preload_.reset();
    entryIndex_ = 0;
}

} // namespace rs::app
