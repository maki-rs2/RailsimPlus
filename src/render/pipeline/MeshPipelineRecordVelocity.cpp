// MeshPipelineRecordVelocity.cpp - MeshPipeline の速度パス(動いているパーツの速度を RT へ書く)
// 描く submesh と記録の流れは深度プリパスと同じ(RecordDepthOnlyDraws)。違いは PSO と、前フレーム分の行列の先頭を渡すことだけ。
#include "MeshPipeline.h"

#include "SubmeshAlphaClassify.h"
#include "../shadow/CascadeFit.h"

namespace rs::render {

MeshPipeline::DrawGroupCounts MeshPipeline::CountDrawGroups(std::span<const MeshDrawGroup> groups) const {
    DrawGroupCounts counts;
    const auto count = [&](std::span<const SubMesh> submeshes) {
        for (const SubMesh& submesh : submeshes) {
            counts.color += 1u + static_cast<UINT>(submesh.NeedsTwoPassDraw());
            counts.transparent += static_cast<UINT>(submesh.IsTransparent());
            counts.shadow += static_cast<UINT>(ClassifyShadowCaster(submesh) != ShadowCasterKind::None);
            counts.prepass += static_cast<UINT>(ClassifyPrepass(submesh) != ShadowCasterKind::None);
        }
    };
    if (groups.empty()) count(geometry_.Submeshes());
    else for (const MeshDrawGroup& group : groups) {
        if (group.instanceCount != 0) count(group.submeshes);
    }
    return counts;
}

bool MeshPipeline::PrepareDrawGroups(UINT f, std::span<const MeshDrawGroup> groups) {
    if (groups.empty()) return true;
    const DrawGroupCounts kCounts = CountDrawGroups(groups);
    // 最初の記録前に全パスの容量を確定する。記録済みのGPUアドレスを拡張で無効にしない。
    return constantBuffer_.EnsureCapacity(device_, kCounts.color + kReservedTailSlots +
                                                   static_cast<UINT>(groups.size()), f) &&
           EnsureShadowConstantBuffer(f, kCounts.shadow * static_cast<UINT>(kMaxShadowCascades) +
                                          2 * kCounts.prepass + kReservedTailSlots);
}

void MeshPipeline::RecordVelocityInstancedMultiPart(const rs::rhi::CommandList& commandList,
                                                    const MeshConstants& constants, UINT frameIndex,
                                                    UINT instanceCount, UINT partsPerInstance, std::span<const MeshDrawGroup> groups) {
    if (geometry_.IndexCount() == 0 || instanceCount == 0 || partsPerInstance == 0) return;
    const UINT f = frameIndex % kFrames;
    // 前フレーム分の先頭は、この枠に最後に書いた内容のもの。0 なら動いているパーツが無い。
    const UINT prevOffset = dynamicBuffers_.PrevPartWorldOffset(f);
    if (prevOffset == 0) return;
    if (!PrepareDrawGroups(f, groups)) return;
    const DrawGroupCounts kCounts = CountDrawGroups(groups);
    const UINT drawCount = kCounts.prepass;
    if (drawCount == 0) return;
    // プリパスのスロット([firstSlot, firstSlot+drawCount))の後ろを使う。同じ枠を使うと、先に記録したプリパスが
    // 後から書かれた定数を読む。バッファの確保はプリパス側(RecordPrepassInstancedMultiPart)が両方ぶん済ませている。
    const UINT firstSlot = kCounts.shadow * static_cast<UINT>(kMaxShadowCascades);
    if (!EnsureShadowConstantBuffer(f, firstSlot + 2 * drawCount + kReservedTailSlots)) return;

    ID3D12GraphicsCommandList* cmdList = commandList.Native();
    MeshConstants base = BindInstancedMultiPart(cmdList, constants, f, partsPerInstance);
    base.iblFlags[3] = prevOffset;
    UINT cbIndex = firstSlot + drawCount;
    ForEachMeshDrawGroup(groups, instanceCount, geometry_.Submeshes(), base,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            RecordDepthOnlyDraws(commandList, base, f, DepthOnlyPass::Velocity, true, count, cbIndex, submeshes);
        });
}

} // namespace rs::render
