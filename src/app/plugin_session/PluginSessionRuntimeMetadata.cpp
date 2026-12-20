#include "PluginSessionRuntimeMetadata.h"

#include <bit>
#include <algorithm>
#include <chrono>

#include "../../plugins/load/PluginLoader.h"
#include "../../plugins/load/PluginRenderDefinition.h"
#include "../../plugins/load/runtime/MaterialRuntime.h"
#include "../../plugins/load/runtime/AnimationRuntime.h"
#include "../../plugins/schema/PluginSchema.h"

namespace {

void AppendDynamicMaterialIndices(bool hasMaterial, bool hasAnimation,
    std::span<const rs::render::SubMesh> submeshes, size_t first, size_t end,
    std::vector<uint32_t>& indices) {
    if (!hasMaterial && !hasAnimation) return;
    for (const rs::render::SubMesh& submesh : submeshes)
        if (submesh.materialIndex >= first && submesh.materialIndex < end)
            indices.push_back(submesh.materialIndex);
}

void SortMaterialIndices(std::vector<uint32_t>& indices) {
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
}

} // namespace

namespace rs::app {

std::vector<uint32_t> CollectDynamicMaterialIndices(
    const rs::legacy_plugin::LoadedPlugin& plugin,
    const std::vector<rs::legacy_plugin::PartMaterialRuntime>& materialRuntimes,
    const std::vector<rs::legacy_plugin::PartAnimationRuntime>& animationRuntimes) {
    std::vector<uint32_t> indices;
    for (size_t placementIndex = 0; placementIndex < plugin.assemblyPlacements.size(); ++placementIndex) {
        const rs::legacy_plugin::LoadedPlugin::PartPlacement& placement =
            plugin.assemblyPlacements[placementIndex];
        if (placement.partDefIndex < 0 ||
            static_cast<size_t>(placement.partDefIndex) >= plugin.def.parts.size()) {
            continue;
        }
        const size_t partIndex = static_cast<size_t>(placement.partDefIndex);
        const bool hasMaterial = partIndex < materialRuntimes.size() &&
                                 materialRuntimes[partIndex].HasDynamicMaterialChanges();
        const bool hasAnimation = partIndex < animationRuntimes.size() &&
                                  animationRuntimes[partIndex].HasEntries();
        uint32_t materialEnd = static_cast<uint32_t>(plugin.assemblyMesh.materials.size());
        if (placementIndex + 1 < plugin.assemblyPlacements.size()) {
            materialEnd = plugin.assemblyPlacements[placementIndex + 1].matBase;
        }
        AppendDynamicMaterialIndices(hasMaterial, hasAnimation, plugin.assemblyMesh.submeshes,
                                     placement.matBase, materialEnd, indices);
    }
    SortMaterialIndices(indices);
    return indices;
}

std::string ResolveGeometrySignature(const rs::legacy_plugin::LoadedPlugin& plugin) {
    std::string key;
    for (size_t partIndex = 0; partIndex < plugin.def.parts.size(); ++partIndex) {
        const rs::legacy_pi::ModelPart& part = plugin.def.parts[partIndex];
        // ChangeModel を持つパーツは、スイッチの今の値ではなく焼き込み済みの候補を使う。
        // 今の値から作ると、スイッチ変更から再焼き込みまでの間にキーだけ先に変わり、
        // 中身(メッシュ)と食い違う。
        rs::legacy_pi::ChangeModelResolveResult result;
        result.modelScale = part.baseModelScale;
        if (partIndex < plugin.dynamicModels.size() && plugin.dynamicModels[partIndex].variants) {
            result.variantIndex = plugin.dynamicModels[partIndex].currentVariantIndex;
            result.modelScale = plugin.dynamicModels[partIndex].currentScale;
        }
        const std::string& modelFile = result.variantIndex < 0
                                           ? part.baseModelFile
                                           : part.changeModels[static_cast<size_t>(result.variantIndex)].modelFile;
        const float scale = rs::legacy_plugin::EffectiveModelScale(result.modelScale);
        key += "part=" + std::to_string(partIndex);
        key += ";variant=" + std::to_string(result.variantIndex);
        key += ";model=" + std::to_string(modelFile.size()) + ":" + modelFile;
        key += ";scaleBits=";
        key += std::to_string(std::bit_cast<uint32_t>(scale));
        key.push_back(';');
    }
    return key;
}

} // namespace rs::app

namespace rs::legacy_plugin {

std::shared_ptr<const PluginRenderDefinition> BuildPluginRenderDefinition(
    const LoadedPlugin& plugin, const std::string& sourceKey, const std::string& identityKey) {
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    std::shared_ptr<PluginRenderDefinition> definition = std::make_shared<PluginRenderDefinition>();
    definition->sourceKey = sourceKey;
    definition->identityKey = identityKey.empty() ? sourceKey : identityKey;
    definition->hasStretchZy = !plugin.stretchZyParts.empty();
    definition->layout = plugin.candidateLayout;
    if (!definition->layout)
        definition->layout = std::make_shared<const CandidateLayout>(BuildCandidateLayout(plugin));
    definition->mesh = BuildCandidateMesh(plugin, *definition->layout);
    definition->parts = plugin.def.parts;
    definition->animations.resize(plugin.def.parts.size());
    std::vector<std::vector<std::string>> animationTextures;
    for (const auto& frames : plugin.resolvedAnimations) {
        std::vector<std::string> textures;
        for (const auto& frame : frames) textures.push_back(frame.base);
        animationTextures.push_back(std::move(textures));
    }
    for (size_t i = 0; i < plugin.def.parts.size(); ++i)
        definition->animations[i].Build(plugin.def.parts[i], plugin.def.animations,
                                       animationTextures, AnimationFrameRateFps(plugin));
    for (const CandidateLayoutRow& row : definition->layout->rows) {
        const size_t partIndex = static_cast<size_t>(row.partDefIndex);
        const std::vector<rs::render::Material>* base = nullptr;
        const std::vector<LoadedModel::ResolvedChangeTexture>* paths = nullptr;
        if (partIndex < plugin.dynamicModels.size() && plugin.dynamicModels[partIndex].variants) {
            const PartModelVariants& variants = *plugin.dynamicModels[partIndex].variants;
            const ModelVariant& candidate = row.variantIndex == -1 ? variants.baseVariant
                : variants.changeModelVariants[static_cast<size_t>(row.variantIndex)];
            base = &candidate.baseMaterials;
            paths = &candidate.resolvedChangeTextures;
        } else {
            const auto model = std::find_if(plugin.models.begin(), plugin.models.end(),
                [&row](const LoadedModel& item) { return item.partDefIndex == row.partDefIndex; });
            if (model != plugin.models.end()) {
                base = &model->baseMaterials;
                paths = &model->resolvedChangeTextures;
            }
        }
        PartMaterialRuntime runtime;
        if (base && paths) {
            std::vector<std::array<std::string, 3>> resolved;
            for (const auto& path : *paths) resolved.push_back({path.base, path.normal, path.pbr});
            runtime.Build(plugin.def.parts[partIndex], *base, resolved);
        }
        // 現行の動的材質と同様に、指定を持つパーツの使用中材質を全て登録する。
        // 候補が未選択でも、その候補の結合バッファ内の番号で保持する。
        AppendDynamicMaterialIndices(runtime.HasDynamicMaterialChanges(), definition->animations[partIndex].HasEntries(),
            std::span(definition->mesh.submeshes).subspan(row.submeshes.first, row.submeshes.count),
            row.materials.first, row.materials.first + row.materials.count, definition->dynamicMaterialIndices);
        definition->materials.push_back(std::move(runtime));
    }
    std::vector<uint32_t>& indices = definition->dynamicMaterialIndices;
    SortMaterialIndices(indices);
    definition->bufferBytes = definition->layout->BufferBytes() +
        definition->mesh.submeshes.size() * sizeof(rs::render::SubMesh) +
        definition->layout->rows.size() * sizeof(CandidateLayoutRow) + indices.size() * sizeof(uint32_t);
    for (const auto& material : definition->mesh.materials)
        definition->bufferBytes += material.texturePath.size() + material.normalPath.size() +
                                   material.ormPath.size() + material.name.size();
    StartDefinitionEmissiveClusters(*definition);
    definition->buildMilliseconds = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    return definition;
}

PluginRenderRow ResolvePluginRenderRow(const PluginRenderDefinition& definition,
    const rs::legacy_pi::ActiveTriggers& active, float dayAlpha, bool runtimeEvaluated,
    const RuntimeTextureSwitches& runtimeTextureSwitches) {
    PluginRenderRow result;
    result.selectedCandidates.assign(definition.parts.size(), PluginRenderRow::kHidden);
    for (const auto& part : definition.parts)
        result.candidateIndices.push_back(rs::legacy_pi::ResolveChangeModel(part, active).variantIndex);
    for (size_t i = 0; i < definition.layout->rows.size(); ++i) {
        const CandidateLayoutRow& candidate = definition.layout->rows[i];
        const size_t partIndex = static_cast<size_t>(candidate.partDefIndex);
        if (!candidate.ok || candidate.variantIndex != result.candidateIndices[partIndex]) continue;
        result.selectedCandidates[partIndex] = candidate.variantIndex;
        PluginRenderRow::Part part;
        part.partDefIndex = candidate.partDefIndex;
        part.variantIndex = candidate.variantIndex;
        part.materialFirst = candidate.materials.first;
        part.candidateLayoutIndex = i;
        const auto first = definition.mesh.materials.begin() + candidate.materials.first;
        part.materials.assign(first, first + candidate.materials.count);
        ResolvePartMaterials(definition.materials[i], definition.animations[partIndex], active, dayAlpha,
                             runtimeEvaluated, runtimeTextureSwitches, part.materials);
        result.parts.push_back(std::move(part));
    }
    return result;
}

} // namespace rs::legacy_plugin
