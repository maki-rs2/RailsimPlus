//
// LocalLightBuffer.h - ローカルライトの一覧を GPU へ上げる、フレームごとのアップロードバッファ
//
// フレーム資源の数だけバッファと SRV(生バッファ)を持ち、実行中のフレームと重ならないように切り替える。
// シェーダは SRV の絶対番号で bindless テーブル(gBindlessRawBuf)から引く。DX12 の型は公開しない。
//
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "../rhi/Device.h"
#include "../rhi/SrvHeap.h"
#include "LocalLight.h"

namespace rs::render {

class LocalLightBuffer {
public:
    // リングの数(フレーム資源の数と同じにする)。SRV はこの数だけ firstSrvIndex から使う。
    static constexpr std::uint32_t kRingSize = 2;
    static constexpr std::uint32_t kSrvCount = kRingSize;
    // 生バッファ内のバイト位置。光源・マスの見出し・番号を1本へまとめる。
    static constexpr std::uint32_t kCellsOffset = kLocalLightLimit * sizeof(LocalLightGpu);
    static constexpr std::uint32_t kIndicesOffset = kCellsOffset + kLocalLightCellCount * sizeof(LocalLightCell);
    static constexpr std::uint32_t kBufferBytes =
        kIndicesOffset + kLocalLightCellCount * kLocalLightCellLimit * sizeof(std::uint32_t);

    LocalLightBuffer();
    ~LocalLightBuffer();
    LocalLightBuffer(const LocalLightBuffer&) = delete;
    LocalLightBuffer& operator=(const LocalLightBuffer&) = delete;

    bool Init(const rs::rhi::Device& device, const rs::rhi::SrvHeap& srvHeap, std::uint32_t firstSrvIndex);
    bool Ready() const;
    // 光源と格子を frameIndex のリングへ書き、引くための SRV 絶対番号を返す。
    std::uint32_t Upload(std::uint32_t frameIndex, const std::vector<LocalLightGpu>& lights,
                         const LocalLightGrid& grid);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rs::render
