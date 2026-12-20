//
// StaticDefinitionBatches.h - 静的な情景を、定義単位のバッチ(1プラグイン定義 = 1つのGPUバッチ)で描くための中継
//
// 静的な情景の積み直しは、バリアントごとの「仮のバッチキー」(MakeStaticVariantKey)の個体の一覧として行う
// (StaticBandedSceneryInstances・全再構築・差分更新がそのまま使う)。この中継は、定義単位で描ける組
// (StaticMeshVariantSet::DrawsByDefinition)の仮のキーを受け持ち、個体の一覧(行列と連続キー)を管理して、
// 変化した定義のバッチだけを Flush でまとめて積み直す。受け持たないキーは InstanceBatchManager へ素通しする。
// 定義のバッチは全候補の結合メッシュを持つ。バリアントごとに行(材質の上書き)と描くサブメッシュの列を作る。
//
#pragma once

#include <array>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "../../render/instancing/InstanceBatchManager.h"
#include "../../render/instancing/OrientedInstance.h"
#include "StaticDefinitionRows.h"
#include "StaticMeshVariantSet.h"

namespace rs::app {

class StaticDefinitionBatches {
public:
    // 定義のバッチが使うテクスチャ枠の数を数える関数(先読みする画像も含める)。バッチを作るときに呼ぶ。
    using TextureSlotCounter = uint32_t (*)(const rs::legacy_plugin::PluginRenderDefinition&);
    void SetTextureSlotCounter(TextureSlotCounter slotCounter) { slotCounter_ = slotCounter; }

    // 定義のバッチのキー。
    static std::string BatchKey(const rs::legacy_plugin::PluginRenderDefinition& definition);

    // 仮のキー virtualKey がバリアント variantIndex を指すものとして登録する。定義単位で描かない組なら何もせず偽を返す
    // (呼び出し側はバリアント別のバッチで描く)。描くものが無い空のバリアントは、登録せず真を返す。
    bool Register(const std::string& virtualKey, const StaticMeshVariantSet& set, size_t variantIndex);

    // 仮のキーが属する定義のバッチのキー。受け持たないキーは空。
    std::string BatchKeyOf(const std::string& virtualKey) const;

    // 登録も個体の一覧も空にする(全再構築の先頭)。GPUのバッチは残す。
    // 全再構築の途中の印を立てる。印が立っているあいだ Flush は何もせず、前に積んだ個体をそのまま描く。
    void Reset();
    // 全再構築が個体の登録まで終わった(または捨てられた)ときに、途中の印を外す。
    // 作れなかったバッチのキーの記録のうち、登録に無くなったものも捨てる。
    void FinishFullRebuild();
    // 全再構築の途中か。途中は登録も向きの控えも空なので、向きごとの積み直しをしてはいけない。
    bool FullRebuildInProgress() const { return fullRebuildInProgress_; }

    // 個体の一覧の操作。受け持たないキーは batches へそのまま渡す。変わった定義のバッチは Flush で積み直す。
    void AddInstance(rs::render::InstanceBatchManager& batches, const std::string& virtualKey, const float world[16]);
    void ClearInstances(rs::render::InstanceBatchManager& batches, const std::unordered_set<std::string>& virtualKeys);
    void ReplaceInstances(rs::render::InstanceBatchManager& batches, const std::string& virtualKey,
                          std::span<const rs::render::OrientedInstance> instances);

    // 定義のバッチを作る(無ければ)・使う行の画像と描画資源を作る(未作成のものだけ)が必要か。
    bool NeedsUpload(rs::render::TrainInstanceBatchManager& batches, const std::string& batchKey) const;
    // NeedsUpload が真のときに先読みする画像のパスを足す。
    void CollectTexturePaths(rs::render::TrainInstanceBatchManager& batches, const std::string& batchKey,
                             std::vector<std::string>& out) const;
    // 定義のバッチを作り、使う行の資源を作る。GPUへ上げる処理なので、アップロード用の一時バッチの中で呼ぶ。
    bool EnsureBatch(ID3D12Device* device, DirectX::ResourceUploadBatch& upload,
                     rs::render::TrainInstanceBatchManager& batches, const std::string& batchKey);

    // 計測用。前回の取得から、行の描画資源を作った数と、前の積み直しから引き継いだ数。取得すると0に戻す。
    struct Stats {
        size_t rowResourcesBuilt = 0;
        size_t rowResourcesCarried = 0;
    };
    Stats TakeStats() { return std::exchange(stats_, Stats{}); }

    // 個体の一覧が変わった定義のバッチだけを積み直す(個体・行・描画のまとまり)。積み直した数を返す。
    size_t Flush(rs::render::TrainInstanceBatchManager& batches);

private:
    struct Instance {
        std::array<float, 16> world;     // 描く行列
        std::array<float, 16> placement; // 向きを反映する前の配置の行列(連続キーに使う)
    };
    struct Entry {
        std::string batchKey;
        std::shared_ptr<const StaticVariantDraw> draw;
        std::vector<Instance> instances;
        StaticRowResources resources;
    };
    struct BatchState {
        std::shared_ptr<const rs::legacy_plugin::PluginRenderDefinition> definition;
        std::set<std::string> keys; // 仮のキー(積む順を毎回同じにする)
        bool dirty = false;
    };

    void Touch(const Entry& entry) { batches_[entry.batchKey].dirty = true; }
    // 積み直す。未作成の行があって見送ったときは偽。
    bool Rebuild(rs::render::TrainInstanceBatch& batch, BatchState& state);

    TextureSlotCounter slotCounter_ = nullptr;
    Stats stats_;
    std::unordered_map<std::string, Entry> entries_;
    std::unordered_map<std::string, Entry> previous_; // Reset 前の登録(描画資源の引き継ぎ用)
    std::unordered_map<std::string, BatchState> batches_;
    bool fullRebuildInProgress_ = false;
    // バッチを作れなかったキー(以後は再試行しない)。Reset では消さないので、全再構築のたびに同じ警告を出さない。
    std::unordered_set<std::string> failedBatchKeys_;
};

} // namespace rs::app
