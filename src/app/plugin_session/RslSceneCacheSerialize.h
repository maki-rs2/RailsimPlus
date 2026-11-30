#pragma once

#include <cstddef>

#include <nlohmann/json_fwd.hpp>

#include "LayoutSession.h"
#include "RslLayoutSerialize.h"

namespace rs::app {

// レイアウトファイルの specVersion。保存と読込が同じ値を見る。
inline constexpr int kRslSpecVersion = 2;

nlohmann::json SceneCacheToJson(const LayoutSceneCache& cache,
                                const PluginTypeClassifier& classifier);
void RestoreSceneCache(const nlohmann::json& scene, LayoutSceneCache& cache,
                       std::vector<rs::core::LayoutWarning>* warnings = nullptr);
size_t CountPlacementItems(const rs::world::ManualPlacementOverlay& overlay,
                           const nlohmann::json& placements);

}  // namespace rs::app
