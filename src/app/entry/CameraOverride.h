#pragma once

#include <string>

#include "../camera/FlyCamera.h"

namespace rs::app {

// --camera の解析結果。値の解析は初回だけ行い、適用は毎フレーム行う。
struct CameraOverrideState {
    bool parsed = false;
    bool valid = false;
    float values[6] = {};
    int count = 0;
};

// --camera の`yaw,pitch,distance[,tx,ty,tz]`をカメラへ適用する。
void ApplyCameraOverride(const std::string& spec, FlyCamera& fly, CameraOverrideState& state);

// --camera-orbit の進み具合。カメラへ足した角度を覚えておき、毎フレーム差分だけ足す。
struct CameraOrbitState {
    double elapsedSeconds = 0.0;
    float appliedYaw = 0.0f;
    float appliedPitch = 0.0f;
};

// --camera-orbit: ヨーを yawRadPerSecond で回し、ピッチを小さく上下に揺らす(カメラを動かしながらの計測用)。
// baseReset は、このフレームで呼び出し側が向きを決め直した(--camera を適用した)ことを表す。
// そのときは足した角度をまるごと足し直す。
void ApplyCameraOrbit(float yawRadPerSecond, double deltaSeconds, bool baseReset, FlyCamera& fly,
                      CameraOrbitState& state);

} // namespace rs::app
