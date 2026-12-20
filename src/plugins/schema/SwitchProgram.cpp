#include "SwitchProgram.h"

#include <algorithm>
#include <cassert>
#include <stdexcept>

namespace rs::legacy_pi {

bool ActiveTriggers::operator()(const TriggerInfo& trig) const {
    assert(trig.id >= 0 && static_cast<size_t>(trig.id) < bits_.size());
    return bits_.at(static_cast<size_t>(trig.id));
}

void ActiveTriggers::Clear(int first, int end) {
    std::fill(bits_.begin() + first, bits_.begin() + end, false);
}

std::vector<int32_t> BuildSwitchValues(const SwitchProgram& program, const SwitchResolver& resolve) {
    std::vector<int32_t> values;
    values.reserve(program.switchNames.size());
    for (const std::string& name : program.switchNames) values.push_back(resolve ? resolve(name) : 0);
    return values;
}

namespace {

void VisitNode(const SwitchProgram& program, size_t index, std::span<const int32_t> values,
               ActiveTriggers& result) {
    const SwitchProgram::Node& node = program.nodes[index];
    for (const int id : node.triggers) result.Set(id, true);
    for (const size_t branchIndex : node.branches) {
        const SwitchProgram::Branch& branch = program.branches[branchIndex];
        int32_t value = 0;
        if (branch.expressionIndex >= 0) {
            const ExprResult expr = EvalSwitchExpr(program.expressions[static_cast<size_t>(branch.expressionIndex)], values);
            value = expr.ok ? expr.value : 0;
        } else {
            value = values[static_cast<size_t>(branch.switchIndex)];
        }
        if (branch.condition) value = value != 0 ? 1 : 0;
        const auto found = branch.cases.find(value);
        if (found != branch.cases.end()) {
            for (const size_t child : found->second) VisitNode(program, child, values, result);
        }
        for (const SwitchProgram::DefaultEdge& edge : branch.defaults) {
            if (std::find(edge.declaredValues.begin(), edge.declaredValues.end(), value) == edge.declaredValues.end())
                VisitNode(program, edge.child, values, result);
        }
    }
}

} // namespace

void EvaluateSwitchGroup(const SwitchProgram& program, const SwitchProgram::Group& group,
                         std::span<const int32_t> values, ActiveTriggers& result) {
    if (values.size() != program.switchNames.size()) throw std::invalid_argument("switch value count");
    result.Clear(group.firstTrigger, group.endTrigger);
    VisitNode(program, group.root, values, result);
}

ActiveTriggers Evaluate(const SwitchProgram& program, std::span<const int32_t> values) {
    ActiveTriggers result(program.triggerCount);
    for (const SwitchProgram::Group& group : program.groups) EvaluateSwitchGroup(program, group, values, result);
    return result;
}

ActiveTriggers Evaluate(const SwitchProgram& program, const SwitchResolver& resolve) {
    return Evaluate(program, BuildSwitchValues(program, resolve));
}

ActiveTriggers EvaluateAllZero(const SwitchProgram& program) {
    return Evaluate(program, std::vector<int32_t>(program.switchNames.size(), 0));
}

} // namespace rs::legacy_pi
