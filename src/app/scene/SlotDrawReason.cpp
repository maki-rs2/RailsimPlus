#include "SlotDrawReason.h"

namespace rs::app {
namespace {

using Reason = TrainBatchFallbackReason;

// スロットで描く条件の表。上から順に見て、最初に当たったものが理由になる。
struct DrawReasonRule {
    Reason reason;
    bool (*applies)(const SlotDrawCandidate&);
};
constexpr DrawReasonRule kDrawReasonRules[] = {
    {Reason::Fade, [](const SlotDrawCandidate& c) { return c.fadeAlpha < 1.0f; }},
    {Reason::DynamicStretchZy, [](const SlotDrawCandidate& c) { return c.dynamicStretchZy; }},
    {Reason::MissingDefinition, [](const SlotDrawCandidate& c) { return c.definition == nullptr; }},
    {Reason::StretchZy, [](const SlotDrawCandidate& c) { return c.definition->hasStretchZy; }},
    {Reason::Highlight, [](const SlotDrawCandidate& c) { return c.highlighted; }},
    {Reason::Unavailable, [](const SlotDrawCandidate& c) { return !c.hasBatchKey; }},
    {Reason::Joint, [](const SlotDrawCandidate& c) { return c.unresolvedJoint; }},
    // 静的な組立メッシュを持たない(可動部のみで構成される等)定義は、バッチを作れないので
    // 毎フレームの無駄なアップロードの試行を避けてスロットへ回す。
    {Reason::Empty, [](const SlotDrawCandidate& c) { return c.emptyAssembly; }},
};

} // namespace

std::string SlotDefinitionBatchKey(std::string_view prefix,
                                   const rs::legacy_plugin::PluginRenderDefinition* definition) {
    if (definition == nullptr) return {};
    return std::string(prefix) + definition->identityKey;
}

bool IsSceneryBatchKey(const std::string& key) {
    return key.starts_with(kScenerySlotBatchKeyPrefix);
}

std::optional<TrainBatchFallbackReason> FirstSlotDrawReason(const SlotDrawCandidate& candidate) {
    for (const DrawReasonRule& rule : kDrawReasonRules)
        if (rule.applies(candidate)) return rule.reason;
    return std::nullopt;
}

} // namespace rs::app
