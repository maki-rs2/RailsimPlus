#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace rs::platform_file {

// Debug はディスクを探索し、それ以外は実行モジュールのリソースだけを読む。
std::optional<std::vector<std::uint8_t>> ReadAssetBytes(std::string_view key);

} // namespace rs::platform_file
