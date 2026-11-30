#include "AssetPath.h"

#include <filesystem>
#include <fstream>

#include "ExecutableDirectory.h"
#include "../text/Encoding.h"

#ifndef RS_PROJECT_SOURCE_DIR
#define RS_PROJECT_SOURCE_DIR "."
#endif

namespace rs::platform_file {

namespace {

bool IsReadable(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return file.good();
}

}  // namespace

std::string ResolveAssetPath(std::string_view relativePath) {
    const std::filesystem::path relative(rs::platform_text::Utf8ToWide(std::string(relativePath)));
    const std::filesystem::path candidates[] = {
        ExecutableDirectory() / relative,
        std::filesystem::path(rs::platform_text::Utf8ToWide(RS_PROJECT_SOURCE_DIR)) / relative,
        relative,
    };
    for (const std::filesystem::path& candidate : candidates) {
        if (IsReadable(candidate)) return rs::platform_text::WideToUtf8(candidate.wstring());
    }
    return std::string();
}

}  // namespace rs::platform_file
