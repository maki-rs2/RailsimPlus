#include "ProcessLaunch.h"

#include <string>
#include <windows.h>

namespace rs::platform_process {

bool LaunchProcess(const std::filesystem::path& executable, const std::filesystem::path& workingDirectory,
                   std::uint32_t* outError) {
    if (outError) *outError = ERROR_SUCCESS;
    std::error_code error;
    if (!executable.is_absolute()) {
        if (outError) *outError = ERROR_INVALID_PARAMETER;
        return false;
    }
    if (!std::filesystem::is_regular_file(executable, error)) {
        if (outError) *outError = error ? static_cast<std::uint32_t>(error.value()) : ERROR_FILE_NOT_FOUND;
        return false;
    }
    // パスに空白があっても1つの引数として読まれるよう、コマンドラインは引用符で囲む。
    std::wstring commandLine = L"\"" + executable.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = static_cast<DWORD>(sizeof(startup));
    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(executable.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                                        workingDirectory.empty() ? nullptr : workingDirectory.c_str(), &startup,
                                        &process);
    if (!created) {
        if (outError) *outError = ::GetLastError();
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

}  // namespace rs::platform_process
