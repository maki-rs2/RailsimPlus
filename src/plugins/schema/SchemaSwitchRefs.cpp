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

bool TriggerSwitchRefs::ReferencesAnyOf(const std::vector<std::string>& candidates) const {
    for (const std::string& candidate : candidates) {
        if (std::find(names.begin(), names.end(), candidate) != names.end()) return true;
        for (const std::string& expr : unparsableExprs)
            if (expr.find(candidate) != std::string::npos) return true;
    }
    return false;
}

TriggerSwitchRefs BuildTriggerSwitchRefs(const TriggerInfo& trig) {
    TriggerSwitchRefs refs;
    for (const TriggerStep& step : trig.chain) {
        const bool isExpression = step.trigger == TriggerKind::Condition || step.switchIsExpression;
        if (!isExpression) {
            if (std::find(refs.names.begin(), refs.names.end(), step.switchName) == refs.names.end())
                refs.names.push_back(step.switchName);
            continue;
        }
        const std::string& expr = step.trigger == TriggerKind::Condition ? step.condition : step.switchName;
        if (!CollectSwitchRefs(expr, refs.names)) refs.unparsableExprs.push_back(expr);
    }
    return refs;
}

bool CollectTriggerSwitchRefs(const TriggerInfo& trig, std::vector<std::string>& out) {
    const TriggerSwitchRefs refs = BuildTriggerSwitchRefs(trig);
    for (const std::string& name : refs.names)
        if (std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    return refs.unparsableExprs.empty();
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
