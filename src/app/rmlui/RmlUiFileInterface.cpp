#include "RmlUiFileInterface.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <utility>

#include "../../platform/file/AssetData.h"
#include "../../platform/file/AssetKey.h"
#include "../../platform/text/Encoding.h"

namespace rs::app::rmlui {
namespace {

struct OpenFile {
    std::FILE* disk = nullptr;
    std::vector<std::uint8_t> bytes;
    std::size_t position = 0;
    ~OpenFile() { if (disk != nullptr) std::fclose(disk); }
};

} // namespace

Rml::FileHandle RmlUiFileInterface::Open(const Rml::String& path) {
    std::unique_ptr<OpenFile> file = std::make_unique<OpenFile>();
    if (rs::platform_file::IsAssetUrl(path)) {
        std::optional<std::vector<std::uint8_t>> bytes = rs::platform_file::ReadAssetBytes(path);
        if (!bytes) return 0;
        file->bytes = std::move(*bytes);
    } else {
        file->disk = _wfopen(rs::platform_text::Utf8ToWide(path).c_str(), L"rb");
        if (file->disk == nullptr) return 0;
    }
    return reinterpret_cast<Rml::FileHandle>(file.release());
}

void RmlUiFileInterface::Close(Rml::FileHandle file) { delete reinterpret_cast<OpenFile*>(file); }

size_t RmlUiFileInterface::Read(void* buffer, size_t size, Rml::FileHandle file) {
    OpenFile& opened = *reinterpret_cast<OpenFile*>(file);
    if (opened.disk != nullptr) return std::fread(buffer, 1, size, opened.disk);
    const std::size_t count = std::min(size, opened.bytes.size() - opened.position);
    if (count > 0) std::memcpy(buffer, opened.bytes.data() + opened.position, count);
    opened.position += count;
    return count;
}

bool RmlUiFileInterface::Seek(Rml::FileHandle file, long offset, int origin) {
    OpenFile& opened = *reinterpret_cast<OpenFile*>(file);
    if (opened.disk != nullptr) return std::fseek(opened.disk, offset, origin) == 0;
    std::int64_t base = 0;
    switch (origin) {
        case SEEK_SET: break;
        case SEEK_CUR: base = static_cast<std::int64_t>(opened.position); break;
        case SEEK_END: base = static_cast<std::int64_t>(opened.bytes.size()); break;
        default: return false;
    }
    const std::int64_t position = base + offset;
    if (position < 0 || static_cast<std::uint64_t>(position) > opened.bytes.size()) return false;
    opened.position = static_cast<std::size_t>(position);
    return true;
}

size_t RmlUiFileInterface::Tell(Rml::FileHandle file) {
    const OpenFile& opened = *reinterpret_cast<OpenFile*>(file);
    return opened.disk != nullptr ? static_cast<size_t>(std::ftell(opened.disk)) : opened.position;
}

} // namespace rs::app::rmlui
