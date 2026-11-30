//
// PluginTriggers.h - プラグイン定義が持つ発動条件(TriggerInfo)を、全部1回ずつ渡して走査する
//
// 「どのスイッチを参照しているか」を集める処理は、発動条件を持つ項目の一覧を毎回自分で
// 並べると、項目を足したときの直し漏れで集計が食い違う。列挙はここ1か所に置く。
//
#pragma once

#include "PluginSchema.h"

namespace rs::legacy_pi {

// def が持つ全部の発動条件を fn(const TriggerInfo&) へ渡す。
template <typename Fn>
void ForEachTrigger(const PluginDefinition& def, Fn&& fn) {
    for (const ModelPart& part : def.parts) {
        for (const StaticCustomizer& value : part.customizers) fn(value.trig);
        for (const ChangeModelRef& value : part.changeModels) fn(value.trig);
        for (const ChangeMaterialCustomizer& value : part.changeMaterials) fn(value.trig);
        for (const TextureStep& step : part.textureSteps) fn(step.Trig());
        for (const ChangeAlphaCustomizer& value : part.changeAlphas) fn(value.trig);
        for (const MaterialFlagCustomizer& value : part.envMaps) fn(value.trig);
        for (const MaterialFlagCustomizer& value : part.bumpMaps) fn(value.trig);
        for (const MaterialFlagCustomizer& value : part.alphaZeroTests) fn(value.trig);
        for (const MaterialFlagCustomizer& value : part.transparents) fn(value.trig);
        for (const MaterialFlagCustomizer& value : part.noCastShadows) fn(value.trig);
        for (const MaterialFlagCustomizer& value : part.noReceiveShadows) fn(value.trig);
    }
    for (const SoundEffectRef& sound : def.soundEffects) fn(sound.trig);
    for (const HeadlightDef& headlight : def.headlights) fn(headlight.trig);
    for (const ParticleDef& particle : def.particles) fn(particle.trig);
    for (const RailEffectorDef& effector : def.railEffectors) fn(effector.trig);
}

} // namespace rs::legacy_pi
