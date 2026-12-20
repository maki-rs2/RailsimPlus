//
// PluginTriggers.h - プラグイン定義が持つ発動条件(TriggerInfo)を、全部1回ずつ渡して走査する
//
// 「どのスイッチを参照しているか」を集める処理は、発動条件を持つ項目の一覧を毎回自分で
// 並べると、項目を足したときの直し漏れで集計が食い違う。列挙はここ1か所に置く。
//
#pragma once

#include "PluginSchema.h"

namespace rs::legacy_pi {

// def が持つ全部の発動条件を fn(size_t group, const TriggerInfo&) へ渡す。group は、
// 同じパーツの発動条件(パーツの外のものは同じ一覧の発動条件)で同じ番号になる。
template <typename Definition, typename Fn>
void ForEachTriggerInGroups(Definition& def, Fn&& fn) {
    size_t group = 0;
    for (auto& part : def.parts) {
        for (auto& value : part.customizers) fn(group, value.trig);
        for (auto& value : part.changeModels) fn(group, value.trig);
        for (auto& value : part.changeMaterials) fn(group, value.trig);
        for (auto& step : part.textureSteps) fn(group, step.Trig());
        for (auto& value : part.changeAlphas) fn(group, value.trig);
        for (auto& value : part.envMaps) fn(group, value.trig);
        for (auto& value : part.bumpMaps) fn(group, value.trig);
        for (auto& value : part.alphaZeroTests) fn(group, value.trig);
        for (auto& value : part.transparents) fn(group, value.trig);
        for (auto& value : part.noCastShadows) fn(group, value.trig);
        for (auto& value : part.noReceiveShadows) fn(group, value.trig);
        ++group;
    }
    for (auto& sound : def.soundEffects) fn(group, sound.trig);
    ++group;
    for (auto& headlight : def.headlights) fn(group, headlight.trig);
    ++group;
    for (auto& particle : def.particles) fn(group, particle.trig);
    ++group;
    for (auto& effector : def.railEffectors) fn(group, effector.trig);
}

// def が持つ全部の発動条件を fn(const TriggerInfo&) へ渡す。
template <typename Fn>
void ForEachTrigger(const PluginDefinition& def, Fn&& fn) {
    ForEachTriggerInGroups(def, [&fn](size_t, const TriggerInfo& trig) { fn(trig); });
}

} // namespace rs::legacy_pi
