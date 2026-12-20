// MeshPipelineRecord.cpp - MeshPipeline の毎フレーム描画コマンド記録
// (RecordInstancedMultiPart/RecordLateOpaqueInstancedMultiPart/
// RecordTransparentInstancedMultiPart/
// RecordHighlightInstanced/RecordHighlightSelf)。
// パイプライン/PSO生成(MeshPipelinePSO.cpp)、初期化(MeshPipeline.cpp)から分離。
#include "MeshPipeline.h"
#include "SubmeshAlphaClassify.h"
#include "../resource/RenderTuning.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include <spdlog/spdlog.h>

namespace rs::render {

void MeshPipeline::RecordHighlightInstanced(ID3D12GraphicsCommandList* cmdList,
                                            const MeshConstants& baseConstants,
                                            UINT frameIndex, const float tintColor[4], std::span<const MeshDrawGroup> groups) {
    if (geometry_.IndexCount() == 0) return;
    UINT f = frameIndex % kFrames;
    if (!PrepareDrawGroups(f, groups)) return;

    shared_->BindRootSignature(rs::rhi::CommandList{cmdList}, baseConstants, {srvHeap_, srvSize_});
    cmdList->SetPipelineState(shared_->InstancedHighlight());
    dynamicBuffers_.BindInstanceMatOverrideTable(cmdList, f);
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &geometry_.VertexBufferView());
    cmdList->IASetIndexBuffer(&geometry_.IndexBufferView());

    {
        D3D12_GPU_DESCRIPTOR_HANDLE partWorldHandle =
            srvHeap_->GetGPUDescriptorHandleForHeapStart();
        partWorldHandle.ptr += SIZE_T(dynamicBuffers_.PartWorldTableIndex(f)) * srvSize_;
        cmdList->SetGraphicsRootDescriptorTable(2, partWorldHandle);
    }

    // materialIndex はわざと範囲外(materialSet_.Count())を渡し、WriteMeshConstantsに
    // materialSet_由来のdiffuse上書きをさせない(tintedのdiffuseがそのまま使われる)。
    // PSMainHighlightはテクスチャ/UV変換を一切参照しないため、useTexture等の
    // 既定値で問題ない。
    MeshConstants tinted = baseConstants;
    tinted.diffuse[0] = tintColor[0];
    tinted.diffuse[1] = tintColor[1];
    tinted.diffuse[2] = tintColor[2];
    tinted.diffuse[3] = tintColor[3];
    UINT groupIndex = 0;
    ForEachMeshDrawGroup(groups, 1, geometry_.Submeshes(), tinted,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            const UINT cbSlot = groups.empty() ? 0u : constantBuffer_.Capacity(f) -
                static_cast<UINT>(groups.size()) + groupIndex++;
            const D3D12_GPU_VIRTUAL_ADDRESS cbAddr =
                WriteMeshConstants(tinted, f, cbSlot, static_cast<uint32_t>(materialSet_.Count()), false);
            cmdList->SetGraphicsRootConstantBufferView(0, cbAddr);

            // 不透明+cutout+lateOpaque全submeshを1インスタンスで塗る(半透明submeshは
            // 対象外)。
            for (const SubMesh& sm : submeshes) {
                if (sm.IsTransparent()) continue;
                cmdList->DrawIndexedInstanced(sm.indexCount, count, sm.indexOffset, 0, 0);
            }
        });
}

MeshConstants MeshPipeline::BindInstancedMultiPart(ID3D12GraphicsCommandList* cmdList,
                                                   const MeshConstants& baseConstants, UINT f,
                                                   UINT partsPerInstance) {
    shared_->BindRootSignature(rs::rhi::CommandList{cmdList}, baseConstants, {srvHeap_, srvSize_});
    dynamicBuffers_.BindInstanceMatOverrideTable(cmdList, f);
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &geometry_.VertexBufferView());
    cmdList->IASetIndexBuffer(&geometry_.IndexBufferView());
    D3D12_GPU_DESCRIPTOR_HANDLE partWorldHandle = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    partWorldHandle.ptr += SIZE_T(dynamicBuffers_.PartWorldTableIndex(f)) * srvSize_;
    cmdList->SetGraphicsRootDescriptorTable(2, partWorldHandle);
    D3D12_GPU_DESCRIPTOR_HANDLE overrideHandle = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    overrideHandle.ptr += SIZE_T(dynamicBuffers_.FirstInstanceMatOverrideIndex() + f * 2) * srvSize_;
    cmdList->SetGraphicsRootDescriptorTable(3, overrideHandle);
    MeshConstants base = baseConstants;
    base.partsPerInstance = partsPerInstance;
    base.useInstanceMatOverride = dynamicBuffers_.HasInstanceMatOverrides() ? 1u : 0u;
    return base;
}

void MeshPipeline::DrawInstancedSubmesh(ID3D12GraphicsCommandList* cmdList, MeshConstants& base,
                                        UINT f, const SubMesh& submesh, UINT instanceCount,
                                        UINT& cbIndex, MeshConstantBuffer& constantBuffer) {
    const UINT cbLimit = constantBuffer.Capacity(f) > 1 ? constantBuffer.Capacity(f) - 2 : 0;
    // 判定は「描画対象のsubmeshに割り当てるスロットが尽きた」ときだけ行う
    // (パスのフィルタに合致しないsubmeshで先に評価すると、全submeshを描き切って
    // cbIndex==cbLimitになった後の後続パスで誤検知する)。
    if (cbIndex >= cbLimit) {
        if (!cbOverflowWarned_) {
            spdlog::warn("[mesh] RecordInstancedMultiPartの定数バッファが溢れたため、一部の描画を飛ばしました: geometryKey={} "
                         "submeshes={} recordedDraws={} cbCapacity={}",
                         geometryKey_, geometry_.Submeshes().size(), cbIndex,
                         constantBuffer.Capacity(f));
            cbOverflowWarned_ = true;
        }
        return;
    }
    base.materialIndex = submesh.materialIndex;
    // 他の物の後に重ね描きする層(窓ガラス Blended・後描き不透明 LateOpaque・下地に重ねる BlendedInPlace)は、
    // 深度プリパスに載らない。画面のAO(アンビエントオクルージョン)を引くと、背後の面の暗がりがその層に出てしまうので、
    // この submesh だけAOを使わない。
    const std::uint32_t screenAoIndex = base.adaptation[2];
    if (submesh.IsBlended() || submesh.IsBlendedInPlace() || submesh.IsLateOpaque()) base.adaptation[2] = 0;
    cmdList->SetGraphicsRootConstantBufferView(
        0, WriteMeshConstantsTo(constantBuffer, base, f, cbIndex++, submesh.materialIndex, submesh.alphaTestClip,
                                submesh.alphaSplit));
    base.adaptation[2] = screenAoIndex;
    cmdList->DrawIndexedInstanced(submesh.indexCount, instanceCount, submesh.indexOffset, 0, 0);
}

void MeshPipeline::RecordInstancedMultiPart(ID3D12GraphicsCommandList* cmdList,
                                            const MeshConstants& baseConstants, UINT frameIndex,
                                            UINT instanceCount, UINT partsPerInstance, std::span<const MeshDrawGroup> groups) {
    const UINT f = frameIndex % kFrames;
    lateOpaqueFrame_[f] = kNoLateOpaqueFrame;
    if (geometry_.IndexCount() == 0 || instanceCount == 0 || partsPerInstance == 0) return;
    if (!PrepareDrawGroups(f, groups)) return;
    MeshConstants base = BindInstancedMultiPart(cmdList, baseConstants, f, partsPerInstance);
    UINT cbIndex = 0;
    UINT blendedCount = 0;
    ForEachMeshDrawGroup(groups, instanceCount, geometry_.Submeshes(), base,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            auto draw = [&](const SubMesh& submesh) {
                DrawInstancedSubmesh(cmdList, base, f, submesh, count, cbIndex, constantBuffer_);
            };
            ID3D12PipelineState* solidPso = shared_->InstancedMultiPartSolid();
            ID3D12PipelineState* currentPso = nullptr;
            // RailSim II の材質アルファ降順を保つ。穴の有無で順序を変えず、1サブメッシュ内で深度→カラーを完結させる。
            for (const SubMesh& submesh : submeshes) {
                if (submesh.IsTransparent() || submesh.IsLateOpaque()) continue;
                // Blendedは、全パイプラインの不透明描画の後にRecordBlendedInstancedMultiPartが描く。
                if (submesh.IsBlended()) {
                    ++blendedCount;
                    continue;
                }
                if (submesh.IsBlendedInPlace()) {
                    // 深度専用パスは挟まない(低いalphaのtexelまで切り抜かれて、奥の面が座席の形に見える)。
                    // 深度比較はGREATER_EQUALのcutout用PSOで描く。点灯レンズの光のように、下地と同じ面に
                    // 重ねる材質が、厳密GREATERの深度テストで落ちないようにする。
                    if (currentPso != shared_->InstancedMultiPartCutout()) {
                        cmdList->SetPipelineState(shared_->InstancedMultiPartCutout());
                        currentPso = shared_->InstancedMultiPartCutout();
                    }
                    draw(submesh);
                    continue;
                }
                if (submesh.IsOpaqueAlphaTex() || submesh.IsCutoutPass()) {
                    cmdList->SetPipelineState(shared_->InstancedMultiPartCutoutDepthOnly());
                    draw(submesh);
                    cmdList->SetPipelineState(shared_->InstancedMultiPartCutout());
                    draw(submesh);
                    currentPso = shared_->InstancedMultiPartCutout();
                    continue;
                }
                if (currentPso != solidPso) {
                    cmdList->SetPipelineState(solidPso);
                    currentPso = solidPso;
                }
                draw(submesh);
            }
        });
    // BlendedとlateOpaqueは、全パイプラインの不透明描画後に描く。定数バッファはこのパスの
    // 続きのスロットから使わせる(Blendedが1submeshにつき1枠、その後ろからlateOpaque)。
    lateOpaqueFrame_[f] = frameIndex;
    blendedCbStart_[f] = cbIndex;
    lateOpaqueCbStart_[f] = cbIndex + blendedCount;
}

void MeshPipeline::RecordBlendedInstancedMultiPart(ID3D12GraphicsCommandList* cmdList,
                                                   const MeshConstants& baseConstants,
                                                   UINT frameIndex, UINT instanceCount,
                                                   UINT partsPerInstance, std::span<const MeshDrawGroup> groups) {
    const UINT f = frameIndex % kFrames;
    if (lateOpaqueFrame_[f] != frameIndex) return;
    if (!AnyDrawnSubmesh(groups, geometry_.Submeshes(), [](const SubMesh& submesh) { return submesh.IsBlended(); }))
        return;
    if (!PrepareDrawGroups(f, groups)) return;
    MeshConstants base = BindInstancedMultiPart(cmdList, baseConstants, f, partsPerInstance);
    UINT cbIndex = blendedCbStart_[f];
    // 材質色Diffuse.a<1の材質(窓ガラスなど)は深度を書く。パイプラインごとの描画の途中で描くと、
    // 後から描く物(窓越しの景色)が深度で落ちるため、全不透明の後にまとめて描く。
    // submesh順(Diffuse.aの降順)は保つので、ブラインドや網は先に、ガラスは後にブレンドされる。
    // 深度専用パスは挟まない(低いalphaのtexelまで切り抜かれて、奥の面が座席の形に見える)。
    // 深度比較はGREATER_EQUALのcutout用PSOで描く。点灯レンズの光のように、下地と同じ面に
    // 重ねる材質が、厳密GREATERの深度テストで落ちないようにする。
    cmdList->SetPipelineState(shared_->InstancedMultiPartCutout());
    ForEachMeshDrawGroup(groups, instanceCount, geometry_.Submeshes(), base,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            for (const SubMesh& submesh : submeshes) {
                if (!submesh.IsBlended()) continue;
                DrawInstancedSubmesh(cmdList, base, f, submesh, count, cbIndex, constantBuffer_);
            }
        });
}

void MeshPipeline::RecordLateOpaqueInstancedMultiPart(ID3D12GraphicsCommandList* cmdList,
                                                      const MeshConstants& baseConstants,
                                                      UINT frameIndex, UINT instanceCount,
                                                      UINT partsPerInstance, std::span<const MeshDrawGroup> groups) {
    const UINT f = frameIndex % kFrames;
    // 同フレームのRecordInstancedMultiPartを経ていなければ描かない(スロット割当の基点が無い)。
    if (lateOpaqueFrame_[f] != frameIndex) return;
    if (!AnyDrawnSubmesh(groups, geometry_.Submeshes(), [](const SubMesh& submesh) { return submesh.IsLateOpaque(); }))
        return;
    if (!PrepareDrawGroups(f, groups)) return;
    MeshConstants base = BindInstancedMultiPart(cmdList, baseConstants, f, partsPerInstance);
    UINT cbIndex = lateOpaqueCbStart_[f];
    // 全物体の不透明描画後に、深度専用→カラーの順で描く。低アルファの縁は深度を書かず、後段の半透明を遮らない。
    ForEachMeshDrawGroup(groups, instanceCount, geometry_.Submeshes(), base,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            for (const SubMesh& submesh : submeshes) {
                if (!submesh.IsLateOpaque()) continue;
                cmdList->SetPipelineState(shared_->InstancedMultiPartCutoutDepthOnly());
                DrawInstancedSubmesh(cmdList, base, f, submesh, count, cbIndex, constantBuffer_);
                cmdList->SetPipelineState(shared_->InstancedMultiPartCutout());
                DrawInstancedSubmesh(cmdList, base, f, submesh, count, cbIndex, constantBuffer_);
            }
        });
}

void MeshPipeline::RecordTransparentInstancedMultiPart(
    ID3D12GraphicsCommandList* cmdList, const MeshConstants& baseConstants, UINT frameIndex,
    UINT instanceCount, UINT partsPerInstance, bool wboit, std::span<const MeshDrawGroup> groups) {
    if (geometry_.IndexCount() == 0 || instanceCount == 0 || partsPerInstance == 0) return;
    const UINT f = frameIndex % kFrames;
    if (groups.empty() && (transparency_.Empty() || !transparency_.FrameReady(f))) return;
    if (!groups.empty() &&
        !AnyDrawnSubmesh(groups, {}, [](const SubMesh& submesh) { return submesh.IsTransparent(); })) return;
    if (!PrepareDrawGroups(f, groups)) return;
    shared_->BindRootSignature(rs::rhi::CommandList{cmdList}, baseConstants, {srvHeap_, srvSize_});
    dynamicBuffers_.BindInstanceMatOverrideTable(cmdList, f);
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &geometry_.VertexBufferView());
    D3D12_GPU_DESCRIPTOR_HANDLE partWorldHandle = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    partWorldHandle.ptr += SIZE_T(dynamicBuffers_.PartWorldTableIndex(f)) * srvSize_;
    cmdList->SetGraphicsRootDescriptorTable(2, partWorldHandle);
    D3D12_GPU_DESCRIPTOR_HANDLE overrideHandle = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    overrideHandle.ptr += SIZE_T(dynamicBuffers_.FirstInstanceMatOverrideIndex() + f * 2) * srvSize_;
    cmdList->SetGraphicsRootDescriptorTable(3, overrideHandle);
    if (groups.empty()) {
        transparency_.SyncMatDataToGpu(f);
        if (wboit && transparency_.ContentDirty(f)) {
            uint32_t* indices = reinterpret_cast<uint32_t*>(transparency_.IndexMapped(f));
            uint32_t* materials = transparency_.TriMatMapped(f);
            for (size_t i = 0; i < transparency_.Tris().size(); ++i) {
                const TransparentTri& triangle = transparency_.Tris()[i];
                indices[i * 3] = triangle.idx[0]; indices[i * 3 + 1] = triangle.idx[1]; indices[i * 3 + 2] = triangle.idx[2]; materials[i] = triangle.materialIndex;
            }
            transparency_.ClearContentDirty(f);
        } else if (!wboit) {
            static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0,
                                                 0, 0, 1, 0, 0, 0, 0, 1};
            transparency_.SortScratch().clear();
            transparency_.SortScratch().reserve(transparency_.Tris().size());
            for (const TransparentTri& triangle : transparency_.Tris()) {
                const float* world = triangle.partIndex < dynamicBuffers_.PartXforms().size()
                                         ? dynamicBuffers_.PartXforms()[triangle.partIndex].world
                                         : kIdentity;
                const float worldX = triangle.center[0] * world[0] + triangle.center[1] * world[4] +
                                     triangle.center[2] * world[8] + world[12];
                const float worldY = triangle.center[0] * world[1] + triangle.center[1] * world[5] +
                                     triangle.center[2] * world[9] + world[13];
                const float worldZ = triangle.center[0] * world[2] + triangle.center[1] * world[6] +
                                     triangle.center[2] * world[10] + world[14];
                const float dx = worldX - baseConstants.viewCameraPos[0];
                const float dy = worldY - baseConstants.viewCameraPos[1];
                const float dz = worldZ - baseConstants.viewCameraPos[2];
                transparency_.SortScratch().emplace_back(dx * dx + dy * dy + dz * dz, &triangle);
            }
            std::stable_sort(transparency_.SortScratch().begin(), transparency_.SortScratch().end(),
                             [](const auto& left, const auto& right) { return left.first > right.first; });
            uint32_t* indices = reinterpret_cast<uint32_t*>(transparency_.IndexMapped(f));
            uint32_t* materials = transparency_.TriMatMapped(f);
            for (size_t i = 0; i < transparency_.SortScratch().size(); ++i) {
                const TransparentTri* triangle = transparency_.SortScratch()[i].second;
                indices[i * 3] = triangle->idx[0];
                indices[i * 3 + 1] = triangle->idx[1];
                indices[i * 3 + 2] = triangle->idx[2];
                materials[i] = triangle->materialIndex;
            }
            transparency_.ClearContentDirty(f);
        }
    }
    MeshConstants base = baseConstants;
    base.partsPerInstance = partsPerInstance;
    base.useInstanceMatOverride = dynamicBuffers_.HasInstanceMatOverrides() ? 1u : 0u;
    cmdList->SetPipelineState(wboit ? shared_->InstancedMultiPartTransparentWboit()
                                    : shared_->Transparent());
    D3D12_GPU_DESCRIPTOR_HANDLE transBuf = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    transBuf.ptr += SIZE_T(transparency_.FirstTransBufIndex() + f * 2) * srvSize_;
    cmdList->SetGraphicsRootDescriptorTable(1, transBuf);
    if (groups.empty()) {
        const UINT baseSlot = constantBuffer_.Capacity(f) > 1 ? constantBuffer_.Capacity(f) - 2 : 0;
        cmdList->IASetIndexBuffer(&transparency_.IbView(f));
        cmdList->SetGraphicsRootConstantBufferView(0, WriteMeshConstants(base, f, baseSlot, 0, false));
        cmdList->DrawIndexedInstanced(UINT(transparency_.Tris().size() * 3), instanceCount, 0, 0, 0);
        return;
    }
    cmdList->IASetIndexBuffer(&geometry_.IndexBufferView());
    const DrawGroupCounts kCounts = CountDrawGroups(groups);
    UINT cbIndex = kCounts.color - kCounts.transparent;
    ForEachMeshDrawGroup(groups, instanceCount, geometry_.Submeshes(), base,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            for (const SubMesh& submesh : submeshes) {
                if (!submesh.IsTransparent()) continue;
                DrawInstancedSubmesh(cmdList, base, f, submesh, count, cbIndex, constantBuffer_);
            }
        });
}

void MeshPipeline::RecordFadeInstancedMultiPart(
    ID3D12GraphicsCommandList* cmdList, const MeshConstants& baseConstants, UINT frameIndex,
    UINT instanceCount, UINT partsPerInstance, std::span<const MeshDrawGroup> groups) {
    if (geometry_.IndexCount() == 0 || instanceCount == 0 || partsPerInstance == 0) return;
    const UINT f = frameIndex % kFrames;
    if (!PrepareDrawGroups(f, groups)) return;
    MeshConstants base = BindInstancedMultiPart(cmdList, baseConstants, f, partsPerInstance);
    UINT cbIndex = 0;
    ForEachMeshDrawGroup(groups, instanceCount, geometry_.Submeshes(), base,
        [&](std::span<const SubMesh> submeshes, UINT count) {
            const UINT cbLimit = constantBuffer_.Capacity(f) > 1 ? constantBuffer_.Capacity(f) - 2 : 0;
            std::vector<D3D12_GPU_VIRTUAL_ADDRESS> constantBufferAddresses;
            constantBufferAddresses.reserve(submeshes.size());
            cmdList->SetPipelineState(shared_->InstancedMultiPartFadeDepth());
            for (const SubMesh& submesh : submeshes) {
                // 元から半透明のsubmesh(窓ガラス等)はRecordTransparentInstancedMultiPartが
                // 三角形単位で描く。ここで一緒に描くと材質αが落ちて車体と同じ不透明度に
                // なってしまうため除外する。
                if (submesh.IsTransparent()) continue;
                // スロットが尽きたらそこで打ち切る(returnしない)。深度だけ書いてカラー
                // パスを飛ばすと、車両が色を持たない遮蔽物として残ってしまう。
                if (cbIndex >= cbLimit) break;
                base.materialIndex = submesh.materialIndex;
                const D3D12_GPU_VIRTUAL_ADDRESS constantBufferAddress =
                    WriteMeshConstants(base, f, cbIndex++, submesh.materialIndex, submesh.alphaTestClip);
                constantBufferAddresses.push_back(constantBufferAddress);
                cmdList->SetGraphicsRootConstantBufferView(0, constantBufferAddress);
                cmdList->DrawIndexedInstanced(submesh.indexCount, count, submesh.indexOffset, 0, 0);
            }
            cmdList->SetPipelineState(shared_->InstancedMultiPartFadeColor());
            size_t constantBufferIndex = 0;
            for (const SubMesh& submesh : submeshes) {
                if (submesh.IsTransparent()) continue;
                if (constantBufferIndex >= constantBufferAddresses.size()) break;
                cmdList->SetGraphicsRootConstantBufferView(0, constantBufferAddresses[constantBufferIndex++]);
                cmdList->DrawIndexedInstanced(submesh.indexCount, count, submesh.indexOffset, 0, 0);
            }
        });
}

void MeshPipeline::RecordHighlightSelf(ID3D12GraphicsCommandList* cmdList,
                                       const MeshConstants& baseConstants, UINT frameIndex,
                                       const float tintColor[4]) {
    if (geometry_.IndexCount() == 0) return;
    UINT f = frameIndex % kFrames;

    shared_->BindRootSignature(rs::rhi::CommandList{cmdList}, baseConstants, {srvHeap_, srvSize_});
    dynamicBuffers_.BindInstanceMatOverrideTable(cmdList, f);
    cmdList->SetPipelineState(shared_->Highlight());
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cmdList->IASetVertexBuffers(0, 1, &geometry_.VertexBufferView());
    cmdList->IASetIndexBuffer(&geometry_.IndexBufferView());

    // gPartWorld(フレームfの1枚)はSceneRenderer::Tick経由で毎フレーム既に
    // 最新の姿勢(mover/Joint込み)へ更新済み。ここで書き直す必要はない。
    {
        D3D12_GPU_DESCRIPTOR_HANDLE partWorldHandle =
            srvHeap_->GetGPUDescriptorHandleForHeapStart();
        partWorldHandle.ptr += SIZE_T(dynamicBuffers_.PartWorldTableIndex(f)) * srvSize_;
        cmdList->SetGraphicsRootDescriptorTable(2, partWorldHandle);
    }

    // このスロットは同一フレーム内で既にRecordOpaque(このメッシュの通常描画)が
    // [0..cbCapacity_[f]-2)を使用済みなので、cbCapacity_[f]-1(RecordTransparentの
    // baseSlotとは別、cbCapacity_[f]-2)を専用に使う。cbSlot=0等の共有スロットへ
    // 書くとGPU実行時に既存submesh0のDrawが参照する定数を上書きするtorn read
    // になる。
    MeshConstants tinted = baseConstants;
    tinted.diffuse[0] = tintColor[0];
    tinted.diffuse[1] = tintColor[1];
    tinted.diffuse[2] = tintColor[2];
    tinted.diffuse[3] = tintColor[3];
    const UINT cbSlot = constantBuffer_.Capacity(f) > 0 ? constantBuffer_.Capacity(f) - 1 : 0;
    const D3D12_GPU_VIRTUAL_ADDRESS cbAddr =
        WriteMeshConstants(tinted, f, cbSlot, static_cast<uint32_t>(materialSet_.Count()), false);
    cmdList->SetGraphicsRootConstantBufferView(0, cbAddr);

    for (const SubMesh& sm : geometry_.Submeshes()) {
        if (sm.IsTransparent()) continue;
        cmdList->DrawIndexedInstanced(sm.indexCount, 1, sm.indexOffset, 0, 0);
    }
}

} // namespace rs::render
