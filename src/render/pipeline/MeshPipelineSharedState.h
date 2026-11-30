//
// MeshPipelineSharedState.h - 全MeshPipelineインスタンス間で共有する
// root signature + PSO一式(不透明/カットアウト/半透明/WBOIT/インスタンス描画)。
//
// device と rtvFormat(常に kSceneHdrFormat=HDR中間RTの形式)だけに依存し、per-instance状態
// (定数バッファ/テクスチャ/SRVインデックス/パーツワールド行列)を一切持たないため
// 完全に共有可能。FrameRenderer::Init時に1回だけ生成し、meshPipeline_/
// scenePipelines_[]/InstanceBatchの全MeshPipelineへ参照を配る(スロット/バッチ
// 生成のたびに生成すると、root sig生成+DXCシェーダコンパイル+PSO一式のコストが
// 大規模レイアウトのロード時に数百回分直列に積み重なる)。
//
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <memory>

#include "../rhi/CommandList.h"
#include "../rhi/RetirementQueue.h"
#include "../rhi/SrvHeap.h"
#include "../rhi/NativeTypes.h"

namespace rs::render {

struct MeshConstants;
struct MeshPrepassPsoStore; // 深度プリパス用 PSO の入れ物(定義は MeshPipelineSharedState.cpp)
struct MeshVelocityPsoStore; // 速度パス用 PSO の入れ物(同上)

class MeshPipelineSharedState {
public:
    MeshPipelineSharedState();
    ~MeshPipelineSharedState();
    MeshPipelineSharedState(const MeshPipelineSharedState&) = delete;
    MeshPipelineSharedState& operator=(const MeshPipelineSharedState&) = delete;

    // ルートシグネチャ内の影定数(b1、ルートCBV)の位置。
    static constexpr UINT kShadowConstantsRootParam = 4;
    // ルートシグネチャ内の視点の定数(b2、ルートCBV)の位置。
    static constexpr UINT kViewConstantsRootParam = 5;
    static constexpr std::uint32_t kBindlessRootParam = 6;

    bool Init(rs::rhi::GpuDevice* device, rs::rhi::GpuFormat rtvFormat);

    // 同じ提出キューを使う全パイプラインで、資源の寿命をまとめて管理する。
    void SetRetirementQueue(rs::rhi::RetirementQueue& queue) { retirementQueue_ = &queue; }
    rs::rhi::RetirementQueue* Retirements() const { return retirementQueue_; }

    rs::rhi::GpuRootSignature* RootSignature() const { return rootSig_.Get(); }
    rs::rhi::GpuPipelineState* Solid() const { return psoSolid_.Get(); }
    rs::rhi::GpuPipelineState* Cutout() const { return psoCutout_.Get(); }
    rs::rhi::GpuPipelineState* Transparent() const { return psoTransparent_.Get(); }
    rs::rhi::GpuPipelineState* TransparentWboit() const { return psoTransparentWboit_.Get(); }
    rs::rhi::GpuPipelineState* InstancedSolid() const { return psoInstancedSolid_.Get(); }
    rs::rhi::GpuPipelineState* InstancedCutout() const { return psoInstancedCutout_.Get(); }
    rs::rhi::GpuPipelineState* InstancedTransparentWboit() const {
        return psoInstancedTransparentWboit_.Get();
    }
    rs::rhi::GpuPipelineState* InstancedMultiPartSolid() const { return psoInstancedMultiPartSolid_.Get(); }
    rs::rhi::GpuPipelineState* InstancedMultiPartCutoutDepthOnly() const {
        return psoInstancedMultiPartCutoutDepthOnly_.Get();
    }
    rs::rhi::GpuPipelineState* InstancedMultiPartCutout() const { return psoInstancedMultiPartCutout_.Get(); }
    // LateOpaqueは専用PSOを持たず、上のCutoutDepthOnly+Cutoutを
    // そのまま使う(状態要件が一致する)。
    rs::rhi::GpuPipelineState* InstancedMultiPartTransparentWboit() const { return psoInstancedMultiPartTransparentWboit_.Get(); }
    rs::rhi::GpuPipelineState* InstancedMultiPartFadeDepth() const { return psoInstancedMultiPartFadeDepth_.Get(); }
    rs::rhi::GpuPipelineState* InstancedMultiPartFadeColor() const { return psoInstancedMultiPartFadeColor_.Get(); }
    // Scenery選択ハイライト用(MeshPipeline::RecordHighlightInstanced専用、
    // 静的インスタンス化されたScenery/Pier/Pole向け)。
    rs::rhi::GpuPipelineState* InstancedHighlight() const { return psoInstancedHighlight_.Get(); }
    // Scenery選択ハイライト用(MeshPipeline::RecordHighlightSelf専用、非静的
    // Scenery=SceneRenderer::slots_側向け。VSMain(非インスタンス、partIndexで
    // gPartWorldを引く)を使うため、可動部/Joint追従アニメを持つオブジェクトでも
    // ティントが実際の姿勢に追従する)。
    rs::rhi::GpuPipelineState* Highlight() const { return psoHighlight_.Get(); }
    // シャドウパス用(深度のみ。MeshPipeline::RecordShadowInstancedMultiPart専用)。
    // Solid はピクセルシェーダなし、AlphaTest は穴あきの材質のアルファ判定だけを持つ。
    rs::rhi::GpuPipelineState* ShadowSolid() const { return psoShadowSolid_.Get(); }
    rs::rhi::GpuPipelineState* ShadowAlphaTest() const { return psoShadowAlphaTest_.Get(); }
    // 主視点の深度プリパス用(深度のみ。色の出力先なし。MeshPipeline::RecordPrepassInstancedMultiPart専用)。
    // 深度比較・カリング・バイアスは本編の不透明と同じ(Reversed-Z、深度バイアスなし)。alphaTest は穴あきの
    // 材質のアルファ判定を持つ側、false はピクセルシェーダなし。PSO は内部に持ち、型を外に出さない。
    void BindPrepassPso(const rs::rhi::CommandList& commandList, bool alphaTest) const;
    // 速度パス用(速度の RT と、プリパスの深度を読み取り専用で使う。MeshPipeline::RecordVelocityInstancedMultiPart専用)。
    // 深度比較は「等しいか近い」(Reversed-Z の GREATER_EQUAL)で書き込みなし。alphaTest は穴あきの材質のアルファ判定を持つ側。
    void BindVelocityPso(const rs::rhi::CommandList& commandList, bool alphaTest) const;
    // ルートシグネチャを張り、影定数(b1)と視点の定数(b2)を張る。ルートシグネチャを張り直すとb1・b2も外れるので、
    // 各 Record は SetGraphicsRootSignature を直接呼ばずこれを使う。base.shadowConstantsAddress が0
    // (影を使わない描画。サムネイルなど)なら、ゼロ初期化のバッファを張る。視点の定数に空きは無く、
    // base.viewConstantsAddress が0なら張らずにエラーを1回だけ出す(呼び出し側の設定漏れ)。
    void BindRootSignature(const rs::rhi::CommandList& commandList, const MeshConstants& base,
                           const rs::rhi::SrvHeap& srvHeap) const;
    // 「影を使わない」ゼロ初期化の影定数(b1)のGPUアドレス。影を使わない描画(サムネイルなど)が張る。
    // 中身は不変なので、別スレッド・別キューで共有しても競合しない。
    rs::rhi::GpuAddress NullShadowConstants() const {
        return nullShadowConstants_ ? nullShadowConstants_->GetGPUVirtualAddress() : 0;
    }

private:
    // 同期待機してから差し替える撮影用パイプラインでは設定しない。
    rs::rhi::RetirementQueue* retirementQueue_ = nullptr;
    // Init のフェーズ分割。PSO は「基本記述 pd をコピーして必要な箇所だけ
    // 書き換える」形で派生させるため、生成系は一律に基本記述を受け取る
    // (reversed-Z の比較符号やルートシグネチャフラグ等、正しさが自明でない
    // 設定を各 PSO で再現し直さないため)。
    bool CreateMeshRootSignature(rs::rhi::GpuDevice* device);
    bool CreateSolidPso(rs::rhi::GpuDevice* device,
                        const rs::rhi::GpuGraphicsPipelineDesc& pd);
    bool CreateCutoutPso(rs::rhi::GpuDevice* device,
                         const rs::rhi::GpuGraphicsPipelineDesc& pd);
    bool CreateInstancedPsos(rs::rhi::GpuDevice* device,
                             const rs::rhi::GpuGraphicsPipelineDesc& pd,
                             rs::rhi::GpuShaderBytecode vsInstanced,
                             rs::rhi::GpuShaderBytecode psHighlight);
    bool CreateInstancedMultiPartPsos(rs::rhi::GpuDevice* device,
                                      const rs::rhi::GpuGraphicsPipelineDesc& pd,
                                      rs::rhi::GpuShaderBytecode vsInstancedMultiPart,
                                      rs::rhi::GpuShaderBytecode psCutoutDepthOnly,
                                      rs::rhi::GpuShaderBytecode psTransparentWboit,
                                      rs::rhi::GpuShaderBytecode psSolidFade);
    bool CreateHighlightPso(rs::rhi::GpuDevice* device,
                            const rs::rhi::GpuGraphicsPipelineDesc& pd,
                            rs::rhi::GpuShaderBytecode psHighlight);
    bool CreateShadowPsos(rs::rhi::GpuDevice* device, const rs::rhi::GpuGraphicsPipelineDesc& pd,
                          rs::rhi::GpuShaderBytecode vs, rs::rhi::GpuShaderBytecode psAlphaTest);
    bool CreateNullShadowConstants(rs::rhi::GpuDevice* device);
    bool CreateTransparentPsos(rs::rhi::GpuDevice* device,
                               const rs::rhi::GpuGraphicsPipelineDesc& pd,
                               rs::rhi::GpuShaderBytecode psTrans,
                               rs::rhi::GpuShaderBytecode psTransWboit,
                               rs::rhi::GpuShaderBytecode vsInstanced);

    Microsoft::WRL::ComPtr<rs::rhi::GpuRootSignature> rootSig_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoSolid_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoCutout_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoTransparent_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoTransparentWboit_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedSolid_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedCutout_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedTransparentWboit_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedHighlight_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedMultiPartSolid_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedMultiPartCutoutDepthOnly_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedMultiPartCutout_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedMultiPartTransparentWboit_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedMultiPartFadeDepth_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoInstancedMultiPartFadeColor_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoHighlight_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoShadowSolid_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuPipelineState> psoShadowAlphaTest_;
    std::unique_ptr<MeshPrepassPsoStore> prepassPsos_;
    std::unique_ptr<MeshVelocityPsoStore> velocityPsos_;
    Microsoft::WRL::ComPtr<rs::rhi::GpuResource> nullShadowConstants_;
};

} // namespace rs::render
