#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

#include <d3d12.h>
#include <wrl/client.h>

#include "GlyphInfo.h"
#include "OverlayGeometryBuilder.h"
#include "../rhi/NativeTypes.h"

namespace rs::render {

class GlyphAtlas : public OverlayGeometryBuilder::GlyphProvider {
public:
    ~GlyphAtlas();
    bool Init(rs::rhi::GpuDevice* device, rs::rhi::GpuDescriptorHeap* srvHeap, UINT srvStride,
              UINT srvIndex, uint32_t pixelSize, uint32_t initialSize, std::span<const std::uint8_t> fontBytes,
              long fontFaceIndex);
    bool GetGlyph(uint32_t codePoint, GlyphInfo& glyph) override;
    bool UploadDirty(rs::rhi::GpuCommandList* cmdList, UINT frameIndex);
    bool Ready() const { return ready_; }
    rs::rhi::GpuGpuDescriptorHandle GpuHandle() const { return gpuHandle_; }

private:
    bool AddGlyph(uint32_t codePoint, GlyphInfo& glyph);
    bool AllocateRect(uint32_t width, uint32_t height, uint32_t& x, uint32_t& y);
    void WarnOnce(const char* message) const;

    Microsoft::WRL::ComPtr<rs::rhi::GpuResource> texture_;
    static constexpr UINT kUploadRingSize = 2;
    std::array<Microsoft::WRL::ComPtr<rs::rhi::GpuResource>, kUploadRingSize> uploadBuffers_;
    std::unordered_map<uint32_t, GlyphInfo> glyphs_;
    std::vector<uint8_t> pixels_;
    std::vector<std::uint8_t> fontBytes_;
    void* library_ = nullptr;
    void* face_ = nullptr;
    rs::rhi::GpuGpuDescriptorHandle gpuHandle_ = {};
    uint32_t size_ = 0;
    uint32_t pixelSize_ = 0;
    uint32_t shelfX_ = 0;
    uint32_t shelfY_ = 0;
    uint32_t shelfHeight_ = 0;
    bool ready_ = false;
    bool dirty_ = false;
    mutable bool warned_ = false;
};
} // namespace rs::render
