//
// SchemaSwitchRefs.cpp - トリガーやパーツが指定スイッチを参照しているかの判定（SchemaWalk.cpp から分離）
//
// 走査で集めた TriggerInfo を読むだけで、パーツ走査そのものには依存しない。
//
#include "PluginTriggers.h"

#include <algorithm>
#include "SchemaInternal.h"

namespace rs::legacy_pi {

bool TriggerReferencesAnySwitch(const TriggerInfo& trig, const std::vector<std::string>& names) {
    for (const TriggerStep& step : trig.chain) {
        for (const std::string& name : names) {
            if (step.trigger == TriggerKind::Condition) {
                if (ExprReferencesSwitch(step.condition, name)) return true;
            } else if (step.switchIsExpression) {
                if (ExprReferencesSwitch(step.switchName, name)) return true;
            } else {
                if (step.switchName == name) return true;
            }
        }
    }
    return false;
}

bool CollectTriggerSwitchRefs(const TriggerInfo& trig, std::vector<std::string>& out) {
    bool ok = true;
    for (const TriggerStep& step : trig.chain) {
        if (step.trigger == TriggerKind::Condition) {
            ok = CollectSwitchRefs(step.condition, out) && ok;
        } else if (step.switchIsExpression) {
            ok = CollectSwitchRefs(step.switchName, out) && ok;
        } else if (std::find(out.begin(), out.end(), step.switchName) == out.end()) {
            out.push_back(step.switchName);
        }
    }
    return ok;
}

void AddReferencedSwitches(const TriggerInfo& trig, const std::vector<std::string>& candidates,
                           std::set<std::string>& referenced) {
    for (const std::string& name : candidates) {
        if (referenced.count(name) != 0) continue;
        if (TriggerReferencesAnySwitch(trig, std::vector<std::string>{name})) referenced.insert(name);
    }
}

bool DefinitionReferencesAnySwitch(const PluginDefinition& def, const std::vector<std::string>& names) {
    bool found = false;
    ForEachTrigger(def, [&](const TriggerInfo& trig) {
        if (!found) found = TriggerReferencesAnySwitch(trig, names);
    });
    return found;
}

} // namespace rs::legacy_pi
