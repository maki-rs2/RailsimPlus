//
// SwitchFlipSmokeDriver.h - --switch-flip-smoke: 「スイッチ変更→スロット再利用経路」の回帰検証
//
// 60フレーム目以降、20フレームおきに計5回スロット経路のSceneryエンティティの
// スイッチ値を変更する(SceneRenderer::Syncパス2のparkedスロット再利用を反復して
// 踏ませる)。この経路はGUIでスイッチを変更したときにしか通らず、通常の--smokeでは
// 一度も実行されないため、ヘッドレスで踏ませる手段が無いと回帰を検出できない。
// この経路はGPUリソースの解放漏れがデバイス喪失につながるため、
// ずっと残す回帰テストにする(GUI自動操作の代わりにCLIで再現する)。
//
// 車両(スロットを持つ個体で、選択肢が2つ以上のスイッチを持つもの)も同じフレームで
// 切り替え、切替の2フレーム後に、スロット番号・世代・上げ直しの回数などを出す。
// 奇数回目の切替では、前後数フレームだけ車両のスロットをハイライト状態にする
// (UIで車両を選んでスイッチを変える流れ。ハイライト中の車両はバッチで描かれない)。
//
#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "../../world/alignment/Guid.h"

namespace rs::world {
class SceneRegistry;
}

namespace rs::app {

class App;
class SceneRenderer;

class SwitchFlipSmokeDriver {
public:
    // active: state.cli.switchFlipSmokeFrames > 0 (呼び出し側で判定して渡す)。
    explicit SwitchFlipSmokeDriver(bool active) : active_(active) {}

    bool Active() const { return active_; }

    int FlipCount() const { return switchFlipNextIndex_; }

    // スイッチ反映Syncの所要時間(=ユーザーが体感する引っかかり)を、変更した次の
    // フレームでだけ実測して出す。改善の可否を目視の体感ではなく数値で判定するため
    // (切替は変更フレームのSyncの後に行うので反映は次フレーム)。
    void MaybeLogMeasuredSync(int frame, double syncMs);

    // スロット経路Sceneryと車両のスイッチ値をGUI操作を模して変更する。
    void MaybeFlip(int frame, rs::world::SceneRegistry& sceneRegistry, SceneRenderer& sceneRenderer,
                   App& app);

    // 毎フレーム呼ぶ。車両のハイライトを前後数フレームだけ立て、切替の2フレーム後に結果を出す。
    // 静的バッチで描く個体と信号の切替の結果(次のフレームの所要・新しく作ったバッチ・同期アップロードの回数)も出す。
    // 静的の結果を出したあとは、差分更新で積んだ配置数をいったん控え、同じ個体の置換で全再構築を起こして、
    // 全再構築の結果と見比べる(違えば RESULT: FAIL を出す)。placementPending は離散配置の登録が途中かどうか。
    void TickCarProbe(int frame, SceneRenderer& sceneRenderer, rs::world::SceneRegistry& sceneRegistry, App& app,
                      bool placementPending);

private:
    // 切替前のスロットの状態(切替の2フレーム後の状態と並べて出す)。
    struct CarBefore {
        bool hasSlot = false;
        unsigned slotIndex = 0;
        unsigned long long generation = 0;
        unsigned uploadCount = 0;
    };

    void PickCarTarget(int frame, SceneRenderer& sceneRenderer, rs::world::SceneRegistry& sceneRegistry);
    void FlipCar(int frame, rs::world::SceneRegistry& sceneRegistry, SceneRenderer& sceneRenderer, App& app);
    // 静的バッチで描く個体(信号のモデルを含む)のスイッチを、別の組になる値へ切り替える。
    void FlipStatic(int frame, rs::world::SceneRegistry& sceneRegistry, SceneRenderer& sceneRenderer, App& app);
    void LogStaticResult(int frame, double sinceLastMs, App& app);
    // 差分更新のあとの静的バッチの配置数を控え、全再構築を起こす(対象が無ければ何もしない)。
    void StartFullRebuildCheck(int frame, rs::world::SceneRegistry& sceneRegistry, App& app);
    // 全再構築が終わったら、控えた配置数と見比べて PASS/FAIL を出す。
    void FinishFullRebuildCheck(int frame, App& app, bool placementPending);

    // 静的バッチで切り替える対象。guid が無効なら未選定。信号のモデルは運行の上書きの層へ書く。
    struct StaticTarget {
        rs::world::Guid id = rs::world::NilGuid();
        bool searched = false;
        bool signal = false;
    };
    // 切替前のカウンタ(切替の2フレーム後の値と並べて出す)。
    struct StaticBefore {
        unsigned long long createdBatches = 0;
        unsigned long long uploads = 0;
        unsigned long long waitedUploads = 0;
    };
    StaticTarget staticTargets_[2]; // 0=SceneRegistryの個体、1=信号のモデル
    int staticResultFrame_ = -1;    // 結果を出すフレーム(-1=なし)
    int staticFlipIndex_ = -1;
    int staticFlipCount_ = 0;       // この切替で実際に値を書いた対象の数
    double staticNextFrameMs_ = 0.0; // 切替の次のフレームの所要
    StaticBefore staticBefore_;
    // 差分更新のあとと全再構築のあとの、静的バッチのキーごとの配置数を見比べる。
    std::map<std::string, size_t> diffInstanceCounts_;
    int rebuildCheckFrame_ = -1;       // 全再構築を起こしたフレーム(-1=照合中でない)
    int rebuildCheckFlipIndex_ = -1;   // 起こした時点の切替の回数(間に別の切替が入ったら照合しない)
    bool active_ = false;
    int switchFlipNextIndex_ = 0;
    rs::world::Guid switchFlipEntityId_ = rs::world::NilGuid();  // 選定済みターゲットのSceneEntity::guid
    std::string switchFlipFolderUtf8_;
    std::vector<size_t> switchFlipSwitchIndices_; // entries.size()>=2 のスイッチのindex一覧
    int switchFlipMeasureFrame_ = -1;             // 切替反映Syncを実測するフレーム(-1=なし)

    rs::world::Guid carFlipEntityId_ = rs::world::NilGuid(); // 選定済みの車両のSceneEntity::guid
    std::string carFlipFolderUtf8_;
    std::vector<size_t> carFlipSwitchIndices_;
    bool carTargetSearched_ = false;
    int carResultFrame_ = -1;       // 切替結果を出すフレーム(-1=なし)
    int carFlipIndex_ = -1;         // 結果を出す切替の番号
    CarBefore carBefore_;
    double lastProbeSeconds_ = 0.0; // 前回TickCarProbeを呼んだ時刻(フレーム時間の実測用)
    bool carHighlightOn_ = false;
};

} // namespace rs::app
