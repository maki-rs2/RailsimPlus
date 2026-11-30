#pragma once

#include <string>

#include "PluginHeader.h"
#include "parser/Diagnostics.h"

namespace rs::legacy_pi {

PluginType Rs1PluginTypeFromPath(const std::string& pathUtf8);
std::string ConvertRs1Plugin(const std::string& textUtf8, PluginType type, Diagnostics& diagnostics);

} // namespace rs::legacy_pi
