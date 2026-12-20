#include "SwitchProgram.h"

#include "PluginTriggers.h"

#include <algorithm>
#include <map>
#include <set>
#include <functional>
#include <string>
#include <unordered_map>

namespace rs::legacy_pi {
namespace {

// 節と段の表の鍵。手順は定義の中のものを指すだけで写さない(コンパイル中は定義の条件が動かない)。
// 段は「何を読むか」、節は手順の全部で見分ける。
struct StepRef {
    size_t parent = 0;
    const TriggerStep* step = nullptr;
};

void HashCombine(size_t& seed, size_t value) {
    seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
}

size_t HashReadKey(const StepRef& key) {
    size_t seed = std::hash<size_t>{}(key.parent);
    HashCombine(seed, static_cast<size_t>(key.step->trigger));
    HashCombine(seed, std::hash<std::string>{}(key.step->switchName));
    HashCombine(seed, std::hash<std::string>{}(key.step->condition));
    HashCombine(seed, key.step->switchIsExpression ? 1U : 0U);
    return seed;
}

bool SameRead(const TriggerStep& a, const TriggerStep& b) {
    return a.trigger == b.trigger && a.switchIsExpression == b.switchIsExpression && a.switchName == b.switchName &&
           a.condition == b.condition;
}

struct ReadKeyHash {
    size_t operator()(const StepRef& key) const { return HashReadKey(key); }
};
struct ReadKeyEqual {
    bool operator()(const StepRef& a, const StepRef& b) const { return a.parent == b.parent && SameRead(*a.step, *b.step); }
};
// 節は、属する段の番号と、その段のどの値で降りるかで見分ける(何を読むかは段が見分けている)。
struct CaseRef {
    size_t branch = 0;
    const TriggerStep* step = nullptr;
};
struct CaseKeyHash {
    size_t operator()(const CaseRef& key) const {
        size_t seed = std::hash<size_t>{}(key.branch);
        for (const int value : key.step->caseValues) HashCombine(seed, std::hash<int>{}(value));
        HashCombine(seed, key.step->isDefaultCase ? 1U : 0U);
        HashCombine(seed, key.step->negateCondition ? 1U : 0U);
        return seed;
    }
};
struct CaseKeyEqual {
    bool operator()(const CaseRef& a, const CaseRef& b) const {
        return a.branch == b.branch && a.step->caseValues == b.step->caseValues &&
               a.step->isDefaultCase == b.step->isDefaultCase &&
               a.step->declaredCaseValues == b.step->declaredCaseValues &&
               a.step->negateCondition == b.step->negateCondition;
    }
};

class ProgramCompiler {
public:
    explicit ProgramCompiler(SwitchProgram& program) : program_(program) {}

    void CollectNames(const PluginDefinition& def) {
        for (const SwitchDef& sw : def.switches) program_.switchNames.push_back(sw.name);
        // 同じ式は多くの条件の祖先に繰り返し現れるので、式の文字列ごとに1回だけパースする。
        std::vector<std::string> refs;
        std::set<std::string> parsedTexts;
        ForEachTrigger(def, [&](const TriggerInfo& trig) {
            for (const TriggerStep& step : trig.chain) {
                if (step.trigger == TriggerKind::Condition || step.switchIsExpression) {
                    const std::string& text = step.trigger == TriggerKind::Condition ? step.condition : step.switchName;
                    if (parsedTexts.insert(text).second) CollectSwitchRefs(text, refs);
                } else if (std::find(refs.begin(), refs.end(), step.switchName) == refs.end()) {
                    refs.push_back(step.switchName);
                }
            }
        });
        const auto append = [&](bool system) {
            for (const std::string& name : refs) {
                if ((!name.empty() && name.front() == '_') != system) continue;
                if (std::find(program_.switchNames.begin(), program_.switchNames.end(), name) == program_.switchNames.end())
                    program_.switchNames.push_back(name);
            }
        };
        append(true);
        append(false);
        for (size_t i = 0; i < program_.switchNames.size(); ++i)
            indices_.try_emplace(program_.switchNames[i], static_cast<int>(i));
    }

    void AddTrigger(size_t groupIndex, TriggerInfo& trig) {
        const auto [groupIt, newGroup] = groupIds_.try_emplace(groupIndex, program_.groups.size());
        if (newGroup) {
            SwitchProgram::Group group;
            group.root = AddNode();
            group.firstTrigger = static_cast<int>(program_.triggerCount);
            program_.groups.push_back(std::move(group));
        }
        SwitchProgram::Group& group = program_.groups[groupIt->second];
        trig.id = static_cast<int>(program_.triggerCount++);
        group.endTrigger = static_cast<int>(program_.triggerCount);
        // 列挙の順では、続く条件どうしが祖先の手順の大半を共有する。前の条件と同じ前置きは
        // 前回たどった節をそのまま使い、鍵を作って表を引くのは違う段からにする。分かれた段でも、
        // 前の条件と同じものを読むなら同じ段なので、読む中身(式の文字列)のハッシュは取らない。
        if (newGroup) {
            lastChain_ = nullptr;
            lastPath_.assign(1, group.root);
            lastBranches_.clear();
        }
        size_t shared = 0;
        while (lastChain_ != nullptr && shared < trig.chain.size() && shared < lastChain_->size() &&
               trig.chain[shared] == (*lastChain_)[shared])
            ++shared;
        lastPath_.resize(shared + 1);
        const bool sameReadAtFork = lastChain_ != nullptr && shared < trig.chain.size() &&
                                    shared < lastChain_->size() && SameRead(trig.chain[shared], (*lastChain_)[shared]);
        const size_t forkBranch = sameReadAtFork ? lastBranches_[shared] : 0;
        lastBranches_.resize(shared);
        size_t parent = lastPath_.back();
        for (size_t stepIndex = shared; stepIndex < trig.chain.size(); ++stepIndex) {
            const TriggerStep& step = trig.chain[stepIndex];
            const size_t branchId =
                stepIndex == shared && sameReadAtFork ? forkBranch : GetBranch(parent, step, group);
            lastBranches_.push_back(branchId);
            const auto [nodeIt, newNode] = nodeIds_.try_emplace(CaseRef{branchId, &step}, 0);
            if (newNode) {
                const size_t child = AddNode();
                nodeIt->second = child;
                SwitchProgram::Branch& branch = program_.branches[branchId];
                if (step.trigger == TriggerKind::Condition) {
                    branch.cases[step.negateCondition ? 0 : 1].push_back(child);
                } else if (step.isDefaultCase) {
                    branch.defaults.push_back({child, step.declaredCaseValues});
                } else {
                    std::set<int> unique(step.caseValues.begin(), step.caseValues.end());
                    for (const int value : unique) branch.cases[value].push_back(child);
                }
            }
            parent = nodeIt->second;
            lastPath_.push_back(parent);
        }
        lastChain_ = &trig.chain;
        program_.nodes[parent].triggers.push_back(trig.id);
    }

private:
    size_t AddNode() {
        program_.nodes.emplace_back();
        return program_.nodes.size() - 1;
    }

    // 段はグループの中でだけ共有されるので、段を作ったときにその参照をグループの依存へ足せば漏れない。
    size_t GetBranch(size_t parent, const TriggerStep& step, SwitchProgram::Group& group) {
        const auto [it, inserted] = branchIds_.try_emplace(StepRef{parent, &step}, program_.branches.size());
        if (!inserted) return it->second;
        SwitchProgram::Branch branch;
        branch.condition = step.trigger == TriggerKind::Condition;
        if (branch.condition || step.switchIsExpression) {
            const std::string& text = branch.condition ? step.condition : step.switchName;
            const auto [exprIt, newExpr] = expressionIds_.try_emplace(text, static_cast<int>(program_.expressions.size()));
            if (newExpr) {
                program_.expressions.push_back(CompileSwitchExpr(text, [&](const std::string& name) {
                    return indices_.at(name);
                }));
                std::vector<std::string> names;
                CollectSwitchRefs(program_.expressions.back(), names);
                std::vector<int> indices;
                for (const std::string& name : names) indices.push_back(indices_.at(name));
                expressionRefs_.push_back(std::move(indices));
            }
            branch.expressionIndex = exprIt->second;
            for (const int index : expressionRefs_[static_cast<size_t>(exprIt->second)]) AddDependency(group, index);
        } else {
            branch.switchIndex = indices_.at(step.switchName);
            AddDependency(group, branch.switchIndex);
        }
        program_.branches.push_back(std::move(branch));
        program_.nodes[parent].branches.push_back(it->second);
        return it->second;
    }

    static void AddDependency(SwitchProgram::Group& group, int index) {
        if (std::find(group.dependencies.begin(), group.dependencies.end(), index) == group.dependencies.end())
            group.dependencies.push_back(index);
    }

    SwitchProgram& program_;
    std::map<std::string, int> indices_;
    std::vector<std::vector<int>> expressionRefs_;
    const std::vector<TriggerStep>* lastChain_ = nullptr;
    std::vector<size_t> lastPath_;
    std::vector<size_t> lastBranches_;
    std::map<std::string, int> expressionIds_;
    std::map<size_t, size_t> groupIds_;
    std::unordered_map<CaseRef, size_t, CaseKeyHash, CaseKeyEqual> nodeIds_;
    std::unordered_map<StepRef, size_t, ReadKeyHash, ReadKeyEqual> branchIds_;
};

} // namespace

std::shared_ptr<const SwitchProgram> CompileSwitchProgram(PluginDefinition& def) {
    std::shared_ptr<SwitchProgram> program = std::make_shared<SwitchProgram>();
    ProgramCompiler compiler(*program);
    compiler.CollectNames(def);
    ForEachTriggerInGroups(def, [&](size_t group, TriggerInfo& trig) { compiler.AddTrigger(group, trig); });
    return program;
}

} // namespace rs::legacy_pi
