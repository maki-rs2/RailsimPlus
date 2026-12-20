#include "../gpu/App.h"
//
// SceneSlotSynchronizerUpload.cpp
//
#include "SceneSlotSynchronizer.h"
#include "SceneSlotSyncInternal.h"

#include <chrono>
#include <utility>

#include "../plugin_session/PreloadTextureSet.h"
#include "SlotBatchRow.h"
#include "../../render/pipeline/MeshPipeline.h"

#include <spdlog/spdlog.h>

namespace rs::app {

bool DeferSlotGpuUpload(SceneSlotPool::Slot& slot, const rs::world::SceneEntity& entity) {
    if (entity.category == rs::world::SceneEntityCategory::TrackPlugin) return false;
    // 行で描く組が、今のスイッチ値で何も描かないだけなら、上げずに遅らせる。上げると空のメッシュで失敗し、
    // 失敗の印が残って、あとで描く状態になっても描かれない。描く段が行の空を隠し、描けるようになってから上げる。
    if (!CanDrawSlotByBatch(slot.session, slot.isTrainCar) && !RowSlotDrawsNothing(slot, EnsureSlotRow(slot)))
        return false;
    ReleaseSlotMeshState(slot);
    slot.sceneryGpuMeshUploadFailed = false;
    slot.carSnapshot.carGpuMeshUploadFailed = false;
    return true;
}

void SceneSlotSynchronizer::RunPendingUploads(SyncContext& ctx) {
    using ProfClock = std::chrono::steady_clock;
    std::vector<Slot>& slots = ctx.slots;
    std::vector<PendingUpload>& pendingUploads = ctx.pendingUploads;

    std::vector<bool> uploadOk(pendingUploads.size(), false);
    const ProfClock::time_point tUpload0 = ProfClock::now();
    const size_t submissionCount =
        (pendingUploads.size() + kSceneSlotUploadsPerSubmission - 1) /
        kSceneSlotUploadsPerSubmission;
    if (submissionCount > 1) {
        spdlog::debug("[scene] スロットのアップロード{}件を、{}回に分けます",
                     pendingUploads.size(), submissionCount);
    }
    ctx.app.RunUploadCommandsChunked(
        pendingUploads.size(), kSceneSlotUploadsPerSubmission,
        [&](ID3D12Device* device, DirectX::ResourceUploadBatch& upload, size_t begin, size_t end) {
        for (size_t i = begin; i < end; ++i) {
            const PendingUpload& pu = pendingUploads[i];
            uploadOk[i] = ctx.app.UploadSceneMeshWithBatch(
                device, upload, static_cast<UINT>(pu.slotIndex), pu.geometryKey,
                slots[pu.slotIndex].session.SceneUploadMesh());
        }

        // 時間駆動アニメ(SetAnimation)が再生中に参照するテクスチャを、このスロット
        // 専用のパイプラインへ事前ロードしておく(メッシュアップロードの後に行うこと。
        // MeshPipeline::UploadMeshがテクスチャスロットを初期化するため)。毎フレームの
        // 適用時に未ロードだとフォールバックの同期GPUアップロードが走り、GPU同期
        // ストームになる(PluginRuntimeApplier内の該当コメント参照)。normal/pbrは
        // 持たずbaseのみ。
        //
        // 対象は「スイッチ確定値の下で現在activeなエントリ」と、配置後に値が変わる
        // システムスイッチ(接近判定・カメラ距離LOD)が取りうる値でactiveになるエントリ。
        // 対象範囲の決め方はCollectPreloadTextures(PreloadTextureSet.h)を参照。
        // バッチで描ける車両・情景はここでメッシュを上げない(DeferSlotGpuUpload)ので、ここへ来るのは
        // 常にスロットで描くもの(定義の無い組・DynamicStretchZy など)だけ。先読みする。
        for (size_t i = begin; i < end; ++i) {
            if (!uploadOk[i]) continue;
            const size_t slotIndex = pendingUploads[i].slotIndex;
            rs::render::MeshPipeline& pipeline = ctx.app.ScenePipeline(static_cast<UINT>(slotIndex));
            const PreloadTextureSet preload = PreloadSessionTextures(pipeline, device, upload, slots[slotIndex].session);
            if (preload.animationTextures.empty() && preload.materialTextures.empty()) continue;
            spdlog::debug("[scene] テクスチャ事前ロード: アニメ{}枚 + ChangeTexture{}枚"
                         "(仮定値{}通り{}, 枠上限{}, {})",
                         preload.animationTextures.size(), preload.materialTextures.size(),
                         preload.hypothesisCount, preload.degraded ? "/縮退" : "",
                         kSceneEntityMaxTextures, slots[slotIndex].residency.folderUtf8);
        }
    });
    if (ctx.profileEnabled)
        ctx.profile.uploadMs +=
            std::chrono::duration<double, std::milli>(ProfClock::now() - tUpload0).count();
    // アップロード失敗(まれ: GPUバッファ作成失敗等)は、複数エンティティを1回の
    // バッチにまとめた都合上pop_backでのスロット詰め直しは行わず、単に未使用へ
    // 戻すだけにする(FindFreeSlot()が次回再利用する。slotsを縮めないだけで
    // 正しさには影響しない)。
    for (size_t i = 0; i < pendingUploads.size(); ++i) {
        if (uploadOk[i]) {
            Slot& uploaded = slots[pendingUploads[i].slotIndex];
            uploaded.hasGpuMesh = true;
            // ここで上げたのは組み立てのメッシュ。前の個体が持っていた、定義と行から作ったメッシュの控えは捨てる。
            uploaded.rowMesh = {};
            continue;
        }
        const PendingUpload& pu = pendingUploads[i];
        std::string contentKey = std::move(slots[pu.slotIndex].residency.contentKey);
        SceneSlotPool::ResetSlotKeepingGeneration(slots[pu.slotIndex]);
        slotPool_.MarkEntityFailed(pu.entityId, std::move(contentKey));
    }
}

} // namespace rs::app
