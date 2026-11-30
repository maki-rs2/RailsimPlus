#pragma once

#include <array>

#include <d3d12.h>
#include <wrl/client.h>

#include "OverlayGeometryBuilder.h"
#include "GlyphAtlas.h"
#include "../rhi/NativeTypes.h"

namespace rs::render {

class Overlay2DPass {
public:
    struct Settings {
        float occludedAlphaScale = 0.25f;
        float aaSmoothingWidthPx = 1.0f;
        float dashDuty = 0.5f;
        float attenuationReferenceDistance = 100.0f;
        float attenuationMinScale = 0.35f;
        uint32_t textPixelSize = 14;
        uint32_t atlasInitialSize = 1024;
    };

    bool Init(rs::rhi::GpuDevice* device, rs::rhi::GpuDescriptorHeap* srvHeap, UINT srvStride,
              UINT glyphSrvIndex, rs::rhi::GpuFormat rtvFormat, std::span<const std::uint8_t> fontBytes, long fontFaceIndex);
    void Record(rs::rhi::GpuCommandList* cmdList, rs::rhi::GpuCpuDescriptorHandle rtv,
                rs::rhi::GpuCpuDescriptorHandle readOnlyDsv, const rs::core::DebugDrawList& list,
                const rs::core::Mat4& viewProj, UINT width, UINT height, UINT frameIndex);

private:
    static constexpr UINT kUploadRingSize = 2;

    bool CreateRootSignature(rs::rhi::GpuDevice* device);
    bool CreatePipelines(rs::rhi::GpuDevice* device, rs::rhi::GpuFormat rtvFormat);
    bool EnsureUploadBuffer(UINT frameIndex, size_t vertexCount, size_t vertexSize,
                            std::array<Microsoft::WRL::ComPtr<rs::rhi::GpuResource>, kUploadRingSize>& buffers,
                            std::array<size_t, kUploadRingSize>& capacities);
    void RecordGeometry(rs::rhi::GpuCommandList* cmdList, rs::rhi::GpuPipelineState* pso,
                        float alphaScale, UINT width, UINT height, UINT uploadSlot,
                        UINT firstVertex, UINT vertexCount);
    void RecordText(rs::rhi::GpuCommandList* cmdList, rs::rhi::GpuPipelineState* pso,
                    float alphaScale, UINT width, UINT height, UINT uploadSlot,
                    UINT firstVertex, UINT vertexCount);

    Settings settings_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuRootSignature> rootSig_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> visiblePso_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> occludedPso_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> alwaysOnTopPso_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> textVisiblePso_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> textOccludedPso_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> textAlwaysOnTopPso_;
    std::array<Microsoft::WRL::ComPtr<rs::rhi::GpuResource>, kUploadRingSize> uploadBuffers_;
    std::array<size_t, kUploadRingSize> uploadCapacities_ = {};
    std::array<Microsoft::WRL::ComPtr<rs::rhi::GpuResource>, kUploadRingSize> textUploadBuffers_;
    std::array<size_t, kUploadRingSize> textUploadCapacities_ = {};
    GlyphAtlas glyphAtlas_;
    // 頂点配列はフレームをまたいで使い回す(毎フレーム数MBを確保し直すのを避ける)。
    OverlayGeometry geometry_;
    // geometry_ を作ったときの入力。描画リスト・カメラ・設定が前のフレームと同じなら、作り直さずに使う
    // (編集中の線路の線は毎フレーム同じ中身で積まれ、頂点作りが重い)。
    rs::core::DebugDrawList builtList_;
    rs::core::Mat4 builtViewProj_{};
    OverlayGeometryConfig builtConfig_;
    bool geometryBuilt_ = false;
    rs::rhi::GpuDevice* device_ = nullptr;
    bool ready_ = false;
};

} // namespace rs::render
