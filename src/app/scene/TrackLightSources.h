//
// TrackLightSources.h - 線路系の配置(反復モデル・架線のハンガー・架線柱・橋脚)の灯具と自己発光の面の光源
//
// これらは線路や配置を作り直すまで動かず、材質も変わらないので、作り直しのときにワールド座標の光源を作って一覧に持つ。
// 毎フレームの収集(HeadlightCollector)は、一覧から選んで足すだけにする。
//
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../core/Math.h"
#include "../../render/effects/LocalLight.h"
#include "../../render/mesh/Mesh.h"
#include "EmissiveSource.h"
#include "StaticHeadlight.h"

namespace rs::app {

// モデル1つぶんの光源の元(モデルの座標)。どちらも無ければ nullptr。
struct ModelLights {
    std::shared_ptr<const EmissiveSourceSet> emissive;
    std::shared_ptr<const std::vector<StaticHeadlight>> headlights;
};

// 線路系の灯具1件(ワールド座標)。
struct TrackLamp {
    HeadlightAttachment attachment;
    rs::core::Vec3 position;
    rs::core::Vec3 direction;
};

// 作り直しの単位1つぶんの光源。keyBase は自己発光の面の光と灯具のキーを、一覧の間で重ねないための値。
struct TrackLightList {
    std::uint64_t keyBase = 0;
    std::vector<rs::render::LocalLight> emissive;
    std::vector<TrackLamp> lamps;

    void Clear() {
        emissive.clear();
        lamps.clear();
    }
};

// lights を world(拡大を持たない配置の行列)で置いて list へ足す。灯具のすぐ近くの自己発光の面は足さない。
void AppendPlacedLights(const ModelLights& lights, const rs::core::Mat4& world,
                        const rs::render::LocalLightTuning& tuning, TrackLightList& list);

// モデルファイルをそのまま置く配置(反復モデル・ハンガー)の、自己発光の面の光源の元。モデルと拡大率ごとに1回だけ作る。
class ModelEmissiveCache {
public:
    // mesh は拡大前のモデル。自己発光の材質が無ければ、画像を読まずに nullptr を返す。
    std::shared_ptr<const EmissiveSourceSet> Get(const std::string& modelPathUtf8, const rs::render::Mesh& mesh,
                                                 float scale);
    // プラグインの読込結果の世代が変わったら、作った結果を捨てる。
    void RefreshGeneration(std::uint64_t generation);

private:
    std::uint64_t generation_ = 0;
    std::unordered_map<std::string, std::shared_ptr<const EmissiveSourceSet>> sets_;
};

// 線路系の光源の全体。作り直しの入口が2つあるので、一覧も分けて持つ。
struct TrackLights {
    TrackLightList extruded{0x200000000ull, {}, {}};    // 線路の押し出しと架線の再構築で作り直す
    TrackLightList placements{0x300000000ull, {}, {}};  // 離散配置(架線柱・橋脚)の再構築で作り直す
    ModelEmissiveCache models;
};

} // namespace rs::app
