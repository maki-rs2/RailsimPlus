#pragma once

#include <cstddef>
#include <cstdint>
#include "../../world/alignment/Guid.h"

namespace rs::app {
struct PluginSession;
}

namespace rs::app {

enum class TrainBatchFallbackReason { Fade, Joint, DynamicStretchZy, Empty, Upload, Unavailable,
                                      MissingDefinition, StretchZy, Highlight, RowTexture };
// 計測(RS_PROFILE_TRAIN_ROWS=1)が有効か。ProfileTrainRow の引数作りが要るときは、先にこれを見る。
bool TrainRowsEnabled();
void RecordTrainBatchFallback(const rs::world::Guid& entity, TrainBatchFallbackReason reason);
// 行の材質の分類を数える。batched: バッチで描いたか。
void ProfileTrainRow(const rs::world::Guid& entity, uint64_t residencyGeneration,
                     PluginSession& session, bool batched);
void RecordTrainRowFrame(size_t batchedCount, size_t fallbackCount, size_t drawGroups, size_t estimatedDraws);
void WriteTrainRowProfile();

} // namespace rs::app
