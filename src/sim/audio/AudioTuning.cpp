#include "AudioTuning.h"

#include "../../core/ConfigJson.h"

#include <nlohmann/json.hpp>

#include "EmbeddedAudioTuning.h"

namespace rs::sim {

namespace {

AudioTuning ParseEmbedded() {
    return rs::core::ReadEmbeddedConfig<AudioTuning>(
        rs::embedded::kAudioTuningJson, rs::embedded::kAudioTuningJsonSize, "AudioTuning",
        [](const nlohmann::json& root) {
            AudioTuning tuning;
            rs::core::ReadFields(root, tuning,
                "placedSoundReferenceDistanceMeters", &AudioTuning::placedSoundReferenceDistanceMeters,
                "placedSoundCullRadiusMeters", &AudioTuning::placedSoundCullRadiusMeters,
                "listenerTeleportThresholdMeters", &AudioTuning::listenerTeleportThresholdMeters,
                "dopplerFactor", &AudioTuning::dopplerFactor,
                "listenerVelocityEnabled", &AudioTuning::listenerVelocityEnabled,
                "velocitySmoothingSeconds", &AudioTuning::velocitySmoothingSeconds,
                "masterVolume", &AudioTuning::masterVolume,
                "wheelSoundMaxTotalVoices", &AudioTuning::wheelSoundMaxTotalVoices);
            return tuning;
        });
}

} // namespace

const AudioTuning& AudioTuning::Embedded() {
    static const AudioTuning kTuning = ParseEmbedded();
    return kTuning;
}

} // namespace rs::sim
