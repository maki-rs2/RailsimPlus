#include "AssetKey.h"

#include <algorithm>
#include <vector>

namespace rs::platform_file {

bool IsAssetUrl(std::string_view path) { return path.starts_with(kAssetUrlPrefix); }

std::string NormalizeAssetKey(std::string_view key) {
    if (IsAssetUrl(key)) key.remove_prefix(kAssetUrlPrefix.size());
    std::string path(key);
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.empty() || path.front() == '/' || path.find(':') != std::string::npos ||
        path.find('\0') != std::string::npos)
        return {};

    std::vector<std::string_view> parts;
    const std::string_view view(path);
    for (std::size_t begin = 0; begin < view.size();) {
        const std::size_t end = view.find('/', begin);
        const std::string_view part = view.substr(begin, end == std::string_view::npos ? end : end - begin);
        if (part == "..") {
            if (parts.empty()) return {};
            parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        if (end == std::string_view::npos) break;
        begin = end + 1;
    }
    if (parts.size() < 2 || parts.front() != "assets") return {};
    std::string normalized;
    for (const std::string_view part : parts) {
        if (!normalized.empty()) normalized += '/';
        normalized += part;
    }
    return normalized;
}

std::string MakeAssetUrl(std::string_view key) {
    const std::string normalized = NormalizeAssetKey(key);
    return normalized.empty() ? std::string() : std::string(kAssetUrlPrefix) + normalized;
}

} // namespace rs::platform_file
