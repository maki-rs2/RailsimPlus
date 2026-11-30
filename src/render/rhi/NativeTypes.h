//
// NativeTypes.h - 公開ヘッダ用の、GPU API の型の別名(rs::rhi)
//
// render 層・app/gpu の公開ヘッダは、ID3D12* / D3D12_* / DXGI* を直接書かず、ここの別名を使う。
// 別名は DX12 の型そのものなので、.cpp 側が DX12 の型名で書いても同じ型として通る。
// DX12 以外のバックエンドへ移るときは、この1か所の定義と .cpp の実装を差し替える。
//
#pragma once

#include <cstdint>

#include <d3d12.h>
#include <dxgi1_6.h>

#include <ResourceUploadBatch.h>

namespace rs::rhi {

// ---- オブジェクト ----
using GpuDevice = ID3D12Device;
using GpuCommandList = ID3D12GraphicsCommandList;
using GpuCommandQueue = ID3D12CommandQueue;
using GpuCommandAllocator = ID3D12CommandAllocator;
using GpuDescriptorHeap = ID3D12DescriptorHeap;
using GpuResource = ID3D12Resource;
using GpuPipelineState = ID3D12PipelineState;
using GpuRootSignature = ID3D12RootSignature;
using GpuQueryHeap = ID3D12QueryHeap;
using GpuFence = ID3D12Fence;
using GpuInfoQueue = ID3D12InfoQueue;
using GpuFactory = IDXGIFactory6;
using GpuSwapChain = IDXGISwapChain3;
using GpuUploadBatch = DirectX::ResourceUploadBatch;

// ---- 値・記述子 ----
using GpuFormat = DXGI_FORMAT;
using GpuAddress = D3D12_GPU_VIRTUAL_ADDRESS;
using GpuShaderBytecode = D3D12_SHADER_BYTECODE;
using GpuGraphicsPipelineDesc = D3D12_GRAPHICS_PIPELINE_STATE_DESC;
using GpuCpuDescriptorHandle = D3D12_CPU_DESCRIPTOR_HANDLE;
using GpuGpuDescriptorHandle = D3D12_GPU_DESCRIPTOR_HANDLE;
using GpuIndexBufferView = D3D12_INDEX_BUFFER_VIEW;
using GpuVertexBufferView = D3D12_VERTEX_BUFFER_VIEW;
using GpuPlacedFootprint = D3D12_PLACED_SUBRESOURCE_FOOTPRINT;

// ---- 書式の定数 ----
inline constexpr GpuFormat kGpuFormatRgba8Unorm = DXGI_FORMAT_R8G8B8A8_UNORM;
inline constexpr GpuFormat kGpuFormatRgba8UnormSrgb = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
inline constexpr GpuFormat kGpuFormatRgba16Float = DXGI_FORMAT_R16G16B16A16_FLOAT;
inline constexpr GpuFormat kGpuFormatR16Float = DXGI_FORMAT_R16_FLOAT;

} // namespace rs::rhi
