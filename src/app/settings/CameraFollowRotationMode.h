#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace rs::app {

enum class CameraFollowRotationMode : std::uint8_t { None, Yaw, All, Count };

struct CameraFollowRotationChoice {
    CameraFollowRotationMode mode;
    const char* key;
    const char* labelKey;
    double headingWeight;
    double fullRotationWeight;
};

inline constexpr std::array<CameraFollowRotationChoice, static_cast<std::size_t>(CameraFollowRotationMode::Count)>
    kCameraFollowRotationChoices = {{
        {CameraFollowRotationMode::None, "none", "game_settings.camera_follow.none", 0.0, 0.0},
        {CameraFollowRotationMode::Yaw, "yaw", "game_settings.camera_follow.yaw", 1.0, 0.0},
        {CameraFollowRotationMode::All, "all", "game_settings.camera_follow.all", 0.0, 1.0},
    }};

static_assert([] {
    for (std::size_t i = 0; i < kCameraFollowRotationChoices.size(); ++i) {
        if (static_cast<std::size_t>(kCameraFollowRotationChoices[i].mode) != i) return false;
    }
    return true;
}());

inline constexpr CameraFollowRotationMode kDefaultCameraFollowRotationMode = CameraFollowRotationMode::None;

constexpr CameraFollowRotationMode CameraFollowRotationModeFromKey(std::string_view key) {
    for (const CameraFollowRotationChoice& choice : kCameraFollowRotationChoices) {
        if (key == choice.key) return choice.mode;
    }
    return kDefaultCameraFollowRotationMode;
}

constexpr const char* CameraFollowRotationModeKey(CameraFollowRotationMode mode) {
    return kCameraFollowRotationChoices[static_cast<std::size_t>(mode)].key;
}

} // namespace rs::app
