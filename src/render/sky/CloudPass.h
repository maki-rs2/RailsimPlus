#pragma once

#include <memory>

#include "CloudMarchMath.h"
#include "../rhi/CommandList.h"
#include "../rhi/Device.h"
#include "../rhi/SrvHeap.h"

namespace rs::render {
class CloudTextures;
class VolumeTexture;

// 雲の影マップの置き場所(受ける側の CloudShadowAt へ渡す)。
struct CloudShadowArea {
    double centerXM = 0.0;   // 中心のワールドX[m]
    double centerZM = 0.0;   // 中心のワールドZ[m]
    double halfExtentM = 0.0; // 中心から端までの幅[m]
    std::uint32_t srvIndex = 0;
    bool valid = false;
};

struct CloudFrameParams {
    cloud_march::Point cameraKm = {};
    cloud_march::Point right = {1.0, 0.0, 0.0};
    cloud_march::Point up = {0.0, 1.0, 0.0};
    cloud_march::Point forward = {0.0, 0.0, 1.0};
    cloud_march::Point toSun = {0.0, 1.0, 0.0};
    double tanHalfFovX = 1.0;
    double tanHalfFovY = 1.0;
    double skyRadianceScale = 1.0;
    double ambientScale = 1.0;
    std::uint32_t transmittanceIndex = 0;
    std::uint32_t diffuseIndex = 0;
    std::uint32_t exposureIndex = 0;
    bool adaptation = false;
    std::uint32_t aerialIndex = 0;
    std::uint32_t aerialSlices = 0;
    std::uint32_t aerialTile = 0;
    double aerialMaxDistanceKm = 0.0;
    bool aerialEnabled = false;
};

class CloudPass {
public:
    CloudPass();
    ~CloudPass();
    CloudPass(const CloudPass&) = delete;
    CloudPass& operator=(const CloudPass&) = delete;
    // 間引きの結果・履歴2枚・太陽への透過率(1×1)・雲の影マップの、SRV・UAVの枠の数。
    static constexpr std::uint32_t kTargetSrvCount = 5 * 2;
    bool Init(const rs::rhi::Device& device, const rs::rhi::SrvHeap& heap, CloudQuality quality,
              std::uint32_t firstTargetSrv);
    bool Ready() const;
    // 画面の大きさに合わせて履歴を作り直す。GPU が履歴を使っていない間に呼ぶ。大きさが変わったら履歴を捨てる。
    void EnsureSize(std::uint32_t screenWidth, std::uint32_t screenHeight);
    // 次のフレームは履歴を使わずに全画素を計算する(視点の瞬間移動など)。
    void DiscardHistory();
    void Record(const rs::rhi::CommandList& commandList, CloudTextures& textures, const CloudFrameParams& frame);
    // IBL の環境ソースのキューブの1面へ雲を重ねる。描画先(面のRTV・ビューポート)は呼び出し側が張る。
    // frame の right・up・forward は面の向き、半画角の tan は 1。歩数は品質の IBL 用の段で、大気遠近は掛けない。
    // 品質が IBL に雲を入れない段なら何もせず false。
    bool RecordEnvFace(const rs::rhi::CommandList& commandList, CloudTextures& textures, const CloudFrameParams& frame);
    // IBL に雲を入れる品質か。
    bool EnvCloudsEnabled() const;
    // カメラから太陽への雲の透過率(1×1、r に値)の SRV の番号。最後の Record で書いた値で、書いていなければ 0。
    std::uint32_t SunTransmittanceSrvIndex() const;
    CloudQuality Quality() const;
    // 雲の影マップを、太陽の向き・天気マップの版・カメラのいる粗い升目が変わったときだけ作り直す。
    // 中心はカメラを影マップの幅の 1/4 の升目へ丸めた位置(カメラが動くたびに作り直さないため)。
    void RecordShadow(const rs::rhi::CommandList& commandList, CloudTextures& textures, const CloudFrameParams& frame);
    const CloudShadowArea& ShadowArea() const;
    void RecordProbes(const rs::rhi::CommandList& commandList, VolumeTexture& output);
    const CloudFrameParams& Frame() const;
    const cloud_march::Params& MarchParams() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace rs::render
