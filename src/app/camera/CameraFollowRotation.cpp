#include "CameraFollowRotation.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace rs::app {
namespace {

using rs::core::DVec3;

DVec3 TransformDirection(const CameraFollowFrame& frame, const DVec3& local) {
    return rs::core::Add(rs::core::Add(rs::core::Scale(frame.right, local.x),
                                      rs::core::Scale(frame.up, local.y)),
                         rs::core::Scale(frame.forward, local.z));
}

DVec3 RotateBetweenFrames(const CameraFollowFrame& previous, const CameraFollowFrame& current,
                          const DVec3& world) {
    // 正規直交基底の逆は転置なので、前の車体座標へ戻して今の車体座標からワールドへ置く。
    return TransformDirection(current, {rs::core::Dot(world, previous.right),
                                        rs::core::Dot(world, previous.up),
                                        rs::core::Dot(world, previous.forward)});
}

double WrappedRadians(double radians) {
    return std::remainder(radians, 2.0 * std::numbers::pi);
}

double HeadingDelta(const CameraFollowFrame& previous, const CameraFollowFrame& current) {
    // 前方が鉛直に重なると水平の向きが決まらないため、そのフレームの向きの差は使わない。
    if (std::hypot(previous.forward.x, previous.forward.z) <= rs::core::kDirectionDivisionEps ||
        std::hypot(current.forward.x, current.forward.z) <= rs::core::kDirectionDivisionEps) return 0.0;
    return WrappedRadians(std::atan2(current.forward.x, current.forward.z) -
                           std::atan2(previous.forward.x, previous.forward.z));
}

} // namespace

CameraFollowFrame CameraFollowFrameFromAngles(const CameraFollowAngles& angles) {
    const double cp = std::cos(angles.pitch);
    const double sp = std::sin(angles.pitch);
    const double cy = std::cos(angles.yaw);
    const double sy = std::sin(angles.yaw);
    const double cr = std::cos(angles.roll);
    const double sr = std::sin(angles.roll);
    const DVec3 right{cy, 0.0, -sy};
    const DVec3 up{-sp * sy, cp, -sp * cy};
    return {rs::core::Sub(rs::core::Scale(right, cr), rs::core::Scale(up, sr)),
            rs::core::Add(rs::core::Scale(up, cr), rs::core::Scale(right, sr)),
            {cp * sy, sp, cp * cy}};
}

CameraFollowAngles CameraFollowAnglesFromFrame(const CameraFollowFrame& frame) {
    CameraFollowAngles angles;
    angles.yaw = std::atan2(frame.forward.x, frame.forward.z);
    angles.pitch = std::atan2(frame.forward.y, std::hypot(frame.forward.x, frame.forward.z));
    const CameraFollowFrame unrolled = CameraFollowFrameFromAngles(angles);
    angles.roll = std::atan2(rs::core::Dot(frame.up, unrolled.right), rs::core::Dot(frame.up, unrolled.up));
    return angles;
}

CameraFollowAngles CameraFollowRotationDelta(const CameraFollowAngles& angles,
    const CameraFollowFrame& previous, const CameraFollowFrame& current,
    CameraFollowRotationMode mode, double pitchLimitRadians) {
    const CameraFollowFrame camera = CameraFollowFrameFromAngles(angles);
    const CameraFollowFrame rotated{RotateBetweenFrames(previous, current, camera.right),
                                    RotateBetweenFrames(previous, current, camera.up),
                                    RotateBetweenFrames(previous, current, camera.forward)};
    const CameraFollowAngles full = CameraFollowAnglesFromFrame(rotated);
    const CameraFollowRotationChoice& choice = kCameraFollowRotationChoices[static_cast<std::size_t>(mode)];
    return {choice.headingWeight * HeadingDelta(previous, current) +
                choice.fullRotationWeight * WrappedRadians(full.yaw - angles.yaw),
            choice.fullRotationWeight * (std::clamp(full.pitch, -pitchLimitRadians, pitchLimitRadians) - angles.pitch),
            choice.fullRotationWeight * WrappedRadians(full.roll - angles.roll)};
}

} // namespace rs::app
