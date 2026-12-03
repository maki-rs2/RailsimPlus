#include "StartupFailureInjection.h"

#include <spdlog/spdlog.h>

#include <string_view>

#include "../../platform/EnvironmentVariable.h"

namespace rs::app {

InjectedStartupFailure ReadInjectedStartupFailure() {
    const char* value = rs::platform::ReadEnvironmentVariable("RS_FAIL_STARTUP");
    if (value == nullptr) return InjectedStartupFailure::None;
    const std::string_view mode = value;
    InjectedStartupFailure result = InjectedStartupFailure::None;
    if (mode == "window") result = InjectedStartupFailure::Window;
    else if (mode == "gpu") result = InjectedStartupFailure::Gpu;
    else if (mode == "throw") result = InjectedStartupFailure::Throw;
    if (result != InjectedStartupFailure::None) {
        spdlog::warn("[startup] RS_FAIL_STARTUP={} により、起動の失敗を起こします", mode);
    }
    return result;
}

} // namespace rs::app
