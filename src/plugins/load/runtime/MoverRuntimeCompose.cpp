#include "MoverRuntime.h"

#include "../../../core/Epsilon.h"

#include <cmath>
#include <cstring>
#include <numbers>
#include <string>

namespace rs::legacy_plugin {

using rs::legacy_pi::StaticCustomizer;

namespace {

// 軸まわりの回転行列(row-major, row-vector)。ゼロ軸は省略時の Z 軸にする。
rs::core::Mat4 AxisAngleRotation(double x, double y, double z, double rad) {
    const double length = std::sqrt(x * x + y * y + z * z);
    if (length < rs::core::kNormalizeLengthEps) { x = 0; y = 0; z = 1; }
    else { x /= length; y /= length; z /= length; }
    const double c = std::cos(rad), s = std::sin(rad), t = 1.0 - c;
    return {{static_cast<float>(t * x * x + c), static_cast<float>(t * x * y + s * z), static_cast<float>(t * x * z - s * y), 0,
             static_cast<float>(t * x * y - s * z), static_cast<float>(t * y * y + c), static_cast<float>(t * y * z + s * x), 0,
             static_cast<float>(t * x * z + s * y), static_cast<float>(t * y * z - s * x), static_cast<float>(t * z * z + c), 0,
             0, 0, 0, 1}};
}

rs::core::Mat4 Translation(float x, float y, float z) {
    rs::core::Mat4 m = rs::core::Mat4::Identity();
    m.m[12] = x; m.m[13] = y; m.m[14] = z;
    return m;
}

} // namespace

rs::core::Mat4 PartMoverRuntime::ComposeTrackingItem(const StaticCustomizer& item, double ratio,
    const rs::core::Mat4& local, const rs::core::Mat4& base,
    const TrackingTargetTable* targets, const rs::core::Mat4* placementToWorld) const {
    const bool isMove = item.kind == StaticCustomizer::Kind::TrackingMove;
    const std::string* id = nullptr;
    if (isMove && item.trackingIndex < trackingMoves_.size()) id = &trackingMoves_[item.trackingIndex].trackingId;
    if (!isMove && item.trackingIndex < trackingRotations_.size()) id = &trackingRotations_[item.trackingIndex].trackingId;
    const std::vector<TrackingSegment>* segments = nullptr;
    if (id && targets && placementToWorld) {
        const TrackingTargetTable::const_iterator target = targets->find(*id);
        if (target != targets->end()) segments = &target->second;
    }
    const TrackingWorldMatrix world = segments ? ComposeTrackingWorld(local, base, *placementToWorld) : TrackingWorldMatrix{};
    if (isMove) {
        const rs::core::DVec3 displacement = segments
            ? SolveTrackingMove(world, trackingMoves_[item.trackingIndex], *segments).displacement
            : rs::core::DVec3{item.dispX, item.dispY, item.dispZ};
        return Translation(static_cast<float>(ratio * displacement.x),
                           static_cast<float>(ratio * displacement.y), static_cast<float>(ratio * displacement.z));
    }
    if (!id) return rs::core::Mat4::Identity();
    const rs::legacy_pi::TrackingRotationCustomizer& rotation = trackingRotations_[item.trackingIndex];
    const TrackingRotationResult result = segments ? SolveTrackingRotation(world, rotation, *segments)
        : TrackingRotationResult{false, rotation.rotationAngleRad, {}};
    if (result.found && rotation.sliderHalfRange < 0.0f) return ComposeTrackingDirection(world, result.direction, ratio);
    return AxisAngleRotation(rotation.rotationAxis[0], rotation.rotationAxis[1], rotation.rotationAxis[2], ratio * result.angleRad);
}

void PartMoverRuntime::ComposeLocal(float out[16], const rs::core::Mat4& base,
                                   const TrackingTargetTable* targets,
                                   const rs::core::Mat4* placementToWorld) {
    if (!localDirty_ && !(HasTrackingMoves() && !Settled())) {
        std::memcpy(out, cachedLocal_.m, sizeof(cachedLocal_.m));
        return;
    }
    rs::core::Mat4 acc = rs::core::Mat4::Identity();
    for (size_t g = 0; g < groups_.size(); ++g) {
        const std::vector<StaticCustomizer>& items = groups_[g].items;
        const std::vector<MoverItemState>& states = itemStates_[g];
        for (size_t i = 0; i < items.size(); ++i) {
            // 位相0の Move/Rotate は単位行列(緩急表も0で0を返す)なので、掛け算を飛ばす。
            if (states[i].usesPhase && states[i].phase == 0.0f) continue;
            const StaticCustomizer& c = items[i];
            float phase = states[i].usesPhase ? EasedPhase(g, i, states[i].phase) : states[i].phase;
            rs::core::Mat4 m;
            if (c.kind == StaticCustomizer::Kind::Move) {
                m = Translation(phase * c.dispX, phase * c.dispY, phase * c.dispZ);
            } else if (IsTracking(c.kind)) {
                m = ComposeTrackingItem(c, phase, acc, base, targets, placementToWorld);
            } else if (c.kind == StaticCustomizer::Kind::DynamicRotate) {
                m = AxisAngleRotation(c.axisX, c.axisY, c.axisZ, states[i].angleDeg * std::numbers::pi / 180.0);
            } else if (c.kind == StaticCustomizer::Kind::AnalogClock) {
                // RailSim II の obj->RotZ 相当。RotationAxis指定は無くローカルZ軸固定。
                m = AxisAngleRotation(0.0, 0.0, 1.0, states[i].angleDeg * std::numbers::pi / 180.0);
            } else {
                m = AxisAngleRotation(c.axisX, c.axisY, c.axisZ, static_cast<double>(phase) * c.angleDeg * std::numbers::pi / 180.0);
            }
            // 宣言順の最後の項目ほど自パーツのローカル原点に近い側(=先に適用)。
            // 例: StaticMove→StaticRotation の宣言順では、まずRotationが自パーツ原点まわりに掛かり、その後にMoveが
            // (回転済みの姿勢とは無関係な)固定方向オフセットとして加わる。
            // 逆順(acc=mul(acc,m)、先にMove・後でRotateが全体を原点
            // まわりに振る)ではRailSim IIと符号が逆になる。
            acc = rs::core::Mat4::Mul(m, acc);
        }
    }
    cachedLocal_ = acc;
    localDirty_ = false;
    std::memcpy(out, cachedLocal_.m, sizeof(cachedLocal_.m));
}

} // namespace rs::legacy_plugin
