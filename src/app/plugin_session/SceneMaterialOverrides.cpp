#include "PluginRuntimeApplier.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "../../plugins/load/runtime/AnimationRuntime.h"
#include "../../plugins/load/runtime/MaterialRuntime.h"
#include "PluginSession.h"
#include "../../plugins/load/PluginRenderDefinition.h"

namespace rs::app {
namespace {

void SetTextureOverride(SceneMaterialOverrides& overrides, size_t valueIndex, bool useTexture,
                        const std::string& basePath, const std::string& normalPath,
                        const std::string& pbrPath, bool allowNormal = true, bool allowOrm = true) {
    const auto existing = std::find_if(
        overrides.textureOverrides.begin(), overrides.textureOverrides.end(),
        [valueIndex](const SceneMaterialOverrides::TextureOverride& candidate) {
            return candidate.valueIndex == valueIndex;
        });
    const SceneMaterialOverrides::TextureOverride value{
        valueIndex, useTexture, basePath, normalPath, pbrPath, allowNormal, allowOrm};
    if (existing == overrides.textureOverrides.end()) overrides.textureOverrides.push_back(value);
    else *existing = value;
}

// 定義側の配置は共有ランタイムを指すので、個体の世代を鍵にした控えは使えない。動的な材質の番号は評価に要らない。
SessionMaterialLayout MakeRouteLayout(const RowMaterialRoute& route) {
    return {route.placements, {}, route.materialMap.size(), false, route.resultCache};
}

// 配置ごとの材質の結果を書き込み先へ流す。cacheMaterials が偽で控えがあるときは、控えを世代で作り直して使う。
void WritePlacementMaterials(PluginSession& session, const SessionMaterialLayout& layout,
                             const SessionRuntimeSink& sink, const rs::legacy_pi::ActiveTriggers& resolve) {
    RowMaterialResultCache* rowCache = layout.cacheMaterials ? nullptr : layout.resultCache;
    const uint64_t generation = session.SwitchGeneration();
    if (rowCache && (rowCache->generation != generation ||
                     rowCache->perPlacement.size() != layout.placements.size())) {
        rowCache->perPlacement.assign(layout.placements.size(), {});
        for (size_t i = 0; i < layout.placements.size(); ++i) {
            const rs::legacy_plugin::PartMaterialRuntime* material = layout.placements[i].material;
            if (material && !material->Empty())
                rowCache->perPlacement[i] = material->Apply(resolve, session.DayAlpha());
        }
        rowCache->generation = generation;
    }
    for (size_t i = 0; i < layout.placements.size(); ++i) {
        const SessionMaterialPlacement& placement = layout.placements[i];
        if (!placement.material) continue;
        const rs::legacy_plugin::PartMaterialRuntime& material = *placement.material;
        if (material.Empty()) continue;
        std::vector<rs::legacy_plugin::MaterialApplyResult> uncached;
        const std::vector<rs::legacy_plugin::MaterialApplyResult>* results = nullptr;
        if (rowCache) {
            results = &rowCache->perPlacement[i];
        } else if (layout.cacheMaterials) {
            results = &material.ApplyCached(resolve, generation, session.DayAlpha());
        } else {
            uncached = material.Apply(resolve, session.DayAlpha());
            results = &uncached;
        }
        for (const rs::legacy_plugin::MaterialApplyResult& result : *results) {
            uint32_t index = 0;
            if (placement.Resolve(result.materialId, layout.materialCount, index)) sink.material(index, result);
        }
    }
}

} // namespace

bool MapRowMaterialIndex(const RowMaterialRoute* route, uint32_t& index) {
    if (route == nullptr) return true;
    if (index >= route->materialMap.size() || route->materialMap[index] == rs::legacy_plugin::kRowMaterialUnmapped)
        return false;
    index = route->materialMap[index];
    return true;
}

std::vector<SessionMaterialPlacement> BuildSessionMaterialPlacements(const PluginSession& session) {
    std::vector<SessionMaterialPlacement> result;
    const std::vector<rs::legacy_plugin::LoadedPlugin::PartPlacement>& placements = session.plugin.assemblyPlacements;
    const size_t totalMaterials = session.plugin.assemblyMesh.materials.size();
    for (size_t i = 0; i < placements.size(); ++i) {
        const rs::legacy_plugin::LoadedPlugin::PartPlacement& placement = placements[i];
        const rs::legacy_plugin::PartMaterialRuntime* material = nullptr;
        if (placement.partDefIndex >= 0 && static_cast<size_t>(placement.partDefIndex) < session.materialRuntimes.size())
            material = &session.materialRuntimes[static_cast<size_t>(placement.partDefIndex)];
        // 材質は配置の順に並ぶので、次の配置の手前までがこの配置の材質。
        const size_t end = i + 1 < placements.size() ? placements[i + 1].matBase : totalMaterials;
        const uint32_t count = end > placement.matBase ? static_cast<uint32_t>(end - placement.matBase) : 0;
        result.push_back({placement.partDefIndex, placement.matBase, material, count});
    }
    return result;
}

std::vector<SessionMaterialPlacement> BuildSessionMaterialPlacements(
    const rs::legacy_plugin::PluginRenderDefinition& definition, const rs::legacy_plugin::PluginRenderRow& row) {
    std::vector<SessionMaterialPlacement> result;
    for (const rs::legacy_plugin::PluginRenderRow::Part& part : row.parts)
        result.push_back({part.partDefIndex, static_cast<uint32_t>(part.materialFirst),
                          &definition.materials.at(part.candidateLayoutIndex),
                          static_cast<uint32_t>(part.materials.size())});
    return result;
}

void EvaluateSessionMaterial(PluginSession& session, const SessionMaterialLayout& layout, uint64_t appliedGeneration,
                             const SessionRuntimeSink& sink, bool force,
                             SessionRuntimeEvaluation& evaluation, SessionRuntimeTimings* timings) {
    using ProfileClock = std::chrono::steady_clock;
    evaluation.materialStart = timings ? ProfileClock::now() : ProfileClock::time_point{};
    const bool changed = force || appliedGeneration != session.SwitchGeneration();
    const rs::legacy_pi::ActiveTriggers& resolve = session.ActiveSwitchTriggers();
    // アニメがテクスチャを離すフレームでも、同じ世代の材質結果へ戻してから重ねる。
    // 発動条件はセッションの共通評価器が判定する。
    evaluation.materialsReapplied = changed || session.hasTimedAnimation;
    if (evaluation.materialsReapplied) {
        if (sink.beginMaterials) sink.beginMaterials(changed);
        // 書き込み先が結果を使わないフレームは、評価そのものを省く。
        if (changed || !sink.usesMaterialsOnlyOnChange) WritePlacementMaterials(session, layout, sink, resolve);
    }
    evaluation.animationStart = timings ? ProfileClock::now() : ProfileClock::time_point{};
}

bool EvaluateSessionAnimation(PluginSession& session, const SessionMaterialLayout& layout, uint64_t& appliedGeneration,
                              const SessionRuntimeSink& sink, const SessionRuntimeEvaluation& evaluation,
                              SessionRuntimeTimings* timings) {
    using ProfileClock = std::chrono::steady_clock;
    // 時間で動かないアニメの結果は、スイッチの世代が同じなら前回と同じ。材質を適用し直していなければ
    // 書き込み先には前回の結果が残っているので、作り直さない。
    const bool unchanged = sink.retainsAnimation && !session.hasTimedAnimation && !evaluation.materialsReapplied;
    if (unchanged) {
        if (timings) {
            timings->materials = evaluation.animationStart - evaluation.materialStart;
            timings->animations = {};
        }
        return false;
    }
    const rs::legacy_pi::ActiveTriggers& resolve = session.ActiveSwitchTriggers();
    if (sink.beginAnimations) sink.beginAnimations();
    if (session.hasAnimationRuntimeEntries) {
        for (const SessionMaterialPlacement& placement : layout.placements) {
            if (placement.partDefIndex < 0 ||
                static_cast<size_t>(placement.partDefIndex) >= session.animationRuntimes.size()) continue;
            const size_t partIndex = static_cast<size_t>(placement.partDefIndex);
            rs::legacy_plugin::PartAnimationRuntime& animation = session.animationRuntimes[partIndex];
            if (!animation.HasEntries()) continue;
            const bool managed = placement.material && !placement.material->Empty();
            animation.Update(session.animationClockSeconds, resolve);
            for (const rs::legacy_plugin::AnimationApplyResult& result : animation.Results()) {
                uint32_t index = 0;
                if (placement.Resolve(result.materialId, layout.materialCount, index))
                    sink.animation(index, result, managed);
            }
        }
    }
    appliedGeneration = session.SwitchGeneration();
    if (timings) {
        timings->materials = evaluation.animationStart - evaluation.materialStart;
        timings->animations = ProfileClock::now() - evaluation.animationStart;
    }
    return session.hasTimedAnimation;
}

SceneMaterialOverrides ResolveSceneMaterialOverrides(
    PluginSession& session, const SessionMaterialLayout& layout, const std::vector<rs::render::MatData>& baseMaterialData,
    uint64_t& appliedGeneration, SceneMaterialOverrides& staticOverrides, bool force,
    SessionRuntimeTimings* timings) {
    SceneMaterialOverrides resolved;
    const std::span<const uint32_t> indices = layout.dynamicMaterialIndices;
    bool rebuild = false;
    const auto valueIndexOf = [&indices](uint32_t index) {
        return static_cast<size_t>(std::find(indices.begin(), indices.end(), index) - indices.begin());
    };
    SessionRuntimeSink sink;
    // 世代が変わらないフレームの材質の結果は、下の material が捨てる。
    sink.usesMaterialsOnlyOnChange = true;
    sink.beginMaterials = [&](bool changed) {
        rebuild = changed;
        if (!changed) return;
        staticOverrides = {};
        for (const uint32_t index : indices) {
            rs::render::InstanceMatOverride value;
            if (index < baseMaterialData.size()) value = baseMaterialData[index];
            // テクスチャ番号は出力先のプールから毎回与える。
            std::fill(std::begin(value.tex), std::end(value.tex), 0u);
            staticOverrides.values.push_back(value);
        }
    };
    sink.material = [&](uint32_t index, const rs::legacy_plugin::MaterialApplyResult& result) {
        if (!rebuild) return;
        const size_t valueIndex = valueIndexOf(index);
        if (valueIndex >= staticOverrides.values.size()) return;
        rs::render::ApplyMaterialColorToMatData(result.color, staticOverrides.values[valueIndex]);
        if (result.hasTextureOverride)
            SetTextureOverride(staticOverrides, valueIndex, !result.base.empty(), result.base,
                               result.normal, result.pbr, result.AllowsNormal(), result.AllowsOrm());
    };
    sink.beginAnimations = [&] {
        resolved = staticOverrides;
        for (size_t i = 0; i < resolved.values.size() && i < indices.size(); ++i) {
            if (indices[i] < baseMaterialData.size())
                std::memcpy(resolved.values[i].tex, baseMaterialData[indices[i]].tex,
                            sizeof(resolved.values[i].tex));
        }
    };
    sink.animation = [&](uint32_t index, const rs::legacy_plugin::AnimationApplyResult& result, bool) {
        const size_t valueIndex = valueIndexOf(index);
        if (valueIndex >= resolved.values.size()) return;
        rs::render::InstanceMatOverride& value = resolved.values[valueIndex];
        value.uvTransform0[0] = result.uv.a;
        value.uvTransform0[1] = result.uv.b;
        value.uvTransform0[2] = result.uv.c;
        value.uvTransform0[3] = result.uv.d;
        value.uvTransform1[0] = result.uv.tx;
        value.uvTransform1[1] = result.uv.ty;
        if (result.hasTexture && !result.texturePath.empty())
            SetTextureOverride(resolved, valueIndex, true, result.texturePath, "", "");
    };
    SessionRuntimeEvaluation evaluation;
    EvaluateSessionMaterial(session, layout, appliedGeneration, sink, force, evaluation, timings);
    EvaluateSessionAnimation(session, layout, appliedGeneration, sink, evaluation, timings);
    return resolved;
}

void EvaluateSessionMaterial(PluginSession& session, uint64_t appliedGeneration,
                             const SessionRuntimeSink& sink, bool force,
                             SessionRuntimeEvaluation& evaluation, SessionRuntimeTimings* timings,
                             const RowMaterialRoute* route) {
    if (route != nullptr) {
        EvaluateSessionMaterial(session, MakeRouteLayout(*route), appliedGeneration, sink, force, evaluation, timings);
        return;
    }
    const std::vector<SessionMaterialPlacement> placements = BuildSessionMaterialPlacements(session);
    EvaluateSessionMaterial(session, {placements, session.DynamicMaterialIndices(), session.plugin.assemblyMesh.materials.size()},
                            appliedGeneration, sink, force, evaluation, timings);
}

bool EvaluateSessionAnimation(PluginSession& session, uint64_t& appliedGeneration,
                              const SessionRuntimeSink& sink, const SessionRuntimeEvaluation& evaluation,
                              SessionRuntimeTimings* timings, const RowMaterialRoute* route) {
    if (route != nullptr)
        return EvaluateSessionAnimation(session, MakeRouteLayout(*route), appliedGeneration, sink, evaluation, timings);
    const std::vector<SessionMaterialPlacement> placements = BuildSessionMaterialPlacements(session);
    return EvaluateSessionAnimation(session, {placements, session.DynamicMaterialIndices(), session.plugin.assemblyMesh.materials.size()},
                                     appliedGeneration, sink, evaluation, timings);
}

SceneMaterialOverrides ResolveSceneMaterialOverrides(
    PluginSession& session, const std::vector<rs::render::MatData>& baseMaterialData,
    uint64_t& appliedGeneration, SceneMaterialOverrides& staticOverrides, bool force, SessionRuntimeTimings* timings) {
    const std::vector<SessionMaterialPlacement> placements = BuildSessionMaterialPlacements(session);
    return ResolveSceneMaterialOverrides(session,
        {placements, session.DynamicMaterialIndices(), session.plugin.assemblyMesh.materials.size()},
        baseMaterialData, appliedGeneration, staticOverrides, force, timings);
}

} // namespace rs::app
