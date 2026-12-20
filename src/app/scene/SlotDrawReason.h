#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "../diagnostics/TrainRowProfile.h"
#include "../../plugins/load/PluginRenderDefinition.h"

namespace rs::app {

// スロットを定義単位のバッチで描くときの共通処理。車両と、動く部品を持つ情景が使う。
// バッチは定義ごとに1つで、キーは「所有者の接頭辞 + 定義のキー」。所有者ごとに空にし方と捨て方が違うので、
// 同じマネージャの中でも接頭辞で分ける。定義のキーは、読み直しの世代を含む識別キー(PluginRenderDefinition::identityKey)。
inline constexpr std::string_view kTrainBatchKeyPrefix = "train-definition|";
inline constexpr std::string_view kScenerySlotBatchKeyPrefix = "scenery-slot|";

// 使われなくなったバッチを捨てるまでの猶予フレーム数。_CAMDIST量子化ヒステリシスによるバッチキー往復を
// 吸収するため、LOD境界での数フレーム分の揺れ動きより十分大きく取る。
// GPU資源の解放可否は、この猶予と別にフェンスで判定する。
inline constexpr unsigned kBatchPruneGraceFrames = 120;

// 定義が無いときは空。
std::string SlotDefinitionBatchKey(std::string_view prefix,
                                   const rs::legacy_plugin::PluginRenderDefinition* definition);
bool IsSceneryBatchKey(const std::string& key);

// スロットで描く条件の入力。
struct SlotDrawCandidate {
    float fadeAlpha = 1.0f;
    bool dynamicStretchZy = false;
    const rs::legacy_plugin::PluginRenderDefinition* definition = nullptr;
    bool highlighted = false;
    bool hasBatchKey = false;
    bool unresolvedJoint = false;
    bool emptyAssembly = false;
};

// 条件の表を上から見て、最初に当たった理由を返す。無ければバッチで描ける。
std::optional<TrainBatchFallbackReason> FirstSlotDrawReason(const SlotDrawCandidate& candidate);

} // namespace rs::app
