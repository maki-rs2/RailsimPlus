//
// StaticDefinitionBatches.cpp
//
#include "StaticDefinitionBatches.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#include <spdlog/spdlog.h>

#include "../../platform/EnvironmentVariable.h"
#include "../../render/pipeline/MeshPipelineTypes.h"
#include "SlotDrawReason.h"
#include "TrainRowDrawing.h"

namespace rs::app {

namespace {

constexpr std::string_view kBatchKeyPrefix = "scenery-definition|";

// 定義の動的材質か。
bool IsDynamicMaterial(const rs::legacy_plugin::PluginRenderDefinition& definition, uint32_t index) {
    return std::find(definition.dynamicMaterialIndices.begin(), definition.dynamicMaterialIndices.end(), index) !=
           definition.dynamicMaterialIndices.end();
}

} // namespace

std::string StaticDefinitionBatches::BatchKey(const rs::legacy_plugin::PluginRenderDefinition& definition) {
    return SlotDefinitionBatchKey(kBatchKeyPrefix, &definition);
}

bool StaticDefinitionBatches::Register(const std::string& virtualKey, const StaticMeshVariantSet& set,
                                       size_t variantIndex) {
    if (!set.DrawsByDefinition()) return false;
    if (variantIndex >= set.VariantCount() || set.VariantEmpty(variantIndex)) return true;
    const std::shared_ptr<StaticVariantDraw>& draw = set.drawOfVariant[variantIndex];
    if (draw == nullptr || draw->partWorlds.empty()) return true;
    const auto [found, inserted] = entries_.try_emplace(virtualKey);
    if (!inserted) return true;
    Entry& entry = found->second;
    entry.batchKey = BatchKey(*set.definition);
    entry.draw = draw;
    // 前の積み直しで作った描画資源は、同じ行(同じ焼き込み結果)なら引き継ぐ。作り直すと、数フレームにわたる
    // アップロードが毎回先頭からやり直しになる。バッチの世代が違えば、使うときに作り直しとして扱う。
    if (const auto old = previous_.find(virtualKey); old != previous_.end() && old->second.draw == draw) {
        entry.resources = std::move(old->second.resources);
        if (entry.resources.generation != 0) ++stats_.rowResourcesCarried;
    }
    BatchState& state = batches_[entry.batchKey];
    state.definition = set.definition;
    state.keys.insert(virtualKey);
    state.dirty = true; // 積み直しで前の個体を消す
    return true;
}

std::string StaticDefinitionBatches::BatchKeyOf(const std::string& virtualKey) const {
    const auto found = entries_.find(virtualKey);
    return found == entries_.end() ? std::string() : found->second.batchKey;
}

void StaticDefinitionBatches::Reset() {
    previous_ = std::move(entries_);
    entries_.clear();
    batches_.clear();
    fullRebuildInProgress_ = true;
}

void StaticDefinitionBatches::FinishFullRebuild() {
    fullRebuildInProgress_ = false;
    // 作れなかったキーの記録は、Reset をまたいで残す。キーは読み直しの世代を含むので、再走査のあとの定義は
    // 別のキーとして試し直される。今の登録に無くなったキー(古い世代など)は、溜まり続けないよう捨てる。
    std::erase_if(failedBatchKeys_, [this](const std::string& key) { return !batches_.contains(key); });
}

void StaticDefinitionBatches::AddInstance(rs::render::InstanceBatchManager& batches, const std::string& virtualKey,
                                          const float world[16]) {
    const auto found = entries_.find(virtualKey);
    if (found == entries_.end()) {
        batches.AddInstance(virtualKey, world);
        return;
    }
    Instance& instance = found->second.instances.emplace_back();
    std::copy(world, world + 16, instance.world.begin());
    instance.placement = instance.world;
    Touch(found->second);
}

void StaticDefinitionBatches::ClearInstances(rs::render::InstanceBatchManager& batches,
                                             const std::unordered_set<std::string>& virtualKeys) {
    std::unordered_set<std::string> others;
    for (const std::string& key : virtualKeys) {
        const auto found = entries_.find(key);
        if (found == entries_.end()) {
            others.insert(key);
            continue;
        }
        found->second.instances.clear();
        Touch(found->second);
    }
    if (!others.empty()) batches.ClearInstances(others);
}

void StaticDefinitionBatches::ReplaceInstances(rs::render::InstanceBatchManager& batches, const std::string& virtualKey,
                                               std::span<const rs::render::OrientedInstance> instances) {
    const auto found = entries_.find(virtualKey);
    if (found == entries_.end()) {
        batches.ReplaceInstances(virtualKey, instances);
        return;
    }
    found->second.instances.clear();
    for (const rs::render::OrientedInstance& source : instances) {
        Instance& instance = found->second.instances.emplace_back();
        std::copy(source.world, source.world + 16, instance.world.begin());
        std::copy(source.placement, source.placement + 16, instance.placement.begin());
    }
    Touch(found->second);
}

bool StaticDefinitionBatches::NeedsUpload(rs::render::TrainInstanceBatchManager& batches,
                                          const std::string& batchKey) const {
    const auto found = batches_.find(batchKey);
    if (found == batches_.end() || failedBatchKeys_.contains(batchKey)) return false;
    const rs::render::TrainInstanceBatch* batch = batches.FindBatch(batchKey);
    if (batch == nullptr) return true;
    return std::any_of(found->second.keys.begin(), found->second.keys.end(), [&](const std::string& key) {
        return entries_.at(key).resources.generation != batch->Generation();
    });
}

void StaticDefinitionBatches::CollectTexturePaths(rs::render::TrainInstanceBatchManager& batches,
                                                  const std::string& batchKey, std::vector<std::string>& out) const {
    const auto found = batches_.find(batchKey);
    if (found == batches_.end() || failedBatchKeys_.contains(batchKey)) return;
    const rs::render::TrainInstanceBatch* batch = batches.FindBatch(batchKey);
    for (const std::string& key : found->second.keys) {
        const Entry& entry = entries_.at(key);
        if (batch != nullptr && entry.resources.generation == batch->Generation()) continue;
        CollectStaticRowTexturePaths(*found->second.definition, *entry.draw, out);
    }
}

bool StaticDefinitionBatches::EnsureBatch(ID3D12Device* device, DirectX::ResourceUploadBatch& upload,
                                          rs::render::TrainInstanceBatchManager& batches, const std::string& batchKey) {
    const auto found = batches_.find(batchKey);
    if (found == batches_.end()) return true;
    BatchState& state = found->second;
    const rs::legacy_plugin::PluginRenderDefinition& definition = *state.definition;
    rs::render::TrainInstanceBatch* batch = batches.FindBatch(batchKey);
    if (batch == nullptr) {
        if (failedBatchKeys_.contains(batchKey)) return false;
        // 上げるメッシュには、使う行が描く動的でない材質の画像だけを残す。ほかの画像は、使う行の資源を作るときに張る。
        rs::render::Mesh mesh = definition.mesh;
        std::set<uint32_t> keep;
        for (const std::string& key : state.keys) {
            ForEachDrawnRowMaterial(definition, entries_.at(key).draw->row, [&](uint32_t index, const rs::render::Material&) {
                if (!IsDynamicMaterial(definition, index)) keep.insert(index);
            });
        }
        for (size_t i = 0; i < mesh.materials.size(); ++i) {
            if (keep.contains(static_cast<uint32_t>(i))) continue;
            mesh.materials[i].texturePath.clear();
            mesh.materials[i].normalPath.clear();
            mesh.materials[i].ormPath.clear();
        }
        if (!batches.EnsureBatch(device, upload, batchKey, mesh, static_cast<UINT>(definition.parts.size()),
                                 definition.dynamicMaterialIndices, slotCounter_ != nullptr ? slotCounter_(definition) : rs::render::CountTextureSlots(definition.mesh.materials))) {
            failedBatchKeys_.insert(batchKey);
            spdlog::warn("[static_definition] バッチを作れませんでした(以後このキーは再試行しません): key={}", batchKey);
            return false;
        }
        batch = batches.FindBatch(batchKey);
    }
    float radius = 0.0f;
    bool built = false;
    for (const std::string& key : state.keys) {
        Entry& entry = entries_.at(key);
        radius = std::max(radius, entry.draw->boundRadius);
        if (entry.resources.generation == batch->Generation()) continue;
        built = true;
        ++stats_.rowResourcesBuilt;
        if (!BuildStaticRowResources(device, upload, *batch, definition, *entry.draw, entry.resources))
            spdlog::warn("[static_definition] 行の描画資源を作れませんでした: key={}", key);
        else if (entry.resources.failedTextures > 0)
            spdlog::warn("[static_definition] テクスチャの枠が足りない材質を画像なしで描きます: key={} 材質数={}", key,
                         entry.resources.failedTextures);
    }
    if (radius > 0.0f) batch->SetBoundRadius(radius);
    if (built) state.dirty = true; // 使えるようになった行の個体を、積み直しで描く
    return true;
}

bool StaticDefinitionBatches::Rebuild(rs::render::TrainInstanceBatch& batch, BatchState& state) {
    // 描画資源が未作成の行がある間は、前に積んだものを残す(アップロードが数フレームにわたるとき、情景が消えないように)。
    for (const std::string& key : state.keys) {
        const Entry& entry = entries_.at(key);
        if (!entry.instances.empty() && entry.resources.generation != batch.Generation()) return false;
    }
    batch.ClearInstances();
    const size_t partCount = batch.PartsPerInstance();
    std::vector<rs::render::PartXform> parts(partCount);
    std::map<size_t, std::vector<uint32_t>> instancesOfSequence;
    for (const std::string& key : state.keys) {
        const Entry& entry = entries_.at(key);
        if (entry.instances.empty()) continue;
        if (!entry.resources.ok || entry.draw->partWorlds.size() != partCount) {
            spdlog::debug("[static_definition] 描画資源が無いので積みません: key={}", key);
            continue;
        }
        const std::optional<uint32_t> row = batch.AddMaterialRow(entry.resources.values);
        if (!row) continue;
        std::vector<uint32_t>& indices = instancesOfSequence[entry.resources.submeshSequence];
        for (const Instance& instance : entry.instances) {
            rs::core::Mat4 world{};
            std::memcpy(world.m, instance.world.data(), sizeof(world.m));
            for (size_t part = 0; part < partCount; ++part)
                parts[part] = MakeCarPartTransform(rs::core::Mat4::Mul(entry.draw->partWorlds[part], world));
            const uint32_t index = static_cast<uint32_t>(batch.InstanceCount());
            if (batch.AddInstanceWithRow(parts, *row, rs::render::ContinuityKeyOfMatrix(
                    *reinterpret_cast<const float(*)[16]>(instance.placement.data()))))
                indices.push_back(index);
        }
    }
    std::vector<rs::render::TrainDrawGroup> groups;
    for (const auto& [sequence, indices] : instancesOfSequence)
        groups.push_back({indices, batch.SubmeshSequence(sequence)});
    if (!batch.SetDrawGroups(groups)) spdlog::error("[static_definition] 描画のまとまりを設定できませんでした");
    return true;
}

size_t StaticDefinitionBatches::Flush(rs::render::TrainInstanceBatchManager& batches) {
    // 全再構築の途中は登録が空か半端なので、積み直すと前の個体を消してしまう。
    if (fullRebuildInProgress_) return 0;
    const bool kProfile = rs::platform::LoadProfileEnabled();
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    size_t rebuilt = 0, instanceCount = 0;
    for (auto& [batchKey, state] : batches_) {
        if (!state.dirty) continue;
        rs::render::TrainInstanceBatch* batch = batches.FindBatch(batchKey);
        if (batch == nullptr) continue; // 作れていない。作ったあとの積み直しで描く
        if (!Rebuild(*batch, state)) continue;
        state.dirty = false;
        ++rebuilt;
        instanceCount += batch->InstanceCount();
    }
    if (kProfile && rebuilt > 0)
        spdlog::info("[switchprof] defFlush={:.2f}ms batches={} instances={}",
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                     rebuilt, instanceCount);
    return rebuilt;
}

} // namespace rs::app
