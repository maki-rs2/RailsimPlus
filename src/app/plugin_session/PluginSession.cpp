//
// PluginSession.cpp - PluginSession の読込・ランタイム構築・スイッチ解決
//
#include "PluginSession.h"


#include <algorithm>
#include <array>
#include <cmath>
#include <climits>
#include <iterator>
#include <numbers>
#include <regex>
#include <utility>

#include "../../platform/text/Encoding.h"
#include "../gpu/App.h"
#include "SharedStateAxes.h"
#include "../../plugins/load/runtime/StretchZyRuntime.h"

namespace rs::app {

bool PluginSession::HasDynamicStretchZy() const {
    if (plugin.stretchZyParts.empty()) return false;
    return movablePartCount > 0 || plugin.def.header.type == rs::legacy_pi::PluginType::Train ||
        std::any_of(plugin.def.parts.begin(), plugin.def.parts.end(),
                    [](const rs::legacy_pi::ModelPart& part) { return part.isZyPart; });
}

const rs::render::Mesh& PluginSession::SceneUploadMesh() {
    if (!HasDynamicStretchZy()) return plugin.assemblyMesh;
    if (!sceneUploadMesh_) {
        const rs::legacy_plugin::StretchZyVertexRange range =
            rs::legacy_plugin::FindStretchZyTailRange(plugin);
        if (range.count == 0) return plugin.assemblyMesh;
        // 全体の連続性はアップロード時だけ検査する。毎フレームは末尾しか読まない。
        for (size_t i = 0; i < range.first; ++i) {
            if (rs::legacy_plugin::FindStretchZyPartIndex(plugin, plugin.assemblyMesh.vertices[i].partIndex) >= 0)
                return plugin.assemblyMesh;
        }
        sceneUploadMesh_ = plugin.assemblyMesh;
        sceneUploadMesh_->dynamicVertexFirst = static_cast<uint32_t>(range.first);
        sceneUploadMesh_->dynamicVertexCount = static_cast<uint32_t>(range.count);
    }
    // 材質の焼き込みはジオメトリを作り直さずに変わる。
    sceneUploadMesh_->materials = plugin.assemblyMesh.materials;
    sceneUploadMesh_->sortAlpha = plugin.assemblyMesh.sortAlpha;
    return *sceneUploadMesh_;
}

void PluginSession::LoadFromParsed(const rs::legacy_plugin::LoadedPlugin& parsed, const std::string& folderUtf8) {
    plugin = parsed;
    loadedFolderUtf8 = folderUtf8;
    BuildRuntimes();
    switches_.CollectSwitchTables(plugin.def);
    switches_.CollectCamDistBands(plugin.def);
}

void PluginSession::BuildRuntimes() {
    materialBakeMode_ = BakeMode::Full;
    runtimeTextureSwitches_ = {};
    // 材質の控えは読み込んだプラグインのもの。別のプラグインを読み直したとき、前のプラグインの材質へ戻さない。
    pristineAssemblyMaterials_.clear();
    hasPristineAssemblyMaterials_ = false;
    sceneUploadMesh_.reset();
    switchEvaluator_ = {};
    // 可動部ランタイムを各パーツ分ビルド
    moverRuntimes.clear();
    moverRuntimes.resize(plugin.def.parts.size());
    movablePartCount = 0;
    movableGroupCount = 0;
    hasTimeDrivenMovers = false;
    for (size_t i = 0; i < plugin.def.parts.size(); ++i) {
        moverRuntimes[i].Build(plugin.def.parts[i]);
        if (moverRuntimes[i].GroupCount() > 0) {
            ++movablePartCount;
            movableGroupCount += moverRuntimes[i].GroupCount();
            if (moverRuntimes[i].HasTimeDrivenItems()) hasTimeDrivenMovers = true;
        }
    }

    hasUnresolvedJointPart = std::any_of(plugin.def.parts.begin(), plugin.def.parts.end(),
        [](const rs::legacy_pi::ModelPart& part) { return part.hasUnresolvedJointRef; });
    referencesCameraFrame = rs::legacy_pi::DefinitionReferencesJointFrame(plugin.def, "_CAMERA");
    referencesLightFrame = rs::legacy_pi::DefinitionReferencesJointFrame(plugin.def, "_LIGHT");
    referencesViewFrame = referencesCameraFrame || referencesLightFrame;
    requiresDynamicPartWorlds = movablePartCount > 0 || referencesViewFrame;

    // ChangeTexture/ChangeMaterial ランタイムを各パーツ分ビルドする(テクスチャの
    // GPU 事前ロードは表示メッシュの UploadMeshToGpu が MeshPipeline::Reset() で
    // テクスチャスロットを初期化した"後"でないと上書きされてしまうため、ここでは
    // ランタイム構築のみで、GPU ロードは呼び出し側が行う)。
    soundEffectAttachments.clear();
    rs::app::BuildSoundEffectAttachments(plugin.def, loadedFolderUtf8, soundEffectAttachments);
    soundEffectStates.assign(soundEffectAttachments.size(), rs::app::SoundEffectRuntimeState{});
    headlightAttachments.clear();
    rs::app::BuildHeadlightAttachments(plugin.def, loadedFolderUtf8, headlightAttachments);
    headlightStates.assign(headlightAttachments.size(), rs::app::HeadlightRuntimeState{});
    particleAttachments.clear();
    rs::app::BuildParticleAttachments(plugin.def, loadedFolderUtf8, particleAttachments);
    particleStates.assign(particleAttachments.size(), rs::app::ParticleRuntimeState{});

    materialRuntimes.clear();
    materialRuntimes.resize(plugin.def.parts.size());
    for (const auto& model : plugin.models) {
        if (model.partDefIndex < 0 || (size_t)model.partDefIndex >= plugin.def.parts.size())
            continue;
        const rs::legacy_pi::ModelPart& part = plugin.def.parts[model.partDefIndex];
        std::vector<std::array<std::string, 3>> resolved;
        resolved.reserve(model.resolvedChangeTextures.size());
        for (const auto& rc : model.resolvedChangeTextures)
            resolved.push_back({rc.base, rc.normal, rc.pbr});
        materialRuntimes[model.partDefIndex].Build(part, model.baseMaterials, resolved);
    }

    // SetAnimation(UV型アニメ)ランタイムを各パーツ分ビルドする。
    // plugin.resolvedAnimations(def.animationsと同じ並び)から .base だけを
    // 取り出して渡す(AnimationRuntimeはPluginLoaderへ依存させない方針)。
    animationRuntimes.clear();
    animationRuntimes.resize(plugin.def.parts.size());
    std::vector<std::vector<std::string>> resolvedAnimTex;
    resolvedAnimTex.reserve(plugin.resolvedAnimations.size());
    for (const auto& frames : plugin.resolvedAnimations) {
        std::vector<std::string> bases;
        bases.reserve(frames.size());
        for (const auto& rf : frames) bases.push_back(rf.base);
        resolvedAnimTex.push_back(std::move(bases));
    }
    // durationFrames の基準フレームレートは実際に読み込んだ定義ファイルの版で
    // 決まる(取り違えると全アニメが2倍速/半速になる)。
    const float animationFrameRateFps = rs::legacy_plugin::AnimationFrameRateFps(plugin);
    for (size_t i = 0; i < plugin.def.parts.size(); ++i)
        animationRuntimes[i].Build(plugin.def.parts[i], plugin.def.animations, resolvedAnimTex,
                                   animationFrameRateFps);

    hasTimedAnimation = false;
    hasAnimationRuntimeEntries = false;
    for (const rs::legacy_plugin::PartAnimationRuntime& runtime : animationRuntimes) {
        if (runtime.HasTimedEntries()) hasTimedAnimation = true;
        if (runtime.HasEntries()) hasAnimationRuntimeEntries = true;
    }

    dynamicMaterialIndices_ = CollectDynamicMaterialIndices(plugin, materialRuntimes, animationRuntimes);
}

void PluginSession::RefreshSwitchGeneration() {
    switches_.RefreshSwitchGeneration();
}

int32_t PluginSession::ResolveSwitch(const std::string& name) const {
    return switches_.ResolveSwitch(name);
}

SwitchEvaluationInput PluginSession::BuildSwitchEvaluationInput(
    const std::vector<int32_t>* switchOptions, std::optional<int32_t> camDist,
    std::optional<rs::world::SceneSharedSwitchValues> sharedState) const {
    return switches_.BuildEvaluationInput(plugin.def, switchOptions, camDist, sharedState);
}

void PluginSession::ApplyRoutineSwitchOverrides(const std::map<std::string, int32_t>& overrides) {
    switches_.ApplyRoutineSwitchOverrides(overrides);
}

const std::vector<int32_t>& PluginSession::CamDistBandStarts() const {
    return switches_.CamDistBandStarts();
}

bool PluginSession::CamDistQuantizationSafe() const {
    return switches_.CamDistQuantizationSafe();
}

float PluginSession::DayAlpha() const {
    return switches_.dayAlpha;
}

void PluginSession::UpdateCamDist(const float eye[3], const float* unitOrigin,
                                  float viewerFovYRadians) {
    switches_.UpdateCamDist(eye, unitOrigin, viewerFovYRadians);
}

bool PluginSession::ReferencesCamDist() const {
    return switches_.ReferencesCamDist();
}

void PluginSession::UpdateTimeSwitches(const rs::world::GameClock& clock,
                                       const rs::world::SolarState& sun, double latitudeDeg,
                                       double nightThresholdSin, bool shadowEnabled, bool envMapEnabled,
                                       bool writeCalendar) {
    switches_.UpdateTimeSwitches(clock, sun, latitudeDeg, nightThresholdSin, shadowEnabled, envMapEnabled,
                                 writeCalendar);
}

void PluginSession::ApplyTimeSwitches(const TimeSwitchFrame& frame, bool writeCalendar) {
    switches_.ApplyTimeSwitches(frame, writeCalendar);
}

void PluginSession::UpdateTrainSwitches(double velocityKmh, double accelMhPerS, bool front,
                                        bool connectFront, bool connectRear, int serial) {
    switches_.UpdateTrainSwitches(velocityKmh, accelMhPerS, front, connectFront, connectRear, serial);
}

bool PluginSession::UpdateStationSwitches(int32_t approach1, int32_t approach2,
                                          int32_t stopping) {
    return switches_.UpdateStationSwitches(approach1, approach2, stopping);
}
SwitchEvaluationInput PluginSession::ApplySwitchOptions(
    const std::vector<int32_t>& switchOptions, std::optional<int32_t> camDistBand,
    std::optional<rs::world::SceneSharedSwitchValues> sharedState) {
    const SwitchEvaluationInput input = BuildSwitchEvaluationInput(&switchOptions, camDistBand, sharedState);
    ApplySwitchEvaluation(input);
    return input;
}

void PluginSession::ApplySwitchEvaluation(const SwitchEvaluationInput& input) {
    UserSwitches() = input.userSwitches;
    SystemSwitches() = input.systemSwitches;
    RoutineSwitchOverrides() = input.routineSwitchOverrides;
    RefreshSwitchGeneration();
}

void PluginSession::BakeSwitchMaterials(const SwitchEvaluationInput& input, BakeMode mode,
                                      const rs::legacy_plugin::RuntimeTextureSwitches& runtimeTextureSwitches) {
    materialBakeMode_ = mode;
    runtimeTextureSwitches_ = runtimeTextureSwitches;
    const rs::legacy_pi::ActiveTriggers resolve = rs::legacy_pi::Evaluate(*plugin.def.switchProgram, input.Resolver());

    // ChangeModel(ジオメトリ差替)を先に解決する。assemblyMesh/assemblyPlacements/
    // materialRuntimesがここで作り直される(PluginModelVariant.cpp RebuildAssembly)。
    const bool assemblyRebuilt = UpdateDynamicModels(resolve);

    // 以下のテクスチャ/色上書きループは r.hasTextureOverride が立っている場合しか
    // 書かないため、セッションを使い回して2回目以降BakeSwitchMaterialsを
    // 呼ぶと、assemblyRebuilt==falseのとき前回のスイッチ組み合わせで焼き込んだ
    // 上書きがmaterialsに残留する(=別のスイッチ値の見た目が漏れる無言の不正)。
    // これを防ぐため、上書きループへ入る前にassemblyMesh.materialsを「素の状態
    // (ChangeModel直後、まだ何も上書きしていない状態)」へ揃えてから進む。
    if (assemblyRebuilt) {
        // RebuildAssembly()でmaterialsが作り直された直後=既に素の状態。
        pristineAssemblyMaterials_ = plugin.assemblyMesh.materials;
        hasPristineAssemblyMaterials_ = true;
    } else if (!hasPristineAssemblyMaterials_) {
        // 読込直後の初回bake。RebuildAssemblyがまだ一度も走っていなければ
        // materialsは.xそのままの素の状態なので、これをスナップショットする。
        pristineAssemblyMaterials_ = plugin.assemblyMesh.materials;
        hasPristineAssemblyMaterials_ = true;
    } else if (pristineAssemblyMaterials_.size() == plugin.assemblyMesh.materials.size()) {
        // 前回焼き込んだ上書きを消し、素の状態へ戻してからこの回の上書きを行う。
        plugin.assemblyMesh.materials = pristineAssemblyMaterials_;
    } else {
        // サイズが食い違う(想定外)場合は復元できないため、現状を新たな
        // スナップショットとして扱う(安全側: 復元不能な状態で誤った値を
        // 掴ませるよりは、以後の整合性を優先する)。
        pristineAssemblyMaterials_ = plugin.assemblyMesh.materials;
    }

    // 描く順は素の材質のアルファで決める。焼き込みでアルファが変わっても並べ替えない。
    plugin.assemblyMesh.sortAlpha.clear();
    for (const rs::render::Material& material : pristineAssemblyMaterials_)
        plugin.assemblyMesh.sortAlpha.push_back(material.diffuse[3]);

    ResolveAssemblyMaterials(resolve, plugin.assemblyMesh.materials);
}

void PluginSession::ResolveAssemblyMaterials(const rs::legacy_pi::ActiveTriggers& active,
                                             std::span<rs::render::Material> materials) const {
    for (size_t i = 0; i < plugin.assemblyPlacements.size(); ++i) {
        const rs::legacy_plugin::LoadedPlugin::PartPlacement& placement = plugin.assemblyPlacements[i];
        if (placement.partDefIndex < 0) continue;
        const size_t partIndex = static_cast<size_t>(placement.partDefIndex);
        if (partIndex >= materialRuntimes.size() || partIndex >= animationRuntimes.size()) continue;
        const size_t end = i + 1 < plugin.assemblyPlacements.size()
            ? plugin.assemblyPlacements[i + 1].matBase : materials.size();
        if (placement.matBase > end || end > materials.size()) continue;
        rs::legacy_plugin::ResolvePartMaterials(materialRuntimes[partIndex], animationRuntimes[partIndex],
            active, DayAlpha(), materialBakeMode_ == BakeMode::RuntimeEvaluated, runtimeTextureSwitches_,
            materials.subspan(placement.matBase, end - placement.matBase));
    }
}

const rs::legacy_pi::ActiveTriggers& PluginSession::ActiveSwitchTriggers() const {
    return switchEvaluator_.Evaluate(plugin.def.switchProgram, SwitchGeneration(),
        [this](const std::string& name) { return ResolveSwitch(name); });
}

bool PluginSession::UpdateDynamicModels(const rs::legacy_pi::ActiveTriggers& resolve) {

    bool changed = false;
    for (size_t i = 0; i < plugin.def.parts.size(); ++i) {
        const rs::legacy_pi::ModelPart& part = plugin.def.parts[i];
        if (part.changeModels.empty()) continue;

        rs::legacy_pi::ChangeModelResolveResult r =
            rs::legacy_pi::ResolveChangeModel(part, resolve);
        if (!rs::legacy_plugin::SetModelVariantWithoutRebuild(plugin, static_cast<int>(i), r.variantIndex))
            continue;
        changed = true;

        // ジオメトリ差し替えで baseMaterials が変わったため、対応する
        // MaterialRuntime を新しい baseMaterials で作り直す(BuildRuntimes()の
        // materialRuntimes構築と同じ引数組み立て)。
        for (const auto& model : plugin.models) {
            if (model.partDefIndex != static_cast<int>(i)) continue;
            std::vector<std::array<std::string, 3>> resolved;
            resolved.reserve(model.resolvedChangeTextures.size());
            for (const auto& rc : model.resolvedChangeTextures)
                resolved.push_back({rc.base, rc.normal, rc.pbr});
            materialRuntimes[i].Rebase(part, model.baseMaterials, resolved);
            break;
        }
    }
    if (changed) {
        // 発光面のまとまりは画像の読込で重いので、切り替えたフレームでは待たない(焼き込みは使うときに待つ)。
        rs::legacy_plugin::RebuildAssembly(plugin, rs::legacy_plugin::EmissiveBuildTiming::Background);
        sceneUploadMesh_.reset();
        dynamicMaterialIndices_ = CollectDynamicMaterialIndices(plugin, materialRuntimes, animationRuntimes);
    }
    return changed;
}

} // namespace rs::app
