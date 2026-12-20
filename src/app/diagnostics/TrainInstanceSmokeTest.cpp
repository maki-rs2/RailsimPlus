#include "../scene/ParsedPluginCache.h"
#include "TrainInstanceSmokeTest.h"
#include "TrainRowProfile.h"
#include "../../platform/EnvironmentVariable.h"
#include "../../plugins/load/PluginRenderDefinition.h"
#include "../plugin_session/PluginRuntimeApplier.h"
#include "../scene/SlotBatchRow.h"
#include "../scene/TrainRowDrawing.h"
#include <array>
#include <map>
#include <numeric>
#include <set>
#include <magic_enum/magic_enum.hpp>

#include <windows.h>

#include <cstring>
#include <spdlog/spdlog.h>
#include "../gpu/App.h"
#include "../camera/CameraControl.h"
#include "../plugin_session/PluginSession.h"
#include "BackBufferCapturePng.h"
namespace rs::app {
bool SetupTrainInstanceSmoke(App& app, CameraController& camera, const std::string& folder, int count) {
    app.SetTonemapPassthrough(); // 出力をバイト値で数えるため
    PluginSession session; rs::app::GetParsedPluginCache().LoadInto(session, folder);
    if (!session.plugin.ok || !session.plugin.hasAssembly || session.plugin.assemblyPlacements.empty()) return false;
    // 本番の車両と同じ、定義単位のバッチで組む(定義のバッチ・行の解決・描くサブメッシュ列・描画のまとまり)。
    const std::shared_ptr<const rs::legacy_plugin::PluginRenderDefinition> definition = session.plugin.renderDefinition;
    if (!definition) return false;
    const UINT parts = UINT(session.plugin.def.parts.size());
    const std::string contentKey = folder + "|" + session.ResolvedGeometrySignature();
    const std::vector<uint32_t>& dynamicMaterialIndices = definition->dynamicMaterialIndices;
    SlotBatchResolveStats stats;
    if (!EnsureDefinitionBatch(app, contentKey, session, *definition, stats)) return false;
    rs::render::TrainInstanceBatch* batch = app.TrainInstanceBatches().FindBatch(contentKey);
    if (!batch) return false;
    const rs::legacy_plugin::PluginRenderRow row = rs::legacy_plugin::ResolvePluginRenderRow(*definition,
        session.ActiveSwitchTriggers(), session.DayAlpha(),
        session.MaterialBakeMode() == PluginSession::BakeMode::RuntimeEvaluated, session.RuntimeTextureSwitches());
    std::vector<rs::render::SubMesh> submeshes;
    if (!BuildTrainRowSubmeshes(*definition, row, *batch, submeshes)) return false;
    const size_t sequence = batch->RegisterSubmeshSequence(submeshes);
    const CameraView view = camera.BuildView();
    for (int i = 0; i < (count < 2 ? 2 : count); ++i) {
        std::vector<rs::render::PartXform> worlds(parts, {});
        for (UINT part = 0; part < parts; ++part) {
            worlds[part].world[0] = worlds[part].world[5] = worlds[part].world[10] = worlds[part].world[15] = 1.0f;
            worlds[part].normalMat[0] = worlds[part].normalMat[5] = worlds[part].normalMat[10] = worlds[part].normalMat[15] = 1.0f;
            worlds[part].world[12] = view.target[0] + float(i) * 5.0f;
            worlds[part].world[13] = view.target[1]; worlds[part].world[14] = view.target[2];
            if (part == 0 && (i & 1) != 0) worlds[part].world[13] += 1.0f;
        }
        std::vector<rs::render::InstanceMatOverride> materialOverrides(dynamicMaterialIndices.size());
        for (rs::render::InstanceMatOverride& materialOverride : materialOverrides) {
            materialOverride.diffuse[0] = (i & 1) == 0 ? 1.0f : 0.6f;
            materialOverride.diffuse[1] = (i & 1) == 0 ? 0.6f : 1.0f;
        }
        if (!app.TrainInstanceBatches().AddInstance(contentKey, worlds, materialOverrides, uint64_t(i))) return false;
    }
    std::vector<uint32_t> instanceIndices(static_cast<size_t>(count < 2 ? 2 : count));
    std::iota(instanceIndices.begin(), instanceIndices.end(), 0u);
    const std::array<rs::render::TrainDrawGroup, 1> group = {{{instanceIndices, batch->SubmeshSequence(sequence)}}};
    if (!batch->SetDrawGroups(group)) return false;
    spdlog::info("[train-instance-smoke] parts={} instances={} view.target=({:.2f},{:.2f},{:.2f}) "
                 "view.eye=({:.2f},{:.2f},{:.2f})",
                 parts, count < 2 ? 2 : count, view.target[0], view.target[1], view.target[2],
                 view.eye[0], view.eye[1], view.eye[2]);
    return true;
}
void EvaluateTrainInstanceSmokeCapture(App& app, const std::string& capturePngPath) {
    std::vector<uint8_t> pixels; UINT width=0,height=0,pitch=0;
    if (!app.TakeCapturedBackBuffer(pixels,width,height,pitch)) { spdlog::error("[train-instance-smoke] "
                                                                                "取得に失敗しました"); PostQuitMessage(0); return; }
    // --capture-png併用時: このsmoke自身が消費するのと同じキャプチャ済みバッファを
    // PNGへも保存する(静止画の目視確認用。
    // 通常の--smoke+--capture-pngはフレーム0で即終了するため、この経路とは別扱い)。
    if (!capturePngPath.empty()) SaveBackBufferPng(capturePngPath, pixels, width, height, pitch);
    size_t nonBackground=0; for (uint8_t value : pixels) if (value > 8) ++nonBackground; const bool pass=nonBackground>500; spdlog::info("[train-instance-smoke] pixels={} result={}", nonBackground, pass ? "PASS" : "FAIL"); PostQuitMessage(0);
}
}

namespace rs::app {

bool TrainRowsEnabled() {
    static const bool kEnabled = [] {
        const char* value = rs::platform::ReadEnvironmentVariable("RS_PROFILE_TRAIN_ROWS");
        return value && std::strcmp(value, "1") == 0;
    }();
    return kEnabled;
}

namespace {

struct TrainRowMeasurements {
    struct Seen {
        uint64_t residency = 0, switches = 0;
        const rs::legacy_plugin::PluginRenderDefinition* definition = nullptr;
    };
    std::map<rs::world::Guid, Seen> seen;
    std::set<rs::world::Guid> compared, missing, stretchZy, batched, fallback;
    std::map<TrainBatchFallbackReason, std::set<rs::world::Guid>> fallbackReasons;
    struct Classification {
        bool alpha = false, alphaTest = false, shadow = true;
        std::string texture;
        bool operator==(const Classification&) const = default;
    };
    using MaterialKey = std::pair<std::string, size_t>;
    std::map<MaterialKey, Classification> classifications;
    std::set<MaterialKey> varying;
    std::set<std::shared_ptr<const rs::legacy_plugin::PluginRenderDefinition>> definitions;
    size_t rows = 0, batchedSubmissions = 0, fallbackSubmissions = 0;
    size_t frames = 0, groups = 0, maxGroups = 0, maxCars = 0, estimatedDraws = 0, maxDraws = 0;
};

TrainRowMeasurements& TrainRows() {
    static TrainRowMeasurements measurements;
    return measurements;
}

} // namespace

void RecordTrainBatchFallback(const rs::world::Guid& entity, TrainBatchFallbackReason reason) {
    if (TrainRowsEnabled()) TrainRows().fallbackReasons[reason].insert(entity);
}

void ProfileTrainRow(const rs::world::Guid& entity, uint64_t residencyGeneration,
                     PluginSession& session, bool batched) {
    if (!TrainRowsEnabled()) return;
    TrainRowMeasurements& measurements = TrainRows();
    (batched ? measurements.batched : measurements.fallback).insert(entity);
    const std::shared_ptr<const rs::legacy_plugin::PluginRenderDefinition>& definition = session.plugin.renderDefinition;
    const auto found = measurements.seen.find(entity);
    if (found != measurements.seen.end() && found->second.residency == residencyGeneration &&
        found->second.switches == session.SwitchGeneration() && found->second.definition == definition.get()) return;
    measurements.seen[entity] = {residencyGeneration, session.SwitchGeneration(), definition.get()};
    if (!definition) { measurements.missing.insert(entity); return; }
    measurements.definitions.insert(definition);
    if (definition->hasStretchZy) { measurements.stretchZy.insert(entity); return; }
    measurements.compared.insert(entity);
    ++measurements.rows;
    const rs::legacy_plugin::PluginRenderRow row = rs::legacy_plugin::ResolvePluginRenderRow(*definition, session.ActiveSwitchTriggers(),
        session.DayAlpha(), session.MaterialBakeMode() == PluginSession::BakeMode::RuntimeEvaluated,
        session.RuntimeTextureSwitches());
    const auto classify = [&](const rs::legacy_plugin::PluginRenderRow::Part& part, size_t i,
                              const rs::render::Material& effective, const std::string& texture) {
        const TrainRowMeasurements::MaterialKey key{definition->sourceKey, part.materialFirst + i};
        const TrainRowMeasurements::Classification value{
            effective.diffuse[3] < 1, effective.forceAlphaTest, effective.castShadow, texture};
        const auto [entry, inserted] = measurements.classifications.emplace(key, value);
        if (!inserted && entry->second != value) measurements.varying.insert(key);
    };
    // 分類は、行の材質から取る。
    for (const rs::legacy_plugin::PluginRenderRow::Part& part : row.parts)
        for (size_t i = 0; i < part.materials.size(); ++i) classify(part, i, part.materials[i], part.materials[i].texturePath);
}

void RecordTrainRowFrame(size_t batchedCount, size_t fallbackCount, size_t drawGroups, size_t estimatedDraws) {
    if (!TrainRowsEnabled()) return;
    TrainRows().batchedSubmissions += batchedCount;
    TrainRows().fallbackSubmissions += fallbackCount;
    ++TrainRows().frames;
    TrainRows().groups += drawGroups;
    TrainRows().maxGroups = std::max(TrainRows().maxGroups, drawGroups);
    TrainRows().maxCars = std::max(TrainRows().maxCars, batchedCount);
    TrainRows().estimatedDraws += estimatedDraws;
    TrainRows().maxDraws = std::max(TrainRows().maxDraws, estimatedDraws);
}

void WriteTrainRowProfile() {
    if (!TrainRowsEnabled()) return;
    const TrainRowMeasurements& measurements = TrainRows();
    std::string fields;
    double milliseconds = 0;
    size_t bytes = 0;
    for (const auto& definition : measurements.definitions) {
        milliseconds += definition->buildMilliseconds;
        bytes += definition->bufferBytes;
    }
    constexpr std::pair<TrainBatchFallbackReason, const char*> kReasonNames[] = {
        {TrainBatchFallbackReason::Fade, "fade"}, {TrainBatchFallbackReason::Joint, "joint"},
        {TrainBatchFallbackReason::DynamicStretchZy, "dynamicStretchZy"}, {TrainBatchFallbackReason::Empty, "empty"},
        {TrainBatchFallbackReason::Upload, "upload"},
        {TrainBatchFallbackReason::Unavailable, "unavailable"}, {TrainBatchFallbackReason::MissingDefinition, "missingDefinition"},
        {TrainBatchFallbackReason::StretchZy, "stretchZy"}, {TrainBatchFallbackReason::Highlight, "highlight"},
        {TrainBatchFallbackReason::RowTexture, "rowTexture"}};
    static_assert(std::size(kReasonNames) == magic_enum::enum_count<TrainBatchFallbackReason>());
    for (const auto& [reason, name] : kReasonNames) {
        const auto entry = measurements.fallbackReasons.find(reason);
        const size_t count = entry == measurements.fallbackReasons.end() ? 0 : entry->second.size();
        fields += " " + std::string(name) + "=" + std::to_string(count);
    }
    const double frames = static_cast<double>(std::max(size_t{1}, measurements.frames));
    spdlog::info("[profile_train_rows] 照合結果: cars={} rows={} excludedStretchZy={} excludedMissingDefinition={}{} varyingMaterials={} definitions={} buildMs={:.3f} bufferBytes={} batchedCars={} fallbackCars={} batchedSubmissions={} fallbackSubmissions={} batchedCarsAvg={:.3f} batchedCarsMax={} groupsAvg={:.3f} groupsMax={} estimatedDrawsAvg={:.3f} estimatedDrawsMax={}",
        measurements.compared.size(), measurements.rows, measurements.stretchZy.size(), measurements.missing.size(),
        fields, measurements.varying.size(), measurements.definitions.size(), milliseconds,
        bytes, measurements.batched.size(), measurements.fallback.size(), measurements.batchedSubmissions,
        measurements.fallbackSubmissions, static_cast<double>(measurements.batchedSubmissions) / frames,
        measurements.maxCars, static_cast<double>(measurements.groups) / frames, measurements.maxGroups,
        static_cast<double>(measurements.estimatedDraws) / frames, measurements.maxDraws);
}

} // namespace rs::app
