//
// LabeledFrameResolver.cpp - ラベル付きフレームの実行時ワールド行列を解決する。
//
#include "LabeledFrameResolver.h"

#include <string_view>

namespace rs::app {

namespace {

rs::core::Mat4 MakeFrame(const rs::core::DVec3& pos, const rs::core::DVec3& forward,
                          const rs::core::DVec3& up) {
    const rs::core::DVec3 dir = rs::core::Normalize(forward);
    const rs::core::DVec3 right = rs::core::Normalize(rs::core::Cross(up, dir));
    const rs::core::DVec3 correctedUp = rs::core::Normalize(rs::core::Cross(dir, right));
    rs::core::Mat4 result = rs::core::Mat4::Identity();
    const rs::core::DVec3 rows[] = {right, correctedUp, dir, pos};
    for (size_t i = 0; i < std::size(rows); ++i) {
        result.m[i * 4] = static_cast<float>(rows[i].x);
        result.m[i * 4 + 1] = static_cast<float>(rows[i].y);
        result.m[i * 4 + 2] = static_cast<float>(rows[i].z);
    }
    return result;
}

struct SystemFrameEntry {
    std::string_view name;
    rs::core::Mat4 SystemJointFrames::* member;
};

constexpr SystemFrameEntry kSystemFrames[] = {
    {"_LOCAL", nullptr}, {"_WORLD", nullptr},
    {"_CAMERA", &SystemJointFrames::camera}, {"_LIGHT", &SystemJointFrames::light},
};

} // namespace

SystemJointFrames MakeSystemJointFramesWorld(const rs::core::DVec3& eye,
                                             const rs::core::DVec3& forward,
                                             const rs::core::DVec3& up,
                                             const rs::core::DVec3& lightDir) {
    rs::core::DVec3 dir = rs::core::Normalize(lightDir);
    if (dir.x == 0.0 && dir.y == 0.0) dir.z = 1.0;
    // RailSim II の CScene::SetGlobalAxis と同じ遠方の光源位置。
    constexpr double kLightDistanceM = 1.0e8;
    return {MakeFrame(eye, forward, up),
            MakeFrame(rs::core::Scale(dir, -kLightDistanceM), dir, {0.0, 1.0, 0.0})};
}

SystemJointFrames ToPluginLocal(const SystemJointFrames& world,
                                const rs::core::Mat4& placementWorld) {
    rs::core::Mat4 inverse = rs::core::Mat4::Identity();
    if (!rs::core::InvertMat4(placementWorld, inverse)) return {};
    return ToPluginLocalFromInverse(world, inverse);
}

SystemFrameMember FindSystemFrameMember(const std::string& name) {
    for (const SystemFrameEntry& entry : kSystemFrames) {
        if (entry.name == name) return entry.member;
    }
    return nullptr;
}

SystemJointFrames ToPluginLocalFromInverse(const SystemJointFrames& world,
                                           const rs::core::Mat4& inversePlacement) {
    SystemJointFrames local;
    for (const SystemFrameEntry& entry : kSystemFrames) {
        if (!entry.member) continue;
        const rs::core::Mat4& source = world.*entry.member;
        rs::core::Mat4& destination = local.*entry.member;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                double value = 0.0;
                for (int i = 0; i < 4; ++i)
                    value += static_cast<double>(source.m[row * 4 + i]) * inversePlacement.m[i * 4 + col];
                destination.m[row * 4 + col] = static_cast<float>(value);
            }
        }
    }
    return local;
}

bool FindLabeledFrame(const std::string& name, const std::vector<std::string>& labels,
                      const std::vector<bool>& resolved,
                      const std::vector<rs::core::Mat4>& world, rs::core::Mat4& outMat,
                      const SystemJointFrames* frames) {
    for (const SystemFrameEntry& entry : kSystemFrames) {
        if (entry.name != name) continue;
        outMat = frames && entry.member ? frames->*entry.member : rs::core::Mat4::Identity();
        return true;
    }
    for (size_t i = 0; i < labels.size(); ++i) {
        if (labels[i] != name) continue;
        if (!resolved[i]) return false;
        outMat = world[i];
        return true;
    }
    outMat = rs::core::Mat4::Identity();
    return true;
}

} // namespace rs::app
