#pragma once

#include <d3d12.h>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "../../core/Frustum.h"
#include "../mesh/Mesh.h"
#include "../rhi/CommandList.h"
#include "../pipeline/MeshPipeline.h"
#include "../rhi/NativeTypes.h"

namespace rs::render {

struct TrainDrawGroup {
    std::span<const uint32_t> instanceIndices;
    std::span<const SubMesh> submeshes;
};

class TrainInstanceBatch {
public:
    // このバッチを捨てた後に同じモデルへ戻るときのために、共有ジオメトリを残す。
    void KeepGeometryForReuse() const { pipeline_.KeepGeometryForReuse(); }

    bool Init(rs::rhi::GpuDevice* device, const MeshPipelineSharedState& shared, rs::rhi::GpuDescriptorHeap* srvHeap,
              UINT srvSize, UINT firstTexIndex, UINT maxTextures, UINT firstTransBufIndex,
              UINT firstPartWorldIndex, UINT initialInstances);
    bool UploadModel(rs::rhi::GpuDevice* device, rs::rhi::GpuUploadBatch& upload,
                     const std::string& contentKey, const Mesh& mesh, UINT partsPerInstance);
    void ConfigureDynamicMaterialSlots(const std::vector<uint32_t>& dynamicMaterialIndices);
    // 外接球の半径を指定する。UploadModel が頂点から取る値は、パーツの姿勢を掛ける前の座標で全候補を含むので、
    // 使うバリアントの範囲から求められる呼び出し側が、より小さい値で置き換える。
    void SetBoundRadius(float radius) { boundRadius_ = radius; }
    // 材質 materialIndex の画像を、メッシュを上げ直さずに張る(上げたときに画像を外した材質が、後から要るとき)。
    // 画像を読めない・枠が足りないときは偽を返して何も変えない。
    bool BindMaterialTexture(rs::rhi::GpuDevice* device, rs::rhi::GpuUploadBatch& upload, uint32_t materialIndex,
                             const std::string& basePath, const std::string& normalPath, const std::string& pbrPath);
    // 材質の上書きの行を1つ足し、行番号を返す。overrides は動的材質の数だけ並べる(数が合わなければ失敗)。
    // 動的材質が0のバッチは表を持たないので、何も足さず行番号0を返す。
    std::optional<uint32_t> AddMaterialRow(std::span<const InstanceMatOverride> overrides);
    // 足した行 row を使う個体を足す。
    // instanceKey は、このインスタンスが何かを表すキー(同じ車両なら毎フレーム同じ値)。
    // 並び全体の指紋が前フレームと同じ間だけ、前フレームの行列を速度の計算に使う。
    bool AddInstanceWithRow(const std::vector<PartXform>& partWorlds, uint32_t row, uint64_t instanceKey);
    // 行を1つ足して、その行で個体を足す(1個体1行。車両が使う)。
    bool AddInstance(const std::vector<PartXform>& partWorlds,
                     std::span<const InstanceMatOverride> materialOverrides, uint64_t instanceKey);
    // 個体・行・描画のまとまりをすべて空にする。
    void ClearInstances();
    // 個体番号と分類・順序済みのサブメッシュをコピーして保持する。
    bool SetDrawGroups(std::span<const TrainDrawGroup> groups);
    std::span<const SubMesh> Submeshes() const { return pipeline_.Submeshes(); }
    const Material* MaterialAt(uint32_t index) const { return pipeline_.MaterialAt(index); }
    TextureAlphaStats TextureAlphaAt(uint32_t index) const { return pipeline_.TextureAlphaAt(index); }
    TextureAlphaStats TextureAlphaFor(const Material& material) const;
    // バッチに常駐している画像の数。増えたかどうかで、画像の登録が進んだかを安く調べる。
    size_t ResidentTextureCount() const { return pipeline_.ResidentTextureCount(); }
    // この三つ組を登録するときに画像のデコードが要るか。先読みの対象を選ぶのに使う。
    bool NeedsImageDecode(const std::string& basePath, const std::string& normalPath,
                          const std::string& pbrPath) const {
        return pipeline_.NeedsImageDecode(basePath, normalPath, pbrPath);
    }
    std::array<std::string, 3> TexturePaths(const MatData& value) const { return pipeline_.TexturePaths(value); }
    size_t RegisterSubmeshSequence(std::span<const SubMesh> submeshes) { return sequences_.Register(submeshes); }
    std::span<const SubMesh> SubmeshSequence(size_t index) const { return sequences_.At(index); }
    uint64_t Generation() const { return generation_; }
    // 個体・行・描画のまとまりが前回書いてから変わっていない枠では、GPUへの書き込みを飛ばす。
    void Sync(UINT frameIndex);
    void RecordOpaque(rs::rhi::GpuCommandList* cmdList, const MeshConstants& base, UINT frameIndex);
    void RecordBlended(rs::rhi::GpuCommandList* cmdList, const MeshConstants& base, UINT frameIndex);
    void RecordLateOpaque(rs::rhi::GpuCommandList* cmdList, const MeshConstants& base, UINT frameIndex);
    void RecordTransparent(rs::rhi::GpuCommandList* cmdList, const MeshConstants& base, UINT frameIndex);
    // 太陽光の影パスへ不透明+カットアウトのsubmeshを深度だけで描く(半透明は影を落とさない)。
    // lightFrustum を渡すと、どのインスタンスも入らないバッチは描かない。
    void RecordShadow(const rs::rhi::CommandList& commandList, const MeshConstants& lightConstants,
                      UINT frameIndex, UINT shadowSlice,
                      const rs::core::Frustum* lightFrustum = nullptr);
    // 主視点の深度プリパスへ、深度を書く不透明系のsubmeshを深度だけで描く(base は本編と同じ視点の定数)。
    void RecordPrepass(const rs::rhi::CommandList& commandList, const MeshConstants& base, UINT frameIndex);
    // 速度パス: 動いているパーツの速度を書く(前フレーム分の行列が無いバッチは何も描かない)。base は本編と同じ視点の定数。
    void RecordVelocity(const rs::rhi::CommandList& commandList, const MeshConstants& base, UINT frameIndex);
    // いずれかのインスタンス(のパーツ)の外接球が frustum と交差するか。
    bool AnyInstanceInFrustum(const rs::core::Frustum& frustum) const;
    size_t InstanceCount() const { return instanceCount_; }
    UINT PartsPerInstance() const { return partsPerInstance_; }
    const std::vector<MatData>& MaterialData() const { return pipeline_.MaterialData(); }
    bool ApplyPreloadedTextureOverride(const std::string& basePath, const std::string& normalPath,
                                       const std::string& pbrPath,
                                       InstanceMatOverride& materialOverride) const;
    bool PreloadTextureOverride(rs::rhi::GpuDevice* device, rs::rhi::GpuUploadBatch& upload,
                                const std::string& basePath, const std::string& normalPath,
                                const std::string& pbrPath,
                                InstanceMatOverride& materialOverride);
    bool TextureUnavailable(const std::string& basePath, const std::string& normalPath,
                            const std::string& pbrPath) const;

private:
    static constexpr UINT kFrames = 2;
    MeshPipeline pipeline_;
    SubmeshSequenceRegistry sequences_;
    uint64_t generation_ = 0;
    rs::rhi::GpuDevice* device_ = nullptr;
    UINT partsPerInstance_ = 0;
    UINT dynamicMaterialSlotCount_ = 0;
    float boundRadius_ = 0.0f; // モデル原点からの最遠頂点までの距離(外接球の半径)
    size_t instanceCount_ = 0;
    uint64_t instanceFingerprint_ = kContinuitySeed; // AddInstance したキーの並びの指紋
    std::vector<PartXform> instances_;
    // 材質の上書きの表(行 × 動的材質の数)と、個体ごとの行番号。動的材質が0なら両方とも空。
    std::vector<InstanceMatOverride> materialRows_;
    std::vector<uint32_t> instanceRows_;
    size_t rowCount_ = 0;
    std::vector<uint32_t> instanceList_;
    std::vector<std::vector<SubMesh>> drawGroupSubmeshes_;
    std::vector<MeshDrawGroup> drawGroups_;
    // 枠ごとの「書く必要がある」印。個体・行・描画のまとまりを変えたときに両方立て、その枠へ書いたら落とす。
    bool partWorldDirty_[kFrames] = {true, true};
    bool partWorldReady_[kFrames] = {false, false};
    std::vector<Microsoft::WRL::ComPtr<rs::rhi::GpuResource>> keepAlive_;
};

} // namespace rs::render
