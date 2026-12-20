#include "SwitchAssignmentResolve.h"
#include "../PluginSchema.h"

namespace rs::legacy_pi::sidecar {

std::optional<size_t> FindWritableSwitchIndex(
    const std::vector<rs::legacy_pi::SwitchDef>& switchDefs, const std::string& label) {
    if (!label.empty() && label.front() == '_') return std::nullopt;
    for (size_t index = 0; index < switchDefs.size(); ++index)
        if (switchDefs[index].name == label) return index;
    return std::nullopt;
}

std::vector<std::pair<size_t, int32_t>> ResolveSwitchAssignmentValues(
    const std::vector<rs::legacy_pi::SwitchDef>& switchDefs,
    const SwitchAssignment& assignment,
    std::vector<std::string>* outIgnoredKeys) {
    std::vector<std::pair<size_t, int32_t>> values;
    for (const std::pair<const std::string, int>& entry : assignment) {
        const std::string& key = entry.first;
        const std::optional<size_t> resolvedIndex = FindWritableSwitchIndex(switchDefs, key);
        if (!resolvedIndex.has_value()) {
            if (outIgnoredKeys != nullptr) outIgnoredKeys->push_back(key);
            continue;
        }
        values.emplace_back(*resolvedIndex, static_cast<int32_t>(entry.second));
    }
    return values;
}

std::vector<std::pair<size_t, int32_t>> ResolveSwitchAssignmentChanges(
    const std::vector<rs::legacy_pi::SwitchDef>& switchDefs,
    const std::vector<int32_t>& currentSwitchOptions,
    const SwitchAssignment& assignment,
    std::vector<std::string>* outIgnoredKeys) {
    std::vector<std::pair<size_t, int32_t>> changes;
    for (const std::pair<size_t, int32_t>& resolved :
         ResolveSwitchAssignmentValues(switchDefs, assignment, outIgnoredKeys)) {
        const int32_t currentValue = resolved.first < currentSwitchOptions.size()
                                         ? currentSwitchOptions[resolved.first]
                                         : 0;
        if (currentValue != resolved.second) changes.push_back(resolved);
    }
    return changes;
}

} // namespace rs::legacy_pi::sidecar
