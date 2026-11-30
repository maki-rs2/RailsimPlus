//
// CloudNoiseDebug.h - 雲の入力テクスチャを読み戻して、統計とCPUの基準実装との差をログへ出す開発用の確認
//
// 環境変数 RS_DEBUG_CLOUD=1 のときだけ働く。ゲームの描画経路は読み戻しに依存しない。
//
#pragma once

#include <memory>
#include "../rhi/CommandList.h"
#include "../rhi/SrvHeap.h"

namespace rs::render {
class CloudTextures;
class CloudPass;

class CloudNoiseDebug {
public:
    CloudNoiseDebug();
    ~CloudNoiseDebug();
    CloudNoiseDebug(const CloudNoiseDebug&) = delete;
    CloudNoiseDebug& operator=(const CloudNoiseDebug&) = delete;
    void Reset();
    void Step(const rs::rhi::CommandList& commandList, CloudTextures& textures, CloudPass& pass,
              const rs::rhi::SrvHeap& heap, std::uint32_t debugIndex);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace rs::render
