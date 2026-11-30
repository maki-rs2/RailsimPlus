#include "CloudEnvOverlay.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "AtmosphereMath.h"
#include "CloudTextures.h"

namespace rs::render {

void CloudEnvOverlay::Prepare(CloudPass& pass, CloudTextures& textures, const CloudFrameParams& frame) {
    pass_ = &pass;
    textures_ = &textures;
    frame_ = frame;
    const std::uint64_t serial = Active() ? (textures.Generation() << 8) + static_cast<std::uint64_t>(pass.Quality()) + 1 : 0;
    if (serial != inputSerial_) {
        inputSerial_ = serial;
        generations_ = 0;
    }
}

bool CloudEnvOverlay::Active() const {
    return pass_ != nullptr && textures_ != nullptr && pass_->EnvCloudsEnabled() && textures_->Ready() &&
           textures_->Generation() > 0;
}

std::uint64_t CloudEnvOverlay::Serial() const {
    if (inputSerial_ == 0) return 0;
    return (inputSerial_ << 4) + generations_;
}

void CloudEnvOverlay::RecordFace(const rs::rhi::CommandList& commandList, std::uint32_t face) {
    if (!Active()) return;
    // 面の中心・右端・上端の方向から、面の基底を作る(右端・上端は中心から45度で、長さ√2 で割られている)。
    const auto direction = [face](double tx, double ty) {
        const atmosphere::CubeDirection d = atmosphere::CubeFaceDirection(static_cast<int>(face), tx, ty);
        return cloud_march::Point{d.x, d.y, d.z};
    };
    const cloud_march::Point forward = direction(0.5, 0.5);
    const cloud_march::Point right = direction(1.0, 0.5);
    const cloud_march::Point up = direction(0.5, 0.0);
    CloudFrameParams params = frame_;
    for (std::size_t i = 0; i < forward.size(); ++i) {
        params.forward[i] = forward[i];
        params.right[i] = right[i] * std::numbers::sqrt2 - forward[i];
        params.up[i] = up[i] * std::numbers::sqrt2 - forward[i];
    }
    params.tanHalfFovX = 1.0;
    params.tanHalfFovY = 1.0;
    pass_->RecordEnvFace(commandList, *textures_, params);
}

void CloudEnvOverlay::OnGenerated() {
    if (inputSerial_ != 0) generations_ = std::min(generations_ + 1, kSettleGenerations);
}

} // namespace rs::render
