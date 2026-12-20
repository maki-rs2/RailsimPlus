//
// ViewFacing.h - カメラ・光の方を向く静的配置の、向きの中心の指定と行列
//
// 描くパーツが全部、1つのパーツ(向きの中心)に固定されたまま向きを変える焼き込みは、静的なまとめ描きに
// 載せられる。焼いたメッシュ(配置の座標系、基準姿勢が恒等のときの形)に、基準姿勢から作る行列を掛ける。
//
#pragma once

#include <string>
#include <vector>

#include "../../core/Math.h"
#include "../../plugins/load/runtime/LabeledFrameResolver.h"
#include "../../plugins/schema/PartCustomizerSchema.h"
#include "../../render/mesh/Mesh.h"

namespace rs::app {

struct ViewFacing {
    rs::legacy_pi::Joint3DRef joint;          // 向きの中心の取り付け指定
    SystemFrameMember dirFrame = nullptr;     // dirLink がカメラか光なら、その基準姿勢
    SystemFrameMember upFrame = nullptr;      // upLink も同じ
    // 取り付け指定の参照先のうち、基準姿勢でないものの焼いたときの行列。
    rs::core::Mat4 target = rs::core::Mat4::Identity();
    rs::core::Mat4 dir = rs::core::Mat4::Identity();
    rs::core::Mat4 up = rs::core::Mat4::Identity();
    rs::core::Mat4 inverseBaked = rs::core::Mat4::Identity(); // 焼いたときの取り付け行列の逆行列
    rs::core::Vec3 pivot{};                                   // 焼いたメッシュの中の、回しても動かない点
    bool tilts = false;                                       // 鉛直の軸まわり以外にも回るか

    bool Uses(SystemFrameMember frame) const { return dirFrame == frame || upFrame == frame; }
};

// part の取り付け指定が基準姿勢を向きにだけ使うなら、中心の指定を作って真を返す。bakedWorlds は
// 基準姿勢が恒等のときの全パーツの行列、labels はパーツ名(同じ並び)。
bool MakeViewFacing(const rs::legacy_pi::Joint3DRef& joint, const std::vector<std::string>& labels,
                    const std::vector<rs::core::Mat4>& bakedWorlds, ViewFacing& out);

// 焼いたメッシュへ掛けて、frames(配置の座標系の基準姿勢)の向きにする行列。
rs::core::Mat4 ViewFacingRotation(const ViewFacing& facing, const SystemJointFrames& frames);

// 1配置の行列。world はワールドの基準姿勢、inversePlacement は placement の逆行列。
rs::core::Mat4 ViewFacingWorld(const ViewFacing& facing, const SystemJointFrames& world,
                               const rs::core::Mat4& placement, const rs::core::Mat4& inversePlacement);

bool SameViewFacing(const ViewFacing& a, const ViewFacing& b);

// 向きの中心から点までの距離の2乗(鉛直の軸まわりにしか回らないなら、高さは見ない)。
float FacingDistanceSquared(const ViewFacing& facing, const float position[3]);

// 範囲を、向きを変えても収まる大きさへ広げる(選択の当たり判定用)。radiusSquared は、中心から最も遠い
// 頂点までの FacingDistanceSquared。
void ExpandFacingBounds(const ViewFacing& facing, float radiusSquared, float aabbMin[3], float aabbMax[3]);

// メッシュの頂点から radiusSquared を求めて、メッシュの範囲を広げる。
void ExpandFacingBounds(const ViewFacing& facing, rs::render::Mesh& mesh);

} // namespace rs::app
