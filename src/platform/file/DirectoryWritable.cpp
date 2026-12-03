#include "DirectoryWritable.h"

#include <fstream>
#include "ErrorCode.h"

namespace rs::platform_file {

bool IsDirectoryWritable(const std::filesystem::path& directory, std::error_code* outError) {
    if (outError) outError->clear();
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) {
        if (outError) *outError = error ? error : std::make_error_code(std::errc::not_a_directory);
        return false;
    }
    const std::filesystem::path probe = directory / L".write_probe";
    {
        std::ofstream stream(probe, std::ios::binary);
        if (!stream.is_open()) {
            if (outError) *outError = FileStreamError();
            return false;
        }
    }
    std::filesystem::remove(probe, error);
    return true;
}

}  // namespace rs::platform_file
