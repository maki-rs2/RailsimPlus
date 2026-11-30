#pragma once

#include "../../plugins/load/runtime/LabeledFrameResolver.h"

namespace rs::app {

struct ViewContext {
    float eye[3] = {};
    float viewerFovYRadians = 0.0f;
    SystemJointFrames worldFrames;
};

} // namespace rs::app
