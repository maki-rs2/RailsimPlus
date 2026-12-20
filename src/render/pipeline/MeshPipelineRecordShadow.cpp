// MeshPipelineRecordShadow.cpp - MeshPipeline のシャドウパスの描画コマンド記録
// 通常の描画(MeshPipelineRecord.cpp)と同じ BindInstancedMultiPart・DrawInstancedSubmesh を使い、
// PSO と定数バッファだけを替える。
#include "MeshPipeline.h"

#include "SubmeshAlphaClassify.h"
#include "../shadow/CascadeFit.h"

namespace rs::render {

bool MeshPipeline::EnsureShadowConstantBuffer(UINT f, UINT requiredSlots) {
    if (shadowConstantBuffer_.Stride() == 0 && !shadowConstantBuffer_.Init(device_)) return false;
    return shadowConstantBuffer_.EnsureCapacity(device_, requiredSlots, f);
}

bool MeshPipeline::MaterialCastsShadow(const SubMesh& submesh) const {
    // submesh.castShadow は読込時の指定だけで決まる。条件つきの指定は実行時に材質へ書かれるので、
    // 影パスでは材質の現在の値を見る。
    const Material* material = materialSet_.MaterialAt(submesh.materialIndex);
    return !material || material->castShadow;
}

void MeshPipeline::RecordShadowInstancedMultiPart(const rs::rhi::CommandList& commandList,
                                                  const MeshConstants& lightConstants,
                                                  UINT frameIndex, UINT shadowSlice, UINT instanceCount,
                                                  UINT partsPerInstance,
                                                  bool includeThin, std::span<const MeshDrawGroup> groups) {
    if (geometry_.IndexCount() == 0 || instanceCount == 0 || partsPerInstance == 0) return;
    const UINT f = frameIndex % kFrames;
    if (!PrepareDrawGroups(f, groups)) return;
    const DrawGroupCounts kCounts = CountDrawGroups(groups);
    const UINT casterCount = kCounts.shadow;
    if (casterCount == 0) return;
    // カスケード1枚ぶんが casterCount スロット。最大枚数ぶんをまとめて確保し、枚ごとに先頭をずらす。
    if (shadowSlice >= kMaxShadowCascades) return;
    if (!EnsureShadowConstantBuffer(f, casterCount * static_cast<UINT>(kMaxShadowCascades) +
                                       2 * kCounts.prepass + kReservedTailSlots)) return;

    ID3D12GraphicsCommandList* cmdList = commandList.Native();
    MeshConstants base = BindInstancedMultiPart(cmdList, lightConstants, f, partsPerInstance);
    UINT cbIndex = shadowSlice * casterCount;
    ForEachMeshDrawGroup(groups, instanceCount, geometry_.Submeshes(), base,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            RecordDepthOnlyDraws(commandList, base, f, DepthOnlyPass::Shadow, includeThin, count, cbIndex, submeshes);
        });
}

} // namespace rs::render
