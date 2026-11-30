#pragma once

#include "../../core/Math.h"
#include "../settings/CameraFollowRotationMode.h"

namespace rs::app {

// 軸はローカルからワールドへの正規直交基底。車体ではcarPickFrameの上3行に対応する。
struct CameraFollowFrame {
    rs::core::DVec3 right{1.0, 0.0, 0.0};
    rs::core::DVec3 up{0.0, 1.0, 0.0};
    rs::core::DVec3 forward{0.0, 0.0, 1.0};
};

struct CarFollowPose {
    rs::core::DVec3 anchor;
    CameraFollowFrame rotation;
};

struct CameraFollowAngles {
    double yaw = 0.0;
    double pitch = 0.0;
    double roll = 0.0;
};

// forwardは注目点からカメラへの向き。rollはFlyCameraと同じ視線まわりの角度。
CameraFollowFrame CameraFollowFrameFromAngles(const CameraFollowAngles& angles);
CameraFollowAngles CameraFollowAnglesFromFrame(const CameraFollowFrame& frame);
CameraFollowAngles CameraFollowRotationDelta(const CameraFollowAngles& angles,
    const CameraFollowFrame& previous, const CameraFollowFrame& current,
    CameraFollowRotationMode mode, double pitchLimitRadians);

} // namespace rs::app
