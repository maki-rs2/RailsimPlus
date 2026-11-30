#include "SwitchDependencyGate.h"

#include "PartCustomizerSchema.h"

namespace rs::legacy_pi {

void SwitchDependencyGate::AddTrigger(const TriggerInfo& trig) {
    if (!CollectTriggerSwitchRefs(trig, names_)) alwaysChanged_ = true;
    valid_ = false;
}

bool SwitchDependencyGate::Changed(const SwitchResolver& resolve) {
    if (alwaysChanged_) return true;
    bool changed = !valid_ || values_.size() != names_.size();
    values_.resize(names_.size());
    for (size_t i = 0; i < names_.size(); ++i) {
        const int32_t value = resolve ? resolve(names_[i]) : 0;
        if (values_[i] != value) {
            values_[i] = value;
            changed = true;
        }
    }
    valid_ = true;
    return changed;
}

} // namespace rs::legacy_pi
