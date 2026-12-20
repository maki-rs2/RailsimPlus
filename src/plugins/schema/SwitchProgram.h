#pragma once

#include "SwitchExpr.h"
#include "TriggerInfo.h"

#include <cstddef>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace rs::legacy_pi {

struct PluginDefinition;

class ActiveTriggers {
public:
    explicit ActiveTriggers(size_t count = 0) : bits_(count, false) {}
    bool operator()(const TriggerInfo& trig) const;
    bool operator==(const ActiveTriggers&) const = default;
    void Set(int id, bool active) { bits_.at(static_cast<size_t>(id)) = active; }
    void Clear(int first, int end);
    size_t Size() const { return bits_.size(); }
private:
    std::vector<bool> bits_;
};

struct SwitchProgram {
    struct DefaultEdge {
        size_t child = 0;
        std::vector<int> declaredValues;
    };
    struct Branch {
        int switchIndex = -1;
        int expressionIndex = -1;
        bool condition = false;
        std::unordered_map<int32_t, std::vector<size_t>> cases;
        std::vector<DefaultEdge> defaults;
    };
    struct Node {
        std::vector<int> triggers;
        std::vector<size_t> branches;
    };
    struct Group {
        size_t root = 0;
        int firstTrigger = 0;
        int endTrigger = 0;
        std::vector<int> dependencies;
    };
    std::vector<std::string> switchNames;
    std::vector<CompiledSwitchExpr> expressions;
    std::vector<Node> nodes;
    std::vector<Branch> branches;
    std::vector<Group> groups;
    size_t triggerCount = 0;
};

// 条件番号は定義へ書き込み、コンパイル結果は定義のコピー間で共有する。
std::shared_ptr<const SwitchProgram> CompileSwitchProgram(PluginDefinition& def);
std::vector<int32_t> BuildSwitchValues(const SwitchProgram& program, const SwitchResolver& resolve);
ActiveTriggers Evaluate(const SwitchProgram& program, std::span<const int32_t> values);
// resolve が返す値で評価する(値の列を作る段と合わせて1回)。resolve が空なら全部0。
ActiveTriggers Evaluate(const SwitchProgram& program, const SwitchResolver& resolve);
// 全スイッチを0として評価する。読込時の既定の状態。
ActiveTriggers EvaluateAllZero(const SwitchProgram& program);
void EvaluateSwitchGroup(const SwitchProgram& program, const SwitchProgram::Group& group,
                         std::span<const int32_t> values, ActiveTriggers& result);

} // namespace rs::legacy_pi
