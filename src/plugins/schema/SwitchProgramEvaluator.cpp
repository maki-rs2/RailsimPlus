#include "SwitchProgramEvaluator.h"

#include <cassert>
#include <stdexcept>

namespace rs::legacy_pi {

const ActiveTriggers& SwitchProgramEvaluator::Evaluate(const std::shared_ptr<const SwitchProgram>& program,
                                                       uint64_t generation, const SwitchResolver& resolve) {
    evaluatedGroups_ = 0;
    if (program_ != program) {
        program_ = program;
        active_ = ActiveTriggers(program ? program->triggerCount : 0);
        gates_.assign(program ? program->groups.size() : 0, SwitchDependencyGate{});
        for (size_t i = 0; i < gates_.size(); ++i) gates_[i].SetIndices(program->groups[i].dependencies);
        valid_ = false;
    }
    if (valid_ && generation_ == generation) return active_;
    assert(program);
    if (!program) throw std::logic_error("missing switch program");
    values_ = BuildSwitchValues(*program, resolve);
    for (size_t i = 0; i < gates_.size(); ++i) {
        if (!gates_[i].Changed(values_)) continue;
        EvaluateSwitchGroup(*program, program->groups[i], values_, active_);
        ++evaluatedGroups_;
    }
    generation_ = generation;
    valid_ = true;
    return active_;
}

} // namespace rs::legacy_pi
