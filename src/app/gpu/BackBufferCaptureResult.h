#pragma once

#include <cstdint>

namespace rs::app {

enum class BackBufferCaptureStatus { NotRecorded, CreateFailed, MapFailed, Ready };
struct BackBufferCaptureResult {
    BackBufferCaptureStatus status = BackBufferCaptureStatus::NotRecorded;
    long code = 0;
    std::uint64_t bytes = 0;
    std::uint32_t width = 0, height = 0, rowPitch = 0;
};

}  // namespace rs::app
