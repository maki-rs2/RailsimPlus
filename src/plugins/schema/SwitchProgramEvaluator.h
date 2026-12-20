#pragma once

#include "SwitchDependencyGate.h"
#include "SwitchProgram.h"

namespace rs::legacy_pi {

class SwitchProgramEvaluator {
public:
    const ActiveTriggers& Evaluate(const std::shared_ptr<const SwitchProgram>& program,
                                   uint64_t generation, const SwitchResolver& resolve);
    size_t LastEvaluatedGroupCount() const { return evaluatedGroups_; }
private:
    std::shared_ptr<const SwitchProgram> program_;
    ActiveTriggers active_;
    std::vector<int32_t> values_;
    std::vector<SwitchDependencyGate> gates_;
    uint64_t generation_ = 0;
    bool valid_ = false;
    size_t evaluatedGroups_ = 0;
};

} // namespace rs::legacy_pi
