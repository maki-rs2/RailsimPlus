//
// ViewFacing.cpp
//
#include "ViewFacing.h"

#include <algorithm>
#include <cmath>

#include "../../plugins/schema/PluginSchema.h"

namespace rs::app {

namespace {

// 基準姿勢が frames のときの、中心の取り付け行列(パーツの解決と同じ式)。
rs::core::Mat4 JointWorld(const ViewFacing& facing, const SystemJointFrames& frames) {
    const rs::core::Mat4& dir = facing.dirFrame ? frames.*facing.dirFrame : facing.dir;
    const rs::core::Mat4& up = facing.upFrame ? frames.*facing.upFrame : facing.up;
    rs::core::Mat4 world{};
    rs::legacy_pi::ComposeJoint3DWorld(facing.joint, dir.m, up.m, facing.target.m, world.m);
    return world;
}

} // namespace

bool MakeViewFacing(const rs::legacy_pi::Joint3DRef& joint, const std::vector<std::string>& labels,
                    const std::vector<rs::core::Mat4>& bakedWorlds, ViewFacing& out) {
    // 取り付け先が基準姿勢だと位置もカメラに追従し、配置の行列だけでは表せない。
    if (FindSystemFrameMember(joint.target)) return false;
    ViewFacing facing;
    facing.joint = joint;
    facing.dirFrame = FindSystemFrameMember(joint.dirLink);
    facing.upFrame = FindSystemFrameMember(joint.upLink);
    if (!facing.dirFrame && !facing.upFrame) return false;
    const std::vector<bool> resolved(labels.size(), true);
    FindLabeledFrame(joint.target, labels, resolved, bakedWorlds, facing.target);
    FindLabeledFrame(joint.dirLink, labels, resolved, bakedWorlds, facing.dir);
    FindLabeledFrame(joint.upLink, labels, resolved, bakedWorlds, facing.up);
    const rs::core::Mat4 baked = JointWorld(facing, SystemJointFrames{});
    if (!rs::core::InvertMat4(baked, facing.inverseBaked)) return false;
    // 取り付け点(自パーツの LocalCoord が重なる点)は、向きが変わっても動かない。
    const float* l = joint.local;
    facing.pivot = {l[0] * baked.m[0] + l[1] * baked.m[4] + l[2] * baked.m[8] + baked.m[12],
                    l[0] * baked.m[1] + l[1] * baked.m[5] + l[2] * baked.m[9] + baked.m[13],
                    l[0] * baked.m[2] + l[1] * baked.m[6] + l[2] * baked.m[10] + baked.m[14]};
    out = facing;
    return true;
}

rs::core::Mat4 ViewFacingRotation(const ViewFacing& facing, const SystemJointFrames& frames) {
    return rs::core::Mat4::Mul(facing.inverseBaked, JointWorld(facing, frames));
}

rs::core::Mat4 ViewFacingWorld(const ViewFacing& facing, const SystemJointFrames& world,
                               const rs::core::Mat4& placement, const rs::core::Mat4& inversePlacement) {
    const SystemJointFrames local = ToPluginLocalFromInverse(world, inversePlacement);
    return rs::core::Mat4::Mul(ViewFacingRotation(facing, local), placement);
}

bool SameViewFacing(const ViewFacing& a, const ViewFacing& b) {
    constexpr float kTolerance = 1e-4f;
    const auto close = [](const float* x, const float* y, int count) {
        for (int i = 0; i < count; ++i) {
            if (std::abs(x[i] - y[i]) > kTolerance) return false;
        }
        return true;
    };
    return a.dirFrame == b.dirFrame && a.upFrame == b.upFrame && close(a.joint.attach, b.joint.attach, 3) &&
           close(a.joint.local, b.joint.local, 3) && close(a.joint.dir, b.joint.dir, 3) &&
           close(a.joint.up, b.joint.up, 3) && close(a.target.m, b.target.m, 16) && close(a.dir.m, b.dir.m, 16) &&
           close(a.up.m, b.up.m, 16) && close(a.inverseBaked.m, b.inverseBaked.m, 16);
}

float FacingDistanceSquared(const ViewFacing& facing, const float position[3]) {
    const float x = position[0] - facing.pivot.x;
    const float y = facing.tilts ? position[1] - facing.pivot.y : 0.0f;
    const float z = position[2] - facing.pivot.z;
    return x * x + y * y + z * z;
}

void ExpandFacingBounds(const ViewFacing& facing, float radiusSquared, float aabbMin[3], float aabbMax[3]) {
    const float pivot[3] = {facing.pivot.x, facing.pivot.y, facing.pivot.z};
    const float radius = std::sqrt(radiusSquared);
    for (int axis = 0; axis < 3; ++axis) {
        if (axis == 1 && !facing.tilts) continue;
        aabbMin[axis] = pivot[axis] - radius;
        aabbMax[axis] = pivot[axis] + radius;
    }
}

void ExpandFacingBounds(const ViewFacing& facing, rs::render::Mesh& mesh) {
    if (mesh.vertices.empty()) return;
    float radiusSquared = 0.0f;
    for (const rs::render::MeshVertex& vertex : mesh.vertices)
        radiusSquared = std::max(radiusSquared, FacingDistanceSquared(facing, vertex.pos));
    ExpandFacingBounds(facing, radiusSquared, mesh.aabbMin, mesh.aabbMax);
}

} // namespace rs::app
