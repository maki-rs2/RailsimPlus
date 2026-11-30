#include "CameraControl.h"

#include "CameraTuning.h"

namespace rs::app {
namespace {

rs::core::Vec3 FollowAnchorForCamera(const CarFollowPose& pose) {
    return {static_cast<float>(pose.anchor.x), static_cast<float>(pose.anchor.y), static_cast<float>(pose.anchor.z)};
}

void SetFollowTarget(FlyCamera& camera, const rs::core::Vec3& anchor) {
    camera.target[0] = anchor.x;
    camera.target[1] = anchor.y;
    camera.target[2] = anchor.z;
}

void ApplyFollowRotation(FlyCamera& camera, const CameraFollowAngles& rotation) {
    camera.yaw = static_cast<float>(static_cast<double>(camera.yaw) + rotation.yaw);
    camera.pitch = static_cast<float>(static_cast<double>(camera.pitch) + rotation.pitch);
    camera.SetRoll(static_cast<double>(camera.roll) + rotation.roll);
}

} // namespace

void CameraController::BeginFollow(const rs::world::TrainId& trainId, const rs::world::Guid& carEntityId,
                                    const CarFollowPose& pose) {
    FlyTo(FollowAnchorForCamera(pose));
    followTrainId_ = trainId;
    followCarEntityId_ = carEntityId;
    previousFollowPose_ = pose;
}

void CameraController::UpdateFollow(const CarFollowPose& pose) {
    if (!IsFollowing()) return;
    const rs::core::Vec3 anchor = FollowAnchorForCamera(pose);
    if (flyToActive_) {
        // 寄っている間は目標だけを取り直す。
        flyToGoal_[0] = anchor.x;
        flyToGoal_[1] = anchor.y;
        flyToGoal_[2] = anchor.z;
    } else {
        // 車両は固定周期で段々に進むので、描画用の基準点も指数で追わせず直接合わせる
        // (追わせると、遅れて動くカメラに対して車両が揺れて見える)。
        SetFollowTarget(fly, anchor);
        SetFollowTarget(smoothed_, anchor);
        // 回転は差を足す。右ドラッグで付けた角度を残し、±πをまたいでも逆回りしないようにするため。
        const CameraFollowAngles rotation = CameraFollowRotationDelta({fly.yaw, fly.pitch, fly.roll},
            previousFollowPose_.rotation, pose.rotation, followRotationMode, CameraTuning::Embedded().flyPitchLimitRadians);
        ApplyFollowRotation(fly, rotation);
        ApplyFollowRotation(smoothed_, rotation);
    }
    previousFollowPose_ = pose;
}

} // namespace rs::app
