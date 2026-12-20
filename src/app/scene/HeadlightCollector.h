//
// HeadlightCollector.h - 描く灯具(Headlight)と、まわりを照らす自己発光の面の光を、シーンの全スロットから集める
//
// 音源の収集(PlacedSoundRequestCollector)と同じ形。発動条件(If/Else/ApplySwitch)が偽の灯具と、
// ワールド位置をまだ求めていない灯具は含めない。フレアのスタイル(FlareStyle)は、灯具の定義の内容ごとに
// 初めて見たときに1回だけ作って共有する(画像のスロットは台帳 FlareTextureSlots から割り当てる)。
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../render/effects/HeadlightFlare.h"
#include "../../render/effects/LocalLight.h"
#include "../plugin_session/FlareTextureSlots.h"
#include "EmissiveSource.h"
#include "SceneSlotPool.h"
#include "SlotBatchRow.h"
#include "StaticHeadlightRoster.h"
#include "TrackLightSources.h"
#include "../../core/Math.h"
#include "../../world/alignment/Guid.h"

namespace rs::world {
struct TrackGraph;
} // namespace rs::world

namespace rs::world { struct SceneEntity; }

namespace rs::app {

struct PluginSession;

// 静的バッチで描く個体(信号のモデルを含む)の灯具の入力。roster の個体を findEntity で引き、配置をグラフで解決する。
struct StaticHeadlightSource {
    const StaticHeadlightRoster* roster = nullptr;
    const rs::world::TrackGraph* graph = nullptr;
    // 線路系の配置の光源(作り直しのときにワールド座標で作ったもの)。無ければ nullptr。
    const TrackLights* trackLights = nullptr;
    // 個体IDから個体を引く。signalModel が真なら信号のモデル、偽なら SceneRegistry の個体。無ければ nullptr。
    std::function<const rs::world::SceneEntity*(const rs::world::Guid& entityId, bool signalModel)> findEntity;
    // 灯具の組(共有状態×_CAMDISTの距離の区分)を選ぶ入力。静的バッチの個体の切り替えと同じ値を渡す。
    rs::world::SceneSharedSwitchValues sharedState;
    bool hasView = false;  // 偽なら視点が未設定で、距離の区分は0として扱う
    float eye[3] = {0.0f, 0.0f, 0.0f};
    float fovYRadians = 0.0f;
};

// 1フレームに集めた光。灯具はレンズフレアと照らす光の両方に、自己発光の面は照らす光だけに使う。
struct CollectedLights {
    std::vector<rs::render::HeadlightLight> headlights;
    std::vector<rs::render::LocalLight> emissive;
};

class HeadlightCollector {
public:
    // slots の使用中のスロット(編成車両はスナップショットが確立したもの)と、
    // staticSource の静的バッチで描いている個体(無ければ roster が nullptr)と線路系の配置の灯具と自己発光の面の光を集める。
    // 自己発光の面の光は調整値(RenderTuning の localLight*)で換算し、localLights(ユーザー設定)か調整値の
    // 有効の指定が偽なら集めない。新しいスタイルの画像は pass へ上げる(描画スレッドの外から呼ぶこと)。
    CollectedLights Collect(const std::vector<SceneSlotPool::Slot>& slots, const StaticHeadlightSource& staticSource,
                            bool localLights, FlareTextureSlots& textureSlots, rs::render::LensFlarePass& pass);

private:
    // ownerKey は灯具の持ち主(スロット・個体)ごとの値。灯具の添字と合わせて HeadlightLight::key にする。
    void AppendSession(const PluginSession& session, std::uint64_t ownerKey, FlareTextureSlots& textureSlots,
                       std::vector<rs::render::HeadlightLight>& out);
    void AppendStatic(const StaticHeadlightSource& source, const rs::render::LocalLightTuning& tuning,
                      FlareTextureSlots& textureSlots, CollectedLights& out);
    void AppendTrack(const TrackLightList& list, const StaticHeadlightSource& view,
                     const rs::render::LocalLightTuning& tuning, FlareTextureSlots& textureSlots, CollectedLights& out);
    // 灯具1件を描く光源にする。スタイルは定義の内容ごとに共有する。
    rs::render::HeadlightLight MakeLight(const HeadlightAttachment& attachment, const rs::core::Vec3& position,
                                         const rs::core::Vec3& direction, std::uint64_t key,
                                         FlareTextureSlots& textureSlots);

    // styleKey ごとの共有スタイル。一度作ったら解放しない(定義の内容ごとに1つで、小さい)。
    std::unordered_map<std::string, std::shared_ptr<const rs::render::FlareStyle>> styles_;

    // フレームの中だけ使う作業用の配列(確保をフレームとスロットごとにしないよう、持ち続ける)。
    struct Scratch {
        std::vector<rs::core::Mat4> partWorlds;     // スロットの部品の行列
        std::vector<std::uint8_t> nearClusters;     // まとまりの中心がカメラから送る距離の内側か
        std::vector<EmissiveSource> sources;        // 光源の元(ワールド座標)
        std::vector<rs::core::Vec3> headlightPositions;  // 同じ持ち主の灯具の位置
    };
    Scratch scratch_;
};

}  // namespace rs::app
