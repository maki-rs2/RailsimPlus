#include "TrainInstanceBatch.h"

#include <algorithm>
#include <cmath>

#include <spdlog/spdlog.h>

namespace rs::render {

bool TrainInstanceBatch::SetDrawGroups(std::span<const TrainDrawGroup> groups) {
    std::vector<uint32_t> indices;
    std::vector<std::vector<SubMesh>> submeshes;
    std::vector<MeshDrawGroup> draws;
    submeshes.reserve(groups.size());
    draws.reserve(groups.size());
    for (const TrainDrawGroup& group : groups) {
        if (group.instanceIndices.size() > UINT_MAX - indices.size()) return false;
        for (uint32_t index : group.instanceIndices) {
            if (index >= instanceCount_) return false;
        }
        const UINT kOffset = static_cast<UINT>(indices.size());
        indices.insert(indices.end(), group.instanceIndices.begin(), group.instanceIndices.end());
        submeshes.emplace_back(group.submeshes.begin(), group.submeshes.end());
        draws.push_back({kOffset, static_cast<UINT>(group.instanceIndices.size()), submeshes.back()});
    }
    instanceList_ = std::move(indices);
    drawGroupSubmeshes_ = std::move(submeshes);
    drawGroups_ = std::move(draws);
    for (bool& ready : partWorldReady_) ready = false;
    for (bool& dirty : partWorldDirty_) dirty = true;
    return true;
}

TextureAlphaStats TrainInstanceBatch::TextureAlphaFor(const Material& material) const {
    return pipeline_.TextureAlphaFor(material.texturePath);
}

bool TrainInstanceBatch::Init(ID3D12Device* device, const MeshPipelineSharedState& shared,
                                ID3D12DescriptorHeap* srvHeap, UINT srvSize, UINT firstTexIndex,
                                UINT maxTextures, UINT firstTransBufIndex, UINT firstPartWorldIndex,
                                UINT initialInstances) {
    device_ = device;
    static uint64_t nextGeneration = 0;
    generation_ = ++nextGeneration;
    for (bool& dirty : partWorldDirty_) dirty = true;
    return pipeline_.Init(device, shared, srvHeap, srvSize, firstTexIndex, maxTextures,
                          firstTransBufIndex, firstPartWorldIndex, firstPartWorldIndex + MeshDynamicBuffers::kPartWorldSrvCount, initialInstances,
                          GetTextureManager());
}

bool TrainInstanceBatch::UploadModel(ID3D12Device* device, DirectX::ResourceUploadBatch& upload,
                                       const std::string& contentKey, const Mesh& mesh,
                                       UINT partsPerInstance) {
    if (partsPerInstance == 0) {
        spdlog::warn("[train_instance_batch] partsPerInstanceが0のため、UploadModelを中止しました: key={}",
                    contentKey);
        return false;
    }
    partsPerInstance_ = partsPerInstance;
    float maxDistSq = 0.0f;
    for (const MeshVertex& vertex : mesh.vertices) {
        const float distSq = vertex.pos[0] * vertex.pos[0] + vertex.pos[1] * vertex.pos[1] +
                             vertex.pos[2] * vertex.pos[2];
        maxDistSq = std::max(maxDistSq, distSq);
    }
    boundRadius_ = std::sqrt(maxDistSq);
    return pipeline_.UploadMesh(device, upload, mesh, keepAlive_, contentKey);
}

void TrainInstanceBatch::ConfigureDynamicMaterialSlots(
    const std::vector<uint32_t>& dynamicMaterialIndices) {
    dynamicMaterialSlotCount_ = static_cast<UINT>(dynamicMaterialIndices.size());
    pipeline_.ConfigureDynamicMaterialSlots(dynamicMaterialIndices);
    // 動的材質の数が変わると表の1行の幅が変わるので、両方の枠を書き直す。
    for (bool& dirty : partWorldDirty_) dirty = true;
}

bool TrainInstanceBatch::ApplyPreloadedTextureOverride(
    const std::string& basePath, const std::string& normalPath, const std::string& pbrPath,
    InstanceMatOverride& materialOverride) const {
    PreloadedTexInfo info;
    if (!pipeline_.FindPreloadedSlot(basePath, normalPath, pbrPath, info)) return false;
    pipeline_.ApplyInstanceMaterialTexture(materialOverride, true, info);
    return true;
}

bool TrainInstanceBatch::PreloadTextureOverride(
    ID3D12Device* device, DirectX::ResourceUploadBatch& upload,
    const std::string& basePath, const std::string& normalPath, const std::string& pbrPath,
    InstanceMatOverride& materialOverride) {
    PreloadedTexInfo info;
    if (!pipeline_.PreloadTexture(device, upload, basePath, normalPath, pbrPath, info)) return false;
    pipeline_.ApplyInstanceMaterialTexture(materialOverride, true, info);
    return true;
}

bool TrainInstanceBatch::BindMaterialTexture(ID3D12Device* device, DirectX::ResourceUploadBatch& upload,
                                             uint32_t materialIndex, const std::string& basePath,
                                             const std::string& normalPath, const std::string& pbrPath) {
    PreloadedTexInfo info;
    if (!pipeline_.PreloadTexture(device, upload, basePath, normalPath, pbrPath, info)) return false;
    pipeline_.UpdateMaterialTexture(materialIndex, true, info.texSlotOffset, info.hasNormal, info.hasOrm);
    return true;
}

bool TrainInstanceBatch::TextureUnavailable(const std::string& basePath, const std::string& normalPath,
                                            const std::string& pbrPath) const {
    return pipeline_.TexKnownFailed(basePath) ||
           pipeline_.TexBudgetExhausted(basePath, normalPath, pbrPath);
}

std::optional<uint32_t> TrainInstanceBatch::AddMaterialRow(std::span<const InstanceMatOverride> overrides) {
    if (overrides.size() != dynamicMaterialSlotCount_) {
        spdlog::warn("[train_instance_batch] 材質上書きの数が合いません: 期待={} 実際={}",
                     dynamicMaterialSlotCount_, overrides.size());
        return std::nullopt;
    }
    if (dynamicMaterialSlotCount_ == 0) return 0u;
    if (rowCount_ >= UINT32_MAX) return std::nullopt;
    materialRows_.insert(materialRows_.end(), overrides.begin(), overrides.end());
    for (bool& dirty : partWorldDirty_) dirty = true;
    return static_cast<uint32_t>(rowCount_++);
}

bool TrainInstanceBatch::AddInstanceWithRow(const std::vector<PartXform>& partWorlds, uint32_t row,
                                            uint64_t instanceKey) {
    if (partWorlds.size() != partsPerInstance_) {
        spdlog::warn("[train_instance_batch] パーツ数が合いません: 期待={} 実際={}", partsPerInstance_, partWorlds.size());
        return false;
    }
    if (dynamicMaterialSlotCount_ != 0) {
        if (row >= rowCount_) {
            spdlog::warn("[train_instance_batch] 行番号が範囲外です: row={} rows={}", row, rowCount_);
            return false;
        }
        instanceRows_.push_back(row);
    }
    instances_.insert(instances_.end(), partWorlds.begin(), partWorlds.end());
    ++instanceCount_;
    instanceFingerprint_ = CombineContinuityKey(instanceFingerprint_, instanceKey);
    for (bool& dirty : partWorldDirty_) dirty = true;
    return true;
}

bool TrainInstanceBatch::AddInstance(
    const std::vector<PartXform>& partWorlds,
    std::span<const InstanceMatOverride> materialOverrides, uint64_t instanceKey) {
    if (partWorlds.size() != partsPerInstance_) {
        spdlog::warn("[train_instance_batch] パーツ数が合いません: 期待={} 実際={}", partsPerInstance_, partWorlds.size());
        return false;
    }
    const std::optional<uint32_t> row = AddMaterialRow(materialOverrides);
    return row && AddInstanceWithRow(partWorlds, *row, instanceKey);
}

void TrainInstanceBatch::ClearInstances() {
    instances_.clear();
    materialRows_.clear();
    instanceRows_.clear();
    rowCount_ = 0;
    instanceList_.clear();
    drawGroups_.clear();
    drawGroupSubmeshes_.clear();
    instanceCount_ = 0;
    instanceFingerprint_ = kContinuitySeed;
    for (bool& dirty : partWorldDirty_) dirty = true;
}

void TrainInstanceBatch::Sync(UINT frameIndex) {
    // 車両のパーツ姿勢は毎フレーム変わることがある。現在フレームが参照するSRVだけを
    // 更新し、GPUが前フレームを読むもう一方のバッファには触れない。
    // 前回この枠へ書いてから何も変わっていなければ、書き込みを飛ばす(静的な情景は積み直したときだけ書く)。
    const UINT frame = frameIndex % kFrames;
    if (!partWorldDirty_[frame]) return;
    if (instances_.size() > static_cast<size_t>(UINT_MAX)) {
        spdlog::error("[train_instance_batch] パーツ変換の数がUINTの範囲を超えました");
        return;
    }
    if (materialRows_.size() > static_cast<size_t>(UINT_MAX)) {
        spdlog::error("[train_instance_batch] 材質上書きの数がUINTの範囲を超えました");
        return;
    }
    if (!pipeline_.EnsurePartWorldCapacity(UINT(instances_.size()), frameIndex)) {
        partWorldReady_[frame] = false;
        return;
    }
    pipeline_.UpdatePartWorlds(instances_, frameIndex, instanceFingerprint_);
    if (!pipeline_.EnsureInstanceMatOverrideCapacity(device_, UINT(materialRows_.size()), frameIndex)) {
        partWorldReady_[frame] = false;
        return;
    }
    pipeline_.UpdateInstanceMatOverrides(materialRows_, frameIndex);
    if (!pipeline_.UpdateInstanceRows(instanceRows_, frameIndex) ||
        !pipeline_.UpdateInstanceList(instanceList_, frameIndex)) {
        partWorldReady_[frame] = false;
        return;
    }
    // 前回の行列と違った回は、この枠に前フレーム分の行列を書いている(速度パスが読む)。そのまま
    // 飛ばし続けると、止まった物に古い前フレーム分が残って速度が出るので、次の回にもう一度書いて、
    // 前フレーム分の無い(速度0の)内容へ書き直す。
    partWorldDirty_[frame] = pipeline_.PartWorldsMoving();
    partWorldReady_[frame] = true;
}

void TrainInstanceBatch::RecordOpaque(ID3D12GraphicsCommandList* cmdList, const MeshConstants& base, UINT frameIndex) {
    if (!partWorldReady_[frameIndex % kFrames]) return;
    pipeline_.RecordInstancedMultiPart(cmdList, base, frameIndex, UINT(instanceCount_), partsPerInstance_, drawGroups_);
}

void TrainInstanceBatch::RecordBlended(ID3D12GraphicsCommandList* cmdList, const MeshConstants& base, UINT frameIndex) {
    if (!partWorldReady_[frameIndex % kFrames]) return;
    pipeline_.RecordBlendedInstancedMultiPart(cmdList, base, frameIndex, UINT(instanceCount_), partsPerInstance_, drawGroups_);
}

void TrainInstanceBatch::RecordLateOpaque(ID3D12GraphicsCommandList* cmdList, const MeshConstants& base, UINT frameIndex) {
    if (!partWorldReady_[frameIndex % kFrames]) return;
    pipeline_.RecordLateOpaqueInstancedMultiPart(cmdList, base, frameIndex, UINT(instanceCount_), partsPerInstance_, drawGroups_);
}

bool TrainInstanceBatch::AnyInstanceInFrustum(const rs::core::Frustum& frustum) const {
    for (const PartXform& xform : instances_) {
        const float* w = xform.world; // row-vector 慣習: 平行移動は w[12..14]、各軸のスケールは行の長さ
        const float scaleSq = std::max({w[0] * w[0] + w[1] * w[1] + w[2] * w[2],
                                        w[4] * w[4] + w[5] * w[5] + w[6] * w[6],
                                        w[8] * w[8] + w[9] * w[9] + w[10] * w[10]});
        const float radius = boundRadius_ * std::sqrt(scaleSq);
        bool inside = true;
        for (const float (&plane)[4] : frustum.planes) {
            if (plane[0] * w[12] + plane[1] * w[13] + plane[2] * w[14] + plane[3] < -radius) {
                inside = false;
                break;
            }
        }
        if (inside) return true;
    }
    return false;
}

void TrainInstanceBatch::RecordShadow(const rs::rhi::CommandList& commandList,
                                      const MeshConstants& lightConstants, UINT frameIndex,
                                      UINT shadowSlice, const rs::core::Frustum* lightFrustum) {
    if (!partWorldReady_[frameIndex % kFrames] || instanceCount_ == 0) return;
    if (lightFrustum != nullptr && !AnyInstanceInFrustum(*lightFrustum)) return;
    pipeline_.RecordShadowInstancedMultiPart(commandList, lightConstants, frameIndex, shadowSlice,
                                             UINT(instanceCount_), partsPerInstance_, true, drawGroups_);
}

void TrainInstanceBatch::RecordPrepass(const rs::rhi::CommandList& commandList, const MeshConstants& base,
                                       UINT frameIndex) {
    if (!partWorldReady_[frameIndex % kFrames] || instanceCount_ == 0) return;
    pipeline_.RecordPrepassInstancedMultiPart(commandList, base, frameIndex, UINT(instanceCount_), partsPerInstance_, drawGroups_);
}

void TrainInstanceBatch::RecordVelocity(const rs::rhi::CommandList& commandList, const MeshConstants& base,
                                        UINT frameIndex) {
    if (!partWorldReady_[frameIndex % kFrames] || instanceCount_ == 0) return;
    pipeline_.RecordVelocityInstancedMultiPart(commandList, base, frameIndex, UINT(instanceCount_), partsPerInstance_, drawGroups_);
}

void TrainInstanceBatch::RecordTransparent(ID3D12GraphicsCommandList* cmdList, const MeshConstants& base, UINT frameIndex) {
    if (!partWorldReady_[frameIndex % kFrames]) return;
    pipeline_.RecordTransparentInstancedMultiPart(cmdList, base, frameIndex, UINT(instanceCount_), partsPerInstance_, true, drawGroups_);
}

} // namespace rs::render
