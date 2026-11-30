//
// LabeledFrameResolver.h - ラベル付きフレームの実行時ワールド行列を解決する。
//
#pragma once

#include <string>
#include <vector>

#include "../../../core/Math.h"

namespace rs::app {

// プラグインのローカル座標で表したシステム基準姿勢。
struct SystemJointFrames {
    rs::core::Mat4 camera = rs::core::Mat4::Identity();
    rs::core::Mat4 light = rs::core::Mat4::Identity();
};

SystemJointFrames MakeSystemJointFramesWorld(const rs::core::DVec3& eye,
                                             const rs::core::DVec3& forward,
                                             const rs::core::DVec3& up,
                                             const rs::core::DVec3& lightDir);
SystemJointFrames ToPluginLocal(const SystemJointFrames& world,
                                const rs::core::Mat4& placementWorld);
// 配置の逆行列を覚えている呼び出し側向けの ToPluginLocal。
SystemJointFrames ToPluginLocalFromInverse(const SystemJointFrames& world,
                                           const rs::core::Mat4& inversePlacement);

// 値が呼び出し側の frames で決まる基準姿勢(カメラ・光)の、SystemJointFrames のメンバ。
using SystemFrameMember = rs::core::Mat4 SystemJointFrames::*;
// name がカメラか光の基準姿勢ならそのメンバ、それ以外は nullptr。
SystemFrameMember FindSystemFrameMember(const std::string& name);

// name が指すラベルの今フレームのワールド行列を引く。
// labels[i]/resolved[i]/world[i] は同じインデックスで対応する並列配列。
// システム予約名は frames から引く。nullptr と未知の名前は恒等行列、未解決なら false。
bool FindLabeledFrame(const std::string& name, const std::vector<std::string>& labels,
                      const std::vector<bool>& resolved,
                      const std::vector<rs::core::Mat4>& world, rs::core::Mat4& outMat,
                      const SystemJointFrames* frames = nullptr);

} // namespace rs::app
