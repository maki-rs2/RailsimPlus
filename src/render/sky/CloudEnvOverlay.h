//
// CloudEnvOverlay.h - IBL の環境ソースへ標準の空の雲を重ねる
//
// 雲は IBL の拡散キューブを環境光として引くので、雲を入れた最初の生成では雲の無い空の光で照らされる。
// 雲の入力が変わってから kSettleGenerations 回までは識別を進め、雲を含んだ光でもう一度作り直させる。
//
#pragma once

#include <cstdint>

#include "CloudPass.h"
#include "IblGenerator.h"

namespace rs::render {

class CloudEnvOverlay final : public IblEnvOverlay {
public:
    static constexpr std::uint32_t kSettleGenerations = 2;

    // フレームごとに、今の雲の資源とカメラ・光の入力を渡す。frame の向き・画角は使わない(面ごとに決める)。
    void Prepare(CloudPass& pass, CloudTextures& textures, const CloudFrameParams& frame);
    // 雲を重ねられる状態か(品質が IBL に雲を入れる段で、入力テクスチャができている)。
    bool Active() const;

    std::uint64_t Serial() const override;
    void RecordFace(const rs::rhi::CommandList& commandList, std::uint32_t face) override;
    void OnGenerated() override;

private:
    CloudPass* pass_ = nullptr;
    CloudTextures* textures_ = nullptr;
    CloudFrameParams frame_;
    std::uint64_t inputSerial_ = 0;   // 品質と天気マップの版から作る
    std::uint32_t generations_ = 0;   // 今の入力で作ったキューブの数(kSettleGenerations で止める)
};

} // namespace rs::render
