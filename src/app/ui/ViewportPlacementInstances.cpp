#include "ViewportPlacementInstances.h"

#include "../../platform/EnvironmentVariable.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <spdlog/spdlog.h>

#include "../../core/Math.h"
#include "../../editor/tool/Editor.h"
#include "../../world/scene/ScenePlacement.h"
#include "../../world/scene/SceneRegistry.h"
#include "../../render/resource/AsyncLoader.h"
#include "../gpu/App.h"
#include "../scene/ManualPlacementOverlayApply.h"
#include "../scene/TrackPluginPlacement.h"
#include "../scene/SceneRenderer.h"
#include "../../render/resource/RenderTuning.h"
#include "ViewportPierBatchPlan.h"
#include "ViewportSceneryInstances.h"

namespace rs::app {

namespace {

// 1回の提出にまとめるバッチ数。1フレームの予算内で進める分は、これより細かく刻む。
constexpr size_t kPlacementUploadBatchesPerSubmission = 2;
// 1フレームでバッチのGPU登録に使ってよい時間[ms]。超えたら残りは次のフレームへ回す
// (大規模なレイアウトの読込で、数秒の停止にならないようにする)。
constexpr double kPlacementUploadFrameBudgetMs = 8.0;

using ProfClock = std::chrono::steady_clock;

// item配列と同じ順のバッチ割当て(AddInstance側で再利用する)と、計測用の所要。
struct TrackPluginBatchAssignment {
    // itemごとのバッチキー。空キー=バッチ非対象(後段でスキップ)。
    std::vector<std::string> itemBatchKeys;
    // Pier(橋脚)はローカル原点(y=0)がシャフト下端(地面設置面)なので、
    // 配置時は取付点(レール高さ)ではなく地面(world y=0)へ置く必要がある
    // (AddInstance時にY平行移動を0に潰す。シャフト高さを実高さに連動させたうえで
    // 取付点にy=0を置くと、橋脚がレールからさらに上へ突き出す)。
    std::vector<bool> itemIsPier;
    double findMs = 0.0;
    double worldMs = 0.0;
};

// 自動配置のitemごとにバッチキーを決め、新規バッチに必要なassemblyMeshをpendingへ集める。
// folderUtf8ごとのLoadFolder結果はctx.sceneRenderer側でセッションを跨いでキャッシュされる
// (TryGetTrackPluginAssemblyMesh)ので、編集のたびにこの処理が走っても読込済みのものは
// ディスクから読み直さない。
// Pier(橋脚)はfolderUtf8単独キーではなく「folderUtf8+実際の設置点高さ
// (地面y=0からレール取付点までの距離、0.25m単位に丸め)」をキーにする。
// シャフト高さを固定値にすると橋脚が地面まで届かず宙に浮くため、設置点の
// 高さをキーに含めてアセンブリを作り分ける必要がある(地形メッシュの概念が
// 無くこのエンジンの地面は常にy=0なので、シャフト高さ=設置点のワールドY座標
// でよい)。Pier以外(Pole等)はfolderUtf8単独キーのまま。
void AssignTrackPluginBatches(const EditorViewportContext& ctx,
                              const std::vector<TrackPluginPlacementItem>& trackPluginItems,
                              std::unordered_set<std::string>& trackPluginSeen,
                              std::vector<PendingInstanceBatch>& pending,
                              std::unordered_map<std::string, bool>& batchOk,
                              std::unordered_map<std::string, ModelLights>& batchLights,
                              TrackPluginBatchAssignment& out) {
    rs::editor::Editor& gEditor = ctx.editor;
    out.itemBatchKeys.assign(trackPluginItems.size(), std::string());
    out.itemIsPier.assign(trackPluginItems.size(), false);
    for (size_t i = 0; i < trackPluginItems.size(); ++i) {
        const TrackPluginPlacementItem& item = trackPluginItems[i];
        const ProfClock::time_point tFind0 = ProfClock::now();
        const TrackPluginEntry* entry = ctx.selector.FindTrackPluginEntry(item.folderUtf8);
        out.findMs += std::chrono::duration<double, std::milli>(ProfClock::now() - tFind0).count();
        const bool isPier = entry != nullptr && entry->type == rs::legacy_pi::PluginType::Pier;
        out.itemIsPier[i] = isPier;

        if (!isPier) {
            const std::string key = MakePluginMeshKey(MakePluginSourceKey(item.folderUtf8, ""));
            out.itemBatchKeys[i] = key;
            if (!trackPluginSeen.insert(key).second) continue;
            const rs::render::Mesh* mesh = nullptr;
            if (!ctx.sceneRenderer.TryGetTrackPluginAssemblyMesh(item.folderUtf8, &mesh, &batchLights[key])) {
                batchOk[key] = false;
                continue;
            }
            pending.push_back({key, mesh});
            continue;
        }

        const ProfClock::time_point tWorld0 = ProfClock::now();
        const rs::core::Mat4 world = ResolvePlacementItemWorldMatrix(item, gEditor.graph);
        out.worldMs += std::chrono::duration<double, std::milli>(ProfClock::now() - tWorld0).count();
        const PierBatchPlan plan = ComputePierBatchPlan(item.folderUtf8, entry, world);
        if (plan.skip) {
            out.itemBatchKeys[i].clear(); // 空キー=このitemはバッチ非対象(後段でスキップ)
            continue;
        }
        out.itemBatchKeys[i] = plan.key;
        if (!trackPluginSeen.insert(plan.key).second) continue;
        const rs::render::Mesh* mesh = nullptr;
        if (!ctx.sceneRenderer.TryGetPierAssemblyMesh(item.folderUtf8, plan.roundedHeight,
                                                       &mesh, &batchLights[plan.key])) {
            batchOk[plan.key] = false;
            continue;
        }
        pending.push_back({plan.key, mesh});
    }
}

// 未作成のバッチを1フレームの時間予算の範囲でGPUへ登録する。残りはstateの待ち行列へ入れる
// (次のフレームの続きと、集め直しなしの再開に使う)。全部登録し終えたらtrue。
bool UploadWithinBudget(const EditorViewportContext& ctx, std::vector<PendingInstanceBatch> todo,
                        std::unordered_map<std::string, bool>& batchOk) {
    const ProfClock::time_point start = ProfClock::now();
    size_t done = 0;
    while (done < todo.size()) {
        const double elapsedMs = std::chrono::duration<double, std::milli>(ProfClock::now() - start).count();
        if (done > 0 && elapsedMs >= kPlacementUploadFrameBudgetMs) break;
        const size_t end = std::min(done + kPlacementUploadBatchesPerSubmission, todo.size());
        ctx.app.RunUploadCommandsChunked(
            end - done, end - done,
            [&](ID3D12Device* device, DirectX::ResourceUploadBatch& upload, size_t, size_t) {
                // このサブミッション分のテクスチャを先にまとめて並列デコードする。
                std::vector<std::string> texturePaths;
                StaticDefinitionBatches& definitions = ctx.sceneRenderer.StaticDefinitions();
                rs::render::TrainInstanceBatchManager& definitionBatches = ctx.app.InstanceBatches().DefinitionBatches();
                for (size_t i = done; i < end; ++i) {
                    if (todo[i].byDefinition)
                        definitions.CollectTexturePaths(definitionBatches, todo[i].key, texturePaths);
                    else
                        ctx.app.InstanceBatches().CollectNewBatchTexturePaths(todo[i].key, *todo[i].mesh, texturePaths);
                }
                rs::render::PrefetchImages(texturePaths);
                for (size_t i = done; i < end; ++i) {
                    batchOk[todo[i].key] =
                        todo[i].byDefinition
                            ? definitions.EnsureBatch(device, upload, definitionBatches, todo[i].key) &&
                                  definitionBatches.HasBatch(todo[i].key)
                            : ctx.app.InstanceBatches().EnsureBatch(device, upload, todo[i].key, *todo[i].mesh);
                }
            });
        done = end;
    }
    todo.erase(todo.begin(), todo.begin() + static_cast<std::ptrdiff_t>(done));
    ctx.state.placementUploadQueue = std::move(todo);
    return ctx.state.placementUploadQueue.empty();
}

// pendingのうちGPU側に未作成のバッチを、1フレームの時間予算の範囲でGPUへ登録する。
// 作成済みのバッチはEnsureBatchの実処理にならないので、残りがあって次のフレームから
// やり直しても、登録済みの分を繰り返さない。全部登録し終えたらtrue。
bool UploadPendingBatches(const EditorViewportContext& ctx, const std::vector<PendingInstanceBatch>& pending,
                          std::unordered_map<std::string, bool>& batchOk) {
    std::vector<PendingInstanceBatch> todo;
    for (const PendingInstanceBatch& p : pending) {
        // 定義のバッチは、バッチも使う行の描画資源も作成済みのときだけ飛ばす(作れなかったものは偽のまま)。
        const rs::render::TrainInstanceBatchManager& definitionBatches = ctx.app.InstanceBatches().DefinitionBatches();
        const bool ready = p.byDefinition
            ? !ctx.sceneRenderer.StaticDefinitions().NeedsUpload(ctx.app.InstanceBatches().DefinitionBatches(), p.key)
            : ctx.app.InstanceBatches().HasBatch(p.key);
        if (ready) {
            batchOk[p.key] = !p.byDefinition || definitionBatches.HasBatch(p.key);
        } else {
            todo.push_back(p);
        }
    }
    return UploadWithinBudget(ctx, std::move(todo), batchOk);
}

// 静的メッシュキャッシュ/アセンブリキャッシュの切り詰め。
// 静的メッシュキャッシュの切り詰めはここでだけ行う。この地点は取得した
// `const Mesh*`(pending)を使い終わった後なので、破棄しても宙に浮く
// ポインタが生じない(SceneRenderer::PruneStaticMeshCache参照)。今回の
// リビルドで使ったキーはliveとして残し、上限をわずかに超える規模の
// レイアウトで毎回作り直すスラッシングを避ける。
void PruneRebuildCaches(const EditorViewportContext& ctx,
                        const std::unordered_set<std::string>& trackPluginSeen) {
    std::unordered_set<std::string> liveStaticKeys;
    for (const rs::world::SceneEntity& entity : ctx.sceneRegistry.Entities()) {
        if (entity.category != rs::world::SceneEntityCategory::Scenery) continue;
        const TrackPluginEntry* pierEntry = ctx.selector.FindTrackPluginEntry(entity.folderUtf8);
        if (pierEntry != nullptr && pierEntry->type == rs::legacy_pi::PluginType::Pier)
            continue;  // pierAssemblyCache_側で保護される(trackPluginSeen経由)
        liveStaticKeys.insert(rs::app::SceneRenderer::MakeStaticInstanceKey(
            entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), entity.isSignalModel, entity.definitionFile));
    }
    // 信号プラグインのモデル(SceneRegistry外)のキーも残す。
    for (const rs::world::SceneEntity& entity : ctx.sceneRenderer.SignalModels().Entities()) {
        liveStaticKeys.insert(rs::app::SceneRenderer::MakeStaticInstanceKey(
            entity.folderUtf8, ctx.sceneRegistry.DisplaySwitchOptions(entity), entity.isSignalModel, entity.definitionFile));
    }
    ctx.sceneRenderer.PruneStaticMeshCache(liveStaticKeys);

    // trackPluginAssemblyCache_/pierAssemblyCache_も同様に切り詰める。liveKeysには
    // 上のtrackPluginItemsループで既に構築済みのtrackPluginSeenをそのまま渡す。
    // trackPluginSeenはfolderUtf8単独キー(trackPluginAssemblyCache_用)と
    // folder+丸めた高さの複合キー(pierAssemblyCache_用)が混在した和集合
    // (スーパーセット)だが、これは意図的でバグではない。キー文字列の形式が
    // 構造的に異なる(複合キーは"|"区切りの高さを含む)ため他方のキャッシュの
    // キーと衝突することはなく、「本来evictしてよいエントリを誤って保護し
    // 続ける」方向にしか作用しない(過保護なだけで、生きているはずのエントリを
    // 誤って破棄することは無い)。専用の集合に分割する必要はない。
    ctx.sceneRenderer.PruneTrackPluginAssemblyCache(trackPluginSeen);
    ctx.sceneRenderer.PrunePierAssemblyCache(trackPluginSeen);
}

// 割当て済みのキーへ自動配置のインスタンスを登録する。
void AddTrackPluginInstances(const EditorViewportContext& ctx,
                             const std::vector<TrackPluginPlacementItem>& trackPluginItems,
                             const TrackPluginBatchAssignment& assignment,
                             const std::unordered_map<std::string, bool>& batchOk,
                             const std::unordered_map<std::string, ModelLights>& batchLights) {
    rs::editor::Editor& gEditor = ctx.editor;
    const rs::render::LocalLightTuning tuning =
        rs::render::LocalLightTuningFrom(rs::render::RenderTuning::Embedded());
    TrackLightList& lights = ctx.sceneRenderer.TrackLightSources().placements;
    for (size_t i = 0; i < trackPluginItems.size(); ++i) {
        const std::string& batchKey = assignment.itemBatchKeys[i];
        if (batchKey.empty()) continue; // buildMinAlt未満でスキップされたPier
        const auto it = batchOk.find(batchKey);
        if (it == batchOk.end() || !it->second) continue;
        const TrackPluginPlacementItem& item = trackPluginItems[i];
        rs::core::Mat4 world = ResolvePlacementItemWorldMatrix(item, gEditor.graph);
        // Pierのローカル原点はシャフト下端(地面)なので、Y平行移動は取付点の
        // 高さではなく地面(0)にする(シャフトはローカルy=0→heightMで既に
        // 取付点の高さまで押し出し済み)。
        if (assignment.itemIsPier[i]) ZeroPierWorldY(world);
        ctx.app.InstanceBatches().AddInstance(batchKey, world.m);
        AppendBatchLights(batchLights, batchKey, world, tuning, lights);
    }
}

} // namespace

// 離散配置(Pier/Pole/Scenery)のGPUインスタンスバッチ反映(自動配置+手動オーバーレイ適用後の
// 一覧をInstanceBatchManagerへ登録し、placementCache/ピッキング用キャッシュも更新する)。
bool RebuildDiscretePlacementInstances(const EditorViewportContext& ctx) {
    rs::editor::Editor& gEditor = ctx.editor;

    // [switchprof] 計測専用。RS_PROFILE_LOAD
    // 指定時のみ、この関数全体の所要と処理規模を1行で出す。getenvは1回だけ読む。
    const bool kProfileSwitch = rs::platform::LoadProfileEnabled();
    const ProfClock::time_point tRebuild0 = ProfClock::now();

    // 離散配置(Pier/Pole): GPUインスタンスバッチへ反映する。SceneRegistry経由の
    // 「1配置=1描画」だと配置数分の個別ドローコール+毎フレームのパートワールド
    // 再計算が発生して重い。RecordOpaqueはFrameRenderer::Render内で毎フレーム
    // 自動的に呼ばれるため、
    // revision変化時に配置(instances)だけ全件再構築する。バッチ自体(basePath単位の
    // GPUジオメトリ/テクスチャ)はClearAll()せず、ClearInstances()+Prune()で
    // 使われなくなったものだけをGCする。ClearAll()にすると無関係な既存バッチまで
    // 含め編集のたびに全ジオメトリ/テクスチャをGPUへ再送することになり、レール
    // 1本の編集でも数百バッチ分の再アップロードが走って固まる。
    // 自動配置(離散=Pier/Pole)を導出し、手動オーバーレイ(個別削除/手動追加)を
    // 後段適用する。
    // [switchprof] 段階別の内訳(計測専用。RS_PROFILE_LOAD指定時のみ意味を持つ)。
    double profCollectMs = 0.0, profMeshMs = 0.0, profUploadMs = 0.0, profAddMs = 0.0;
    const ProfClock::time_point tCollect0 = ProfClock::now();

    std::vector<TrackPluginPlacementItem> rawItems =
        CollectTrackPluginPlacements(ctx.selector.TrackPluginEntries(), gEditor.graph);
    std::vector<TrackPluginPlacementItem> trackPluginItems =
        ApplyOverlayToItems(rawItems, gEditor.manualOverlay);
    profCollectMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tCollect0).count();
    // 個別ピッキング用キャッシュ。rebuild時のみ更新し、他フレームは
    // 直近の内容を保持する(数千件規模でも1クリック/1フレームのO(N)走査で足りる
    // ため、空間索引等は導入しない)。
    // 軌道に載らない柱(worldPlacement付き)は入れない。選択・ドラッグ・ピッキングは
    // edgeとsで項目を指す前提で、Nil edgeとs=0が「未選択」の状態と一致してしまうため。
    ctx.placementCache.clear();
    std::copy_if(trackPluginItems.begin(), trackPluginItems.end(),
                 std::back_inserter(ctx.placementCache),
                 [](const TrackPluginPlacementItem& item) { return !item.worldPlacement.has_value(); });

    // 新規バッチに必要なassemblyMesh(CPU側)を先に全件揃えてから、GPUアップロードは
    // 最後に1回のRunUploadCommands(Begin/End/waitが1回だけ)へまとめる。
    // 新規バッチ1件ごとにRunUploadCommandsを呼ぶと、バッチ数が多いレイアウト
    // (情景の大量配置。switchOptionsを含むキーはfolder単独よりさらに細分化される)
    // では同期GPU待ちが数百回連続し、1フレームの処理時間がドライバのTDRタイム
    // アウトを超えてDXGI device lost(hung)を起こす。
    using PendingBatch = PendingInstanceBatch;
    std::vector<PendingBatch> pending;
    const ProfClock::time_point tMesh0 = ProfClock::now();
    double profRailLoopMs = 0.0;
    int    profSceneryBatches = 0;
    std::unordered_map<std::string, bool> batchOk; // key -> EnsureBatch成否(未判定分は含まない)

    std::unordered_set<std::string> trackPluginSeen;
    TrackPluginBatchAssignment assignment;
    std::unordered_map<std::string, ModelLights> batchLights; // key -> 架線柱・橋脚の光源の元
    AssignTrackPluginBatches(ctx, trackPluginItems, trackPluginSeen, pending, batchOk, batchLights, assignment);


    // 個別配置物(.rs2のStruct/Station/Pole/Pier標準配置、SceneRegistry
    // category==Scenery): 静的判定(PluginSession::IsFullyStatic)を通るものだけ
    // 同じInstanceBatchManagerへ合流させる。合流させないと、大規模レイアウトでは
    // 千件規模の配置の大半がSceneRegistryのスロット上限を超えて非表示になる。
    // スイッチ/可動部/時間経過アニメを持つプラグインは判定を通らずSceneRegistry
    // 側に残る=SceneRenderer::Syncが引き続き処理する。
    // folder単独ではなくfolder+スイッチ確定値をバッチキーにする: 同じフォルダでも
    // .rs2のSwitchOptionが異なれば(コンビニのブランド違い等)見た目が変わるため、
    // 同一バッチへ合流させると常に先勝ちの1状態へ潰れてしまう
    // (PluginSession::ApplySwitchOptionsAndBake参照)。
    profRailLoopMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tMesh0).count();
    // バンド管理(_CAMDIST参照の静的配置)は毎回登録し直す。リビルド後の積み直しは
    // この関数の最後のApplyBandedStaticInstancesで行う。
    const ProfClock::time_point tReset0 = ProfClock::now();
    ctx.sceneRenderer.BandedStaticInstances().Reset();
    ctx.sceneRenderer.StaticDefinitions().Reset();
    const ProfClock::time_point tCollectScenery0 = ProfClock::now();
    BandedGroupIndexMap bandedGroups;
    CollectSceneryBatches(ctx, trackPluginSeen, pending, batchLights, bandedGroups, profSceneryBatches);
    const double profResetMs = std::chrono::duration<double, std::milli>(tCollectScenery0 - tReset0).count();
    const double profCollectSceneryMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tCollectScenery0).count();

    // ここまでのpendingが「今回のリビルドで実際に必要なバッチキーの全集合」
    // なので、これを使って不要バッチをGCしてから配置をゼロクリアする
    // (Prune→ClearInstancesの順。ClearInstances()はEnsureBatchで残る/新設
    // されるバッチの配置数を0に戻すだけで、ジオメトリ/テクスチャの再アップロードは
    // 発生しない=既存バッチはEnsureBatch内でno-op)。
    profMeshMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tMesh0).count();
    const ProfClock::time_point tUpload0 = ProfClock::now();
    // 全バッチのGPU登録は1フレームの予算で終わらないことがある。終わらなければ、配置の反映は
    // 全部そろうフレームまで見送る(それまでは前の配置を描き続け、次のフレームに呼び直される)。
    if (!UploadPendingBatches(ctx, pending, batchOk)) return false;

    // ここまでのpendingが今回のリビルドで必要なバッチキーの全集合なので、使われなくなった
    // バッチをGCしてから配置をゼロクリアする(Prune→ClearInstancesの順)。
    std::unordered_set<std::string> liveBatchKeys;
    for (const PendingBatch& p : pending) liveBatchKeys.insert(p.key);
    ctx.app.InstanceBatches().Prune(liveBatchKeys);
    ctx.app.InstanceBatches().ClearInstances();

    profUploadMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tUpload0).count();
    const ProfClock::time_point tAdd0 = ProfClock::now();

    // 光源の一覧は、配置と同じここで入れ替える(登録が終わらないフレームは前の一覧のまま)。
    ctx.sceneRenderer.TrackLightSources().placements.Clear();
    AddTrackPluginInstances(ctx, trackPluginItems, assignment, batchOk, batchLights);
    if (!trackPluginItems.empty()) {
        spdlog::debug("[track_plugin] 配置{}件を{}バッチでインスタンス化しました",
                    ctx.app.InstanceBatches().TotalInstanceCount(),
                    ctx.app.InstanceBatches().BatchCount());
    }

    const ProfClock::time_point tScenery0 = ProfClock::now();
    const int sceneryInstancedCount = AddSceneryInstances(ctx, batchOk, batchLights, bandedGroups);
    const double profAddSceneryMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tScenery0).count();
    if (sceneryInstancedCount > 0) {
        spdlog::debug("[scenery] 配置{}件をインスタンス化しました(バッチ合計={})",
                    sceneryInstancedCount, ctx.app.InstanceBatches().BatchCount());
    }
    // 上で全消去したので、バンド管理の配置をここで積み直す(次のフレームまで待つと
    // _CAMDIST参照の配置が1フレーム消える)。
    const ProfClock::time_point tBanded0 = ProfClock::now();
    ctx.sceneRenderer.ApplyBandedStaticInstances(ctx.app);
    ctx.sceneRenderer.StaticDefinitions().FinishFullRebuild();
    const double profBandedMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tBanded0).count();

    PruneRebuildCaches(ctx, trackPluginSeen);
    const TrackLightList& placementLights = ctx.sceneRenderer.TrackLightSources().placements;
    spdlog::debug("[local_light] 架線柱と橋脚の自己発光の光源 {}件、灯具 {}件", placementLights.emissive.size(),
                  placementLights.lamps.size());

    if (kProfileSwitch) {
        const StaticDefinitionBatches::Stats stats = ctx.sceneRenderer.StaticDefinitions().TakeStats();
        spdlog::info("[switchprof] instRebuildScenery reset={:.2f}ms collect={:.2f}ms upload={:.2f}ms addScenery={:.2f}ms "
                     "bandedApply={:.2f}ms rowResourcesBuilt={} rowResourcesCarried={}",
                     profResetMs, profCollectSceneryMs, profUploadMs, profAddSceneryMs, profBandedMs,
                     stats.rowResourcesBuilt, stats.rowResourcesCarried);
        profAddMs = std::chrono::duration<double, std::milli>(ProfClock::now() - tAdd0).count();
        const double rebuildMs =
            std::chrono::duration<double, std::milli>(ProfClock::now() - tRebuild0).count();
        spdlog::info(
            "[switchprof] instRebuild={:.1f}ms (collect={:.1f} mesh={:.1f}[rail={:.1f} "
            "scenery={:.1f}/keys={}/cache={}] find={:.1f} world={:.1f} upload={:.1f} "
            "add={:.1f}) placements={} batches={}",
            rebuildMs, profCollectMs, profMeshMs, profRailLoopMs, profMeshMs - profRailLoopMs,
            profSceneryBatches, ctx.sceneRenderer.StaticClassCacheSize(), assignment.findMs,
            assignment.worldMs, profUploadMs, profAddMs,
            ctx.app.InstanceBatches().TotalInstanceCount(),
            ctx.app.InstanceBatches().BatchCount());
    }
    return true;
}

bool ContinuePlacementUpload(const EditorViewportContext& ctx) {
    std::vector<PendingInstanceBatch> queue = std::move(ctx.state.placementUploadQueue);
    std::unordered_map<std::string, bool> batchOk;
    return UploadWithinBudget(ctx, std::move(queue), batchOk);
}

} // namespace rs::app
