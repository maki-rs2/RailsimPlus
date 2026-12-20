#include "SwitchDependencyGate.h"

#include <utility>

namespace rs::legacy_pi {

void SwitchDependencyGate::SetIndices(std::vector<int> indices) {
    indices_ = std::move(indices);
    values_.assign(indices_.size(), 0);
    valid_ = false;
}

bool SwitchDependencyGate::Changed(std::span<const int32_t> values) {
    bool changed = !valid_;
    for (size_t i = 0; i < indices_.size(); ++i) {
        const int32_t value = values[static_cast<size_t>(indices_[i])];
        changed = changed || values_[i] != value;
        values_[i] = value;
    }
    valid_ = true;
    return changed;
}

} // namespace rs::legacy_pi
