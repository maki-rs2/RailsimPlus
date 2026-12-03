#include "FrameRenderer.h"

#include "../../render/effects/LocalLight.h"
#include "../../render/resource/RenderTuning.h"
#include "CameraMath.h"
#include "GpuContext.h"

namespace rs::app {

// 光源の書き込み先の数は、フレーム資源の数(実行中のフレームと重ならないように切り替える)と同じ。
static_assert(rs::render::LocalLightBuffer::kRingSize == kFrameCount);

void FrameRenderer::ApplyLocalLightConstants(rs::render::MeshConstants& constants) {
    if (!localLightBuffer_.Ready()) return;

    const rs::render::LocalLightTuning tuning = rs::render::LocalLightTuningFrom(rs::render::RenderTuning::Embedded());

    std::vector<rs::render::LocalLight>& headlightCandidates = localLightHeadlightCandidates_;
    headlightCandidates.clear();
    const bool active = tuning.enabled && localLightsEnabled_;
    const rs::core::Vec3 eye(frame_.cam.eye[0], frame_.cam.eye[1], frame_.cam.eye[2]);
    if (active) {
        // 灯具の一覧はレンズフレアと共用なので、送る距離の外の灯具はここで外す(格子へ入れる候補と同じ条件)。
        // 色と円錐はスタイルだけで決まるので、このフレームの中でスタイルごとに1回だけ求める。
        std::unordered_map<const rs::render::FlareStyle*, rs::render::HeadlightLightLook>& looks = localLightLooks_;
        looks.clear();
        for (const rs::render::HeadlightLight& headlight : headlights_) {
            if (!rs::render::LocalLightWithinCullDistance(headlight.position, eye, tuning.emissiveCullDistance)) continue;
            const rs::render::FlareStyle* style = headlight.style.get();
            auto found = looks.find(style);
            if (found == looks.end()) found = looks.emplace(style, rs::render::MakeHeadlightLightLook(style, tuning)).first;
            headlightCandidates.push_back(rs::render::MakeHeadlightLocalLight(headlight, tuning, found->second));
        }
    }
    const std::span<const rs::render::LocalLight> emissiveCandidates =
        active && tuning.emissiveEnabled ? std::span<const rs::render::LocalLight>(emissiveLights_)
                                         : std::span<const rs::render::LocalLight>();
    const rs::render::LocalLightGrid* built = nullptr;
    {
        const ScopedAccumulate gridScope(cpuBreakdown_.localLightGridMs);
        built = &localLightGrid_.Build({std::span<const rs::render::LocalLight>(headlightCandidates), emissiveCandidates},
                                       eye, tuning);
    }
    const rs::render::LocalLightGrid& grid = *built;
    cpuBreakdown_.localLightCount = static_cast<double>(grid.lights.size());
    cpuBreakdown_.localLightDropped = grid.droppedCount;
    cpuBreakdown_.localLightMaxCellCount = grid.maxCellCount;
    cpuBreakdown_.localLightOverflow = grid.overflowCount;
    const std::uint32_t srvIndex =
        localLightBuffer_.Upload(frame_.frameIndex, rs::render::PackLocalLights(grid.lights, eye, tuning), grid);
    rs::render::ApplyLocalLightsToMeshConstants(constants, srvIndex, static_cast<std::uint32_t>(grid.lights.size()),
                                               rs::render::LocalLightBuffer::kCellsOffset,
                                               rs::render::LocalLightBuffer::kIndicesOffset,
                                               grid.geometry.originX, grid.geometry.originZ, grid.geometry.cellSize,
                                               rs::render::kLocalLightGridSide);
}

bool FrameRenderer::LocalLightOcclusionConfigured() const {
    const rs::render::RenderTuning& tuning = rs::render::RenderTuning::Embedded();
    return tuning.localLightOcclusionEnabled && tuning.localLightEnabled && localLightsEnabled_;
}

void FrameRenderer::ApplyLocalLightOcclusionConstants(rs::render::MeshConstants& constants, bool prepass,
                                                      bool temporalAa) {
    // 深度が無いフレームと、光源が無いフレームは遮蔽なし(定数はゼロのまま)。
    if (!prepass || !LocalLightOcclusionConfigured() || constants.localLights[1] == 0) return;
    const rs::render::RenderTuning& tuning = rs::render::RenderTuning::Embedded();
    rs::render::LocalLightOcclusionFrame occlusion;
    occlusion.depthSrvIndex = prepassDepth_.SrvIndex();
    occlusion.width = frame_.width;
    occlusion.height = frame_.height;
    occlusion.steps = static_cast<std::uint32_t>(tuning.localLightOcclusionSteps);
    occlusion.maxLights = static_cast<std::uint32_t>(tuning.localLightOcclusionMaxLights);
    // 歩の始まりのずらしは TAA が平均して消す。FXAA・AA なしではノイズがそのまま見えるので、ずらさない。
    occlusion.ditherSeed = temporalAa ? static_cast<std::uint32_t>(frameCounter_) + 1u : 0u;
    occlusion.maxDistance = tuning.localLightOcclusionMaxDistance;
    occlusion.thickness = tuning.localLightOcclusionThickness;
    occlusion.linearization = rs::render::MakeDepthLinearization(kCameraNearM, frame_.cam.renderDistance);
    rs::render::ApplyLocalLightOcclusionToMeshConstants(constants, occlusion);
}

} // namespace rs::app
