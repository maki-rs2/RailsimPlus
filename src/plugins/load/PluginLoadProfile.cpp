//
// PluginLoadProfile.cpp - LoadPluginFolder() の計測スキャフォールド
// (LoadProfile::RecordVariant / LogLoadProfile)。環境変数 RS_PROFILE_LOAD
// 指定時のみログを出す計測専用コード。本体ロジックは PluginLoader.cpp /
// PluginPartModels.cpp を参照。
//
#include "PluginLoadInternal.h"
#include "CandidateLayout.h"
#include "../schema/SwitchProgram.h"

#include "../../platform/EnvironmentVariable.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <unordered_map>
#include <utility>

#include "../../render/pipeline/MeshPipelineTypes.h"
#include "../../render/resource/ModelManager.h"
#include "../schema/PartCustomizerSchema.h"
#include "../schema/PluginTriggers.h"
#include "../schema/SystemSwitchAxes.h"

namespace rs::legacy_plugin {
namespace {

std::vector<std::vector<int32_t>> LayoutComparisonValues(const rs::legacy_pi::SwitchProgram& program) {
    // 読込計測の仕事量を制限しつつ、単独のCaseと複数スイッチの組み合わせを含める。
    constexpr size_t kMaxSamples = 128;
    constexpr size_t kRandomSamples = 32;
    constexpr uint32_t kRandomSeed = 0x534c4159;
    std::vector<std::set<int32_t>> declared(program.switchNames.size());
    for (const rs::legacy_pi::SwitchProgram::Branch& branch : program.branches) {
        if (branch.switchIndex < 0) continue;
        std::set<int32_t>& values = declared[static_cast<size_t>(branch.switchIndex)];
        for (const auto& [value, children] : branch.cases) {
            (void)children;
            values.insert(value);
        }
        for (const rs::legacy_pi::SwitchProgram::DefaultEdge& edge : branch.defaults)
            values.insert(edge.declaredValues.begin(), edge.declaredValues.end());
    }
    const std::vector<int32_t> zeros(declared.size(), 0);
    std::vector<std::vector<int32_t>> samples{zeros};
    for (size_t i = 0; i < declared.size(); ++i) {
        for (const int32_t value : declared[i]) {
            if (samples.size() == kMaxSamples) return samples;
            std::vector<int32_t> sample = zeros;
            sample[i] = value;
            samples.push_back(std::move(sample));
        }
    }
    std::mt19937 random(kRandomSeed);
    for (size_t n = 0; n < kRandomSamples && samples.size() < kMaxSamples; ++n) {
        std::vector<int32_t> sample = zeros;
        for (size_t i = 0; i < declared.size(); ++i) {
            if (declared[i].empty()) continue;
            const size_t choice = static_cast<size_t>(random()) % declared[i].size();
            sample[i] = *std::next(declared[i].begin(), static_cast<std::ptrdiff_t>(choice));
        }
        samples.push_back(std::move(sample));
    }
    return samples;
}

bool EqualLayoutPart(const rs::render::Mesh& all, const CandidateLayoutRow& row,
                     const rs::render::Mesh& expected, const CandidateLayoutRow& ref) {
    if (row.ok != ref.ok || row.vertices.count != ref.vertices.count ||
        row.indices.count != ref.indices.count || row.materials.count != ref.materials.count ||
        row.submeshes.count != ref.submeshes.count) return false;
    for (size_t i = 0; i < row.vertices.count; ++i) {
        const rs::render::MeshVertex& a = all.vertices[row.vertices.first + i];
        const rs::render::MeshVertex& b = expected.vertices[ref.vertices.first + i];
        if (!std::equal(std::begin(a.pos), std::end(a.pos), std::begin(b.pos)) ||
            !std::equal(std::begin(a.normal), std::end(a.normal), std::begin(b.normal)) ||
            !std::equal(std::begin(a.uv), std::end(a.uv), std::begin(b.uv)) ||
            !std::equal(std::begin(a.color), std::end(a.color), std::begin(b.color))) return false;
    }
    for (size_t i = 0; i < row.indices.count; ++i)
        if (all.indices[row.indices.first + i] - row.vertices.first !=
            expected.indices[ref.indices.first + i] - ref.vertices.first) return false;
    for (size_t i = 0; i < row.materials.count; ++i)
        if (all.materials[row.materials.first + i] != expected.materials[ref.materials.first + i]) return false;
    for (size_t i = 0; i < row.submeshes.count; ++i) {
        const rs::render::SubMesh& a = all.submeshes[row.submeshes.first + i];
        const rs::render::SubMesh& b = expected.submeshes[ref.submeshes.first + i];
        if (a.indexCount != b.indexCount || a.indexOffset - row.indices.first != b.indexOffset - ref.indices.first ||
            a.materialIndex - row.materials.first != b.materialIndex - ref.materials.first) return false;
    }
    return true;
}

} // namespace

CandidateLayoutChecks CheckCandidateLayout(const LoadedPlugin& plugin) {
    CandidateLayoutChecks result;
    if (!plugin.candidateLayout || !plugin.def.switchProgram) return result;
    const CandidateLayout& layout = *plugin.candidateLayout;
    const rs::render::Mesh all = BuildCandidateMesh(plugin, layout);
    for (const std::vector<int32_t>& values : LayoutComparisonValues(*plugin.def.switchProgram)) {
        const rs::legacy_pi::ActiveTriggers active = rs::legacy_pi::Evaluate(*plugin.def.switchProgram, values);
        LoadedPlugin expected = plugin;
        std::vector<int> selected(plugin.def.parts.size(), -1);
        for (size_t i = 0; i < plugin.def.parts.size(); ++i) {
            const rs::legacy_pi::ModelPart& part = plugin.def.parts[i];
            if (part.changeModels.empty()) continue;
            selected[i] = rs::legacy_pi::ResolveChangeModel(part, active).variantIndex;
            SetModelVariantWithoutRebuild(expected, static_cast<int>(i), selected[i]);
        }
        RebuildAssembly(expected);
        std::vector<CandidateLayoutRow> expectedRows(plugin.def.parts.size());
        std::vector<int> expectedOrder, layoutOrder;
        size_t vertexFirst = 0, indexFirst = 0, materialFirst = 0, submeshFirst = 0;
        for (const LoadedModel& model : expected.models) {
            if (!model.meshOk || model.partDefIndex < 0 ||
                static_cast<size_t>(model.partDefIndex) >= expectedRows.size()) continue;
            CandidateLayoutRow& ref = expectedRows[static_cast<size_t>(model.partDefIndex)];
            ref.ok = true;
            ref.vertices = {vertexFirst, model.mesh.vertices.size()};
            ref.materials = {materialFirst, model.mesh.materials.size()};
            ref.submeshes = {submeshFirst, model.mesh.submeshes.size()};
            ref.indices.first = indexFirst;
            for (const rs::render::SubMesh& submesh : model.mesh.submeshes) ref.indices.count += submesh.indexCount;
            vertexFirst += ref.vertices.count;
            indexFirst += ref.indices.count;
            materialFirst += ref.materials.count;
            submeshFirst += ref.submeshes.count;
            expectedOrder.push_back(model.partDefIndex);
        }
        for (const CandidateLayoutRow& row : layout.rows) {
            const size_t partIndex = static_cast<size_t>(row.partDefIndex);
            if (row.variantIndex != selected[partIndex]) continue;
            ++result.checks;
            if (!EqualLayoutPart(all, row, expected.assemblyMesh, expectedRows[partIndex])) ++result.mismatches;
            if (row.ok) layoutOrder.push_back(row.partDefIndex);
        }
        result.orderDiffers = result.orderDiffers || layoutOrder != expectedOrder;
    }
    return result;
}

void LoadProfile::RecordVariant(const rs::legacy_pi::ModelPart& part,
                                const PartDynamicModel& dyn) {
    variantCount += static_cast<int>(part.changeModels.size()) + 1;
    variantPaths.insert(part.baseModelFile);
    std::set<std::string> perPart;
    perPart.insert(part.baseModelFile);
    for (const auto& cm : part.changeModels) {
        variantPaths.insert(cm.modelFile);
        perPart.insert(cm.modelFile);
    }
    variantDedupable +=
        static_cast<int>(part.changeModels.size()) + 1 - static_cast<int>(perPart.size());

    // [profile] 全候補常駐時の上限見積り用。パスごと(重複排除済み)に
    // 頂点数/インデックス数を記録する。
    auto recordVariantStats = [&](const std::string& path, const ModelVariant& v) {
        if (path.empty() || !v.ok) return;
        if (variantPathStats.find(path) != variantPathStats.end()) return;
        variantPathStats[path] = {v.mesh.vertices.size(),
                                  v.mesh.indices.size()};
        for (const rs::render::Material& m : v.mesh.materials) {
            if (!m.texturePath.empty())
                variantTextureTriples.insert({m.texturePath, m.normalPath, m.ormPath});
        }
        for (const LoadedModel::ResolvedChangeTexture& rc : v.resolvedChangeTextures) {
            if (!rc.base.empty()) variantTextureTriples.insert({rc.base, rc.normal, rc.pbr});
        }
    };
    if (!dyn.variants) return;
    recordVariantStats(part.baseModelFile, dyn.variants->baseVariant);
    for (size_t ci = 0; ci < part.changeModels.size(); ++ci)
        recordVariantStats(part.changeModels[ci].modelFile, dyn.variants->changeModelVariants[ci]);
}

// [profile] フェーズ別内訳を出力(計測専用。環境変数 RS_PROFILE_LOAD 指定時のみ)。
void LogLoadProfile(LoadedPlugin& lp, const LoadProfile& prof, double totalMs) {
    if (rs::platform::LoadProfileEnabled()) {
        const double accounted = prof.parseMs + prof.assimpMs + prof.pbrMs + prof.variantMs +
                                 prof.animPathMs + prof.assemblyMs + prof.appendMs;

        // [profile] 実使用中のassemblyMeshと、ChangeModel全候補を重複排除して
        // 合計した場合(=全候補を常駐させたときの上限見積り)の頂点/インデックス数。
        std::size_t supersetVerts = 0;
        std::size_t supersetIdx = 0;
        for (const auto& kv : prof.variantPathStats) {
            supersetVerts += kv.second.first;
            supersetIdx += kv.second.second;
        }
        const std::size_t assemblyVerts = lp.assemblyMesh.vertices.size();
        const std::size_t assemblyIdx = lp.assemblyMesh.indices.size();
        const double ratio = assemblyVerts > 0
                                  ? static_cast<double>(supersetVerts) / static_cast<double>(assemblyVerts)
                                  : 0.0;

        // 全候補のテクスチャ枠(TextureSlotCost)と、今の組み立て済みメッシュの枠。
        std::set<std::tuple<std::string, std::string, std::string>> nowTriples;
        for (const rs::render::Material& m : lp.assemblyMesh.materials) {
            if (!m.texturePath.empty()) nowTriples.insert({m.texturePath, m.normalPath, m.ormPath});
        }
        std::set<std::tuple<std::string, std::string, std::string>> allTriples = nowTriples;
        allTriples.insert(prof.variantTextureTriples.begin(), prof.variantTextureTriples.end());
        const auto slotsOf = [](const std::set<std::tuple<std::string, std::string, std::string>>& triples) {
            std::size_t slots = 0;
            for (const auto& t : triples) slots += rs::render::TextureSlotCost(std::get<1>(t), std::get<2>(t));
            return slots;
        };

        char buf[720];
        std::snprintf(buf, sizeof(buf),
                      "[profile] total=%.1fms parse=%.1fms assimp=%.1fms(x%d) "
                      "applyPbr=%.1fms variant=%.1fms(x%d,uniq=%zu,dedupable=%d"
                      ",x=%.1fms,pbr=%.1fms) animPath=%.1fms "
                      "assembly=%.1fms append=%.1fms other=%.1fms "
                      "assemblyVerts=%zu/idx=%zu supersetVerts=%zu/idx=%zu ratio=%.1fx "
                      "texTriplesNow=%zu/slots=%zu texTriplesAll=%zu/slots=%zu "
                      "triggers=%zu",
                      totalMs, prof.parseMs, prof.assimpMs, prof.assimpCount, prof.pbrMs,
                      prof.variantMs, prof.variantCount, prof.variantPaths.size(),
                      prof.variantDedupable, prof.variantXMs, prof.variantPbrMs,
                      prof.animPathMs, prof.assemblyMs, prof.appendMs, totalMs - accounted,
                      assemblyVerts, assemblyIdx, supersetVerts, supersetIdx, ratio,
                      nowTriples.size(), slotsOf(nowTriples), allTriples.size(), slotsOf(allTriples),
                      lp.def.switchProgram->triggerCount);
        lp.log.push_back(buf);

        // .xメッシュキャッシュのヒット(コピーのみ)/ミス(パース+挿入)の内訳。
        const rs::render::ModelManager::Stats st = rs::render::GetModelManager().GetStats();
        std::snprintf(buf, sizeof(buf),
                      "[profile] xcache hits=%d %.1fms misses=%d %.1fms resident=%.1fMB/%zuMB",
                      st.hits, st.hitMs, st.misses, st.missMs,
                      static_cast<double>(rs::render::GetModelManager().Bytes()) / (1024.0 * 1024.0),
                      rs::render::ModelManager::BudgetBytes() / (size_t{1024} * 1024));
        lp.log.push_back(buf);
    }
}

} // namespace rs::legacy_plugin
