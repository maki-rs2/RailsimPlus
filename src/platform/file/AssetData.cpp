#include "AssetData.h"

#include "AssetKey.h"

#ifdef RS_ASSETS_FROM_DISK
#include "AssetPath.h"
#include "FileRead.h"
#include "../text/Encoding.h"
#else
#include <windows.h>

#include <algorithm>
#include <iterator>

#include "EmbeddedAssetResources.h"
#endif

namespace rs::platform_file {

std::optional<std::vector<std::uint8_t>> ReadAssetBytes(std::string_view key) {
    const std::string normalized = NormalizeAssetKey(key);
    if (normalized.empty()) return std::nullopt;
#ifdef RS_ASSETS_FROM_DISK
    const std::string path = ResolveAssetPath(normalized);
    if (path.empty()) return std::nullopt;
    return ReadFileBytes(rs::platform_text::Utf8ToWide(path));
#else
    const auto found = std::lower_bound(std::begin(kEmbeddedAssetResources), std::end(kEmbeddedAssetResources),
        normalized, [](const EmbeddedAssetResource& resource, std::string_view value) { return resource.key < value; });
    if (found == std::end(kEmbeddedAssetResources) || found->key != normalized) return std::nullopt;
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(found->id), RT_RCDATA);
    if (resource == nullptr) return std::nullopt;
    const DWORD size = SizeofResource(module, resource);
    const HGLOBAL loaded = LoadResource(module, resource);
    const std::uint8_t* data = static_cast<const std::uint8_t*>(LockResource(loaded));
    if (data == nullptr || size == 0) return std::nullopt;
    return std::vector<std::uint8_t>(data, data + size);
#endif
}

} // namespace rs::platform_file
