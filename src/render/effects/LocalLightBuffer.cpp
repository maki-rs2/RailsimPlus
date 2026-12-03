#include "LocalLightBuffer.h"

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstring>

#include <spdlog/spdlog.h>

#include "../pipeline/MeshPipelineTypes.h"

using Microsoft::WRL::ComPtr;

namespace rs::render {

namespace {

// 生バッファ(ByteAddressBuffer)の SRV は 4 バイト単位の要素で数える。
constexpr UINT kRawElementBytes = 4;

} // namespace

struct LocalLightBuffer::Impl {
    std::array<ComPtr<ID3D12Resource>, kRingSize> buffers;
    std::array<std::uint8_t*, kRingSize> mapped = {};
    // リングごとに、前に光の入ったマスとして書いたマスの番号(次にそのリングへ書くとき0件へ戻す)。
    std::array<std::vector<std::uint32_t>, kRingSize> writtenCells;
    std::uint32_t firstSrvIndex = 0;
};

LocalLightBuffer::LocalLightBuffer() = default;
LocalLightBuffer::~LocalLightBuffer() = default;

bool LocalLightBuffer::Init(const rs::rhi::Device& device, const rs::rhi::SrvHeap& srvHeap,
                            std::uint32_t firstSrvIndex) {
    impl_.reset();
    if (!device.Valid() || !srvHeap.Valid()) return false;
    std::unique_ptr<Impl> impl = std::make_unique<Impl>();
    impl->firstSrvIndex = firstSrvIndex;
    for (std::uint32_t i = 0; i < kRingSize; ++i) {
        if (!CreatePooledUploadBuffer(device.Native(), kBufferBytes, impl->buffers[i])) return false;
        void* mapped = nullptr;
        if (FAILED(impl->buffers[i]->Map(0, nullptr, &mapped))) {
            spdlog::error("[local_light] 光源のバッファのMapに失敗しました");
            return false;
        }
        impl->mapped[i] = static_cast<std::uint8_t*>(mapped);
        // マスの見出しは、光の入ったマスだけを書き換える。ほかのマスが0件になるよう、最初に全部を0にしておく。
        std::memset(impl->mapped[i] + kCellsOffset, 0, kLocalLightCellCount * sizeof(LocalLightCell));

        D3D12_SHADER_RESOURCE_VIEW_DESC view = {};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        view.Buffer.FirstElement = 0;
        view.Buffer.NumElements = static_cast<UINT>(kBufferBytes / kRawElementBytes);
        view.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu = srvHeap.Native()->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += static_cast<SIZE_T>(firstSrvIndex + i) * srvHeap.Stride();
        device.Native()->CreateShaderResourceView(impl->buffers[i].Get(), &view, cpu);
    }
    impl_ = std::move(impl);
    return true;
}

bool LocalLightBuffer::Ready() const { return impl_ != nullptr; }

std::uint32_t LocalLightBuffer::Upload(std::uint32_t frameIndex, const std::vector<LocalLightGpu>& lights,
                                       const LocalLightGrid& grid) {
    if (!impl_) return 0;
    const std::uint32_t ring = frameIndex % kRingSize;
    if (!lights.empty()) {
        std::uint8_t* base = impl_->mapped[ring];
        std::memcpy(base, lights.data(), lights.size() * sizeof(LocalLightGpu));
        LocalLightCell* cells = reinterpret_cast<LocalLightCell*>(base + kCellsOffset);
        std::vector<std::uint32_t>& written = impl_->writtenCells[ring];
        for (const std::uint32_t c : written) cells[c] = {};
        for (const std::uint32_t c : grid.touched) cells[c] = grid.cells[c];
        written.assign(grid.touched.begin(), grid.touched.end());
        if (!grid.indices.empty()) {
            std::memcpy(impl_->mapped[ring] + kIndicesOffset, grid.indices.data(),
                        grid.indices.size() * sizeof(std::uint32_t));
        }
    }
    return impl_->firstSrvIndex + ring;
}

} // namespace rs::render
