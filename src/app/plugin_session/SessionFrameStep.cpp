#include "SessionFrameStep.h"

#include <cstring>

#include "../../plugins/schema/SwitchExpr.h"
#include "../../plugins/load/runtime/DynamicJointPlacement.h"
#include "../../plugins/load/runtime/LabeledFrameResolver.h"
#include "../../plugins/load/runtime/HeadlightWorldTracker.h"
#include "../../plugins/load/runtime/SoundEffectWorldTracker.h"
#include "PluginRuntimeApplier.h"
#include "PluginSession.h"

namespace rs::app {

bool AllMoversSettled(const PluginSession& session) {
    for (const rs::legacy_plugin::PartMoverRuntime& mover : session.moverRuntimes) {
        if (!mover.Settled()) return false;
    }
    return true;
}

void ConfirmSessionSwitches(PluginSession& session) {
    // スイッチ値が前回から変わっていなければ世代が進まず、各ランタイムは前回の発動判定を
    // 使い回す(customizerが多いプラグインで毎回全件を評価し直さないため)。
    session.RefreshSwitchGeneration();
    const rs::legacy_pi::ActiveTriggers& switchResolver = session.ActiveSwitchTriggers();
    // 可動部の発動判定を、呼び出し側の「全可動部が静止なら姿勢計算を省く」判定より前に済ませる。
    // 判定が姿勢計算の中にしかないと、静止中にスイッチだけが変わったとき(ビューアーで
    // システムスイッチを手で変えた等)に省かれたまま、可動部が動き出さない。
    // 姿勢計算の中の2回目は、判定の結果が同じなので何もしない。
    // 基準姿勢が解決できないパーツは姿勢計算側でも判定しないので、ここでも飛ばす。
    const std::vector<rs::legacy_pi::ModelPart>& parts = session.plugin.def.parts;
    for (size_t partIndex = 0; partIndex < session.moverRuntimes.size(); ++partIndex) {
        if (partIndex < parts.size() && parts[partIndex].hasUnresolvedJointRef) continue;
        session.moverRuntimes[partIndex].UpdateActivation(switchResolver);
    }
}

namespace {

rs::render::PartXform MakePartXform(const rs::core::Mat4& world) {
    rs::render::PartXform xform;
    std::memcpy(xform.world, world.m, sizeof(xform.world));
    std::memcpy(xform.normalMat, world.m, sizeof(xform.normalMat));
    xform.normalMat[12] = xform.normalMat[13] = xform.normalMat[14] = 0.0f;
    return xform;
}

} // namespace

// 組立表示は複数パーツから成り、各頂点はpartIndexでパーツ行列を引く。パーツごとの行列を
// assemblyPlacements と同じ並びで作る(配置の行列を掛けたワールド行列と、平行移動を除いた法線行列)。
std::vector<rs::render::PartXform> BuildAssemblyPartXforms(const PluginSession& session,
                                                           const std::vector<rs::core::Mat4>& dynamicWorlds,
                                                           const rs::core::Mat4& entityWorld) {
    std::vector<rs::render::PartXform> result;
    result.reserve(session.plugin.assemblyPlacements.size());
    for (const rs::legacy_plugin::LoadedPlugin::PartPlacement& placement :
         session.plugin.assemblyPlacements) {
        const int worldPartIndex = placement.WorldPartIndex();
        const bool hasWorld = worldPartIndex >= 0 &&
                              static_cast<size_t>(worldPartIndex) < dynamicWorlds.size();
        const rs::core::Mat4 partLocal = hasWorld ? dynamicWorlds[static_cast<size_t>(worldPartIndex)]
                                                  : rs::core::Mat4::Identity();
        result.push_back(MakePartXform(rs::core::Mat4::Mul(partLocal, entityWorld)));
    }
    return result;
}

std::vector<rs::render::PartXform> BuildDefinitionPartXforms(size_t partCount,
                                                             const std::vector<rs::core::Mat4>& dynamicWorlds,
                                                             const rs::core::Mat4& entityWorld) {
    std::vector<rs::render::PartXform> result;
    result.reserve(partCount);
    for (size_t i = 0; i < partCount; ++i) result.push_back(MakePartXform(DefinitionPartWorld(i, dynamicWorlds, entityWorld)));
    return result;
}

SessionPose UpdateSessionPose(PluginSession& session, const SessionPoseInput& input) {
    const rs::legacy_pi::ActiveTriggers& switchResolver = session.ActiveSwitchTriggers();
    SessionPose pose;
    const SystemJointFrames localFrames = input.worldFrames
        ? ToPluginLocal(*input.worldFrames, input.entityWorld) : SystemJointFrames{};
    // Joint3D階層をアタッチ先パーツのmover込みで解決する(可動部があればここで位相も進む)。
    // 非表示のアンカーのmoverもここで一括更新する。
    pose.dynamicWorlds = ResolveDynamicPartWorlds(
        session.plugin.def, session.moverRuntimes, switchResolver,
        input.dt, kDynamicRotateSpeedScale, input.clockSecondsOfDay, nullptr, &localFrames);
    UpdateSoundEffectWorldPositions(session.soundEffectAttachments, pose.dynamicWorlds,
                                    input.entityWorld, input.dt, input.continuousMotion,
                                    session.soundEffectStates);
    UpdateHeadlightWorldPoses(session.headlightAttachments, pose.dynamicWorlds, input.entityWorld,
                              session.headlightStates);
    UpdateParticleWorldPoses(session.particleAttachments, pose.dynamicWorlds, input.entityWorld,
                              session.particleStates);
    return pose;
}

SessionMaterialApplication ApplySessionMaterial(App& app, rs::render::MeshPipeline& pipeline,
                                                PluginSession& session, uint64_t appliedMaterialGeneration,
                                                bool force, const RowMaterialRoute* route) {
    SessionMaterialApplication application;
    application.route = route;
    application.sink = CreateSceneRuntimeSink(app, pipeline, route);
    EvaluateSessionMaterial(session, appliedMaterialGeneration, application.sink, force, application.evaluation,
                            nullptr, route);
    return application;
}

bool ApplySessionAnimation(PluginSession& session, uint64_t& appliedMaterialGeneration,
                            const SessionMaterialApplication& application) {
    return EvaluateSessionAnimation(session, appliedMaterialGeneration, application.sink, application.evaluation,
                                    nullptr, application.route);
}

} // namespace rs::app
