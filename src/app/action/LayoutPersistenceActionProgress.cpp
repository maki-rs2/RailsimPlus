//
// LayoutPersistenceActionProgress.cpp - 読込ジョブの進み具合の取得
//
// 読込ジョブ本体(SceneSlotSynchronizer)に依存するので、LayoutPersistenceAction.cppとは別に置く
// (テストのターゲットはそちらだけを組み立てる)。
//
#include "LayoutPersistenceAction.h"

#include "../scene/SceneRenderer.h"

namespace rs::app {
namespace {
// 進捗全体のうち読込ジョブが占める割合。残りは続きの配置の登録で、終わるまで100%を出さない。
constexpr double kSyncJobProgressShare = 0.9;
} // namespace

LayoutLoadProgress LayoutPersistenceAction::LoadProgress() const {
    LayoutLoadProgress progress;
    progress.jobActive = refs_.sceneRenderer.LoadSettling();
    if (!progress.jobActive) return progress;
    // ジョブの後の配置登録は、仕上げの段階として出す。
    if (!refs_.sceneRenderer.SyncJobActive()) {
        progress.phase = LoadJobPhase::Finalize;
        progress.fraction = kSyncJobProgressShare;
        return progress;
    }
    progress.phase = refs_.sceneRenderer.SyncJobPhase();
    progress.fraction = refs_.sceneRenderer.SyncJobOverallFraction() * kSyncJobProgressShare;
    return progress;
}

} // namespace rs::app
