//
// StaticViewDependencyClassify.cpp
//
#include "StaticViewDependency.h"

#include "../plugin_session/PluginSession.h"
#include "ViewFacing.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "../../plugins/load/runtime/DynamicJointPlacement.h"
#include "../../plugins/load/runtime/LabeledFrameResolver.h"

namespace rs::app {

bool AnySetAnimationActive(const PluginSession& session) {
    const rs::legacy_pi::ActiveTriggers resolve = session.EvaluateSwitchTriggers();
    bool active = false;
    for (const rs::legacy_pi::ModelPart& part : session.plugin.def.parts) {
        part.ForEachSetAnimation([&](const rs::legacy_pi::SetAnimationCustomizer& animation) {
            active = active || resolve(animation.trig);
        });
    }
    return active;
}

namespace {

// 描くパーツ(合成メッシュに入っているパーツと、点灯する灯具のパーツ)の番号。StretchZY があれば、頂点が
// 複数のパーツの姿勢で決まるので、全パーツを描くとみなして stretch を真にする。
std::vector<size_t> CollectDrawnParts(const PluginSession& session, const rs::legacy_pi::ActiveTriggers& resolve,
                                      bool& stretch) {
    const size_t partCount = session.plugin.def.parts.size();
    std::vector<size_t> drawn;
    stretch = false;
    const auto add = [&drawn, partCount](int part) {
        if (part >= 0 && static_cast<size_t>(part) < partCount) drawn.push_back(static_cast<size_t>(part));
    };
    for (const rs::legacy_plugin::LoadedPlugin::PartPlacement& placement : session.plugin.assemblyPlacements) {
        if (placement.partDefIndex < 0) stretch = true;
        add(placement.partDefIndex);
    }
    if (stretch) {
        for (size_t part = 0; part < partCount; ++part) add(static_cast<int>(part));
    }
    for (const HeadlightAttachment& attachment : session.headlightAttachments) {
        if (resolve(attachment.trig)) add(attachment.partDefIndex);
    }
    return drawn;
}

bool NearlyEqual(const rs::core::Mat4& a, const rs::core::Mat4& b) {
    constexpr float kTolerance = 1e-3f;
    for (int c = 0; c < 16; ++c) {
        if (std::abs(a.m[c] - b.m[c]) > kTolerance) return false;
    }
    return true;
}

} // namespace

ViewDependency ClassifyViewDependency(PluginSession& session, ViewFacing& facing) {
    const rs::legacy_pi::ActiveTriggers resolve = session.EvaluateSwitchTriggers();
    // 焼き込みと同じ恒等の基準姿勢と、向きも位置もどの軸でも一致しない2通り。
    const SystemJointFrames frames[3] = {
        SystemJointFrames{},
        MakeSystemJointFramesWorld({13.0, 7.0, -29.0}, {0.48, -0.60, 0.64}, {0.0, 1.0, 0.0}, {0.36, -0.80, 0.48}),
        MakeSystemJointFramesWorld({-41.0, 31.0, 17.0}, {-0.80, -0.36, -0.48}, {0.0, 1.0, 0.0}, {-0.64, -0.60, -0.48})};
    std::vector<rs::core::Mat4> worlds[3];
    for (int i = 0; i < 3; ++i) {
        worlds[i] = ResolveDynamicPartWorlds(session.plugin.def, session.moverRuntimes, resolve, 0.0f, 0.0f, 0.0, nullptr, &frames[i]);
    }
    bool stretch = false;
    const std::vector<size_t> drawn = CollectDrawnParts(session, resolve, stretch);
    const bool moves = std::any_of(drawn.begin(), drawn.end(), [&worlds](size_t part) {
        return !NearlyEqual(worlds[0][part], worlds[1][part]) || !NearlyEqual(worlds[0][part], worlds[2][part]);
    });
    if (!moves) return ViewDependency::None;
    if (stretch) return ViewDependency::Unsupported;

    std::vector<std::string> labels;
    for (const rs::legacy_pi::ModelPart& part : session.plugin.def.parts) labels.push_back(part.label);
    for (const rs::legacy_pi::ModelPart& part : session.plugin.def.parts) {
        // パーツの解決と同じく、取り付け指定が複数あれば最後のものを使う。
        if (part.isZyPart || part.joints3d.empty()) continue;
        ViewFacing candidate;
        if (!MakeViewFacing(part.joints3d.back(), labels, worlds[0], candidate)) continue;
        // 描くパーツが全部、この中心の行列を掛けるだけで解決の結果と一致すれば、固定されている。
        bool rigid = true;
        for (int i = 1; i < 3 && rigid; ++i) {
            const rs::core::Mat4 rotation = ViewFacingRotation(candidate, frames[i]);
            rigid = std::all_of(drawn.begin(), drawn.end(), [&](size_t drawnPart) {
                return NearlyEqual(rs::core::Mat4::Mul(worlds[0][drawnPart], rotation), worlds[i][drawnPart]);
            });
            // 鉛直の軸まわりの回転なら、Y軸は動かない。
            constexpr float kUprightTolerance = 1e-3f;
            candidate.tilts = candidate.tilts || std::abs(rotation.m[5] - 1.0f) > kUprightTolerance;
        }
        if (!rigid) continue;
        facing = candidate;
        return ViewDependency::Facing;
    }
    return ViewDependency::Unsupported;
}

} // namespace rs::app
