#include "AtomicFileWrite.h"

#include <atomic>
#include <cstdint>
#include <fstream>
#include <string>
#include <system_error>
#include <cerrno>
#include <cstdio>
#include <algorithm>
#include <limits>

#include "ErrorCode.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>

#include <functional>
#include <thread>
#endif

namespace rs::platform_file {
namespace {

constexpr wchar_t kTemporarySuffix[] = L".tmp";

// 同じ宛先へ複数のスレッド・プロセスが同時に書いても一時ファイル名がぶつからないよう、
// プロセスID・スレッドID・呼び出しごとの連番を名前に入れる。
std::wstring TemporarySuffixForThisCall() {
    static std::atomic<std::uint32_t> sequence{0};
#ifdef _WIN32
    const std::uint64_t processId = ::GetCurrentProcessId();
    const std::uint64_t threadId = ::GetCurrentThreadId();
#else
    const std::uint64_t processId = static_cast<std::uint64_t>(::getpid());
    const std::uint64_t threadId = std::hash<std::thread::id>{}(std::this_thread::get_id());
#endif
    return L"." + std::to_wstring(processId) + L"." + std::to_wstring(threadId) +
           L"." + std::to_wstring(sequence.fetch_add(1)) + kTemporarySuffix;
}

}  // namespace

std::string AtomicFileWriteResult::Diagnostic() const {
    return std::format("operation={}, category={}, code={}, bytes={}", static_cast<int>(operation),
                       error.category().name(), FormatHResult(HResultFromErrorCode(error)), bytes);
}

AtomicFileWriteResult WriteFileAtomically(const std::filesystem::path& path, std::string_view content) {
    const std::filesystem::path temporaryPath = path.wstring() + TemporarySuffixForThisCall();
    AtomicFileWriteResult result{false, FileWriteOperation::Open, path, temporaryPath, {}, content.size()};
    std::error_code removeError;
#ifdef _WIN32
    const HANDLE file = ::CreateFileW(temporaryPath.c_str(), GENERIC_WRITE, 0, nullptr,
                                       CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        result.error = std::error_code(static_cast<int>(::GetLastError()), std::system_category());
        return result;
    }
    result.operation = FileWriteOperation::Write;
    std::size_t offset = 0;
    while (offset < content.size()) {
        const DWORD requested = static_cast<DWORD>(std::min(content.size() - offset,
            static_cast<std::size_t>((std::numeric_limits<DWORD>::max)())));
        DWORD written = 0;
        if (!::WriteFile(file, content.data() + offset, requested, &written, nullptr)) {
            result.error = std::error_code(static_cast<int>(::GetLastError()), std::system_category());
            break;
        }
        if (written == 0) {
            result.error = std::error_code(ERROR_WRITE_FAULT, std::system_category());
            break;
        }
        offset += written;
    }
    const BOOL closed = ::CloseHandle(file);
    const DWORD closeError = closed ? ERROR_SUCCESS : ::GetLastError();
    if (!result.error && !closed) {
        result.operation = FileWriteOperation::Close;
        result.error = std::error_code(static_cast<int>(closeError), std::system_category());
    }
    if (result.error) {
        std::filesystem::remove(temporaryPath, removeError);
        return result;
    }
    result.operation = FileWriteOperation::Replace;
    if (::MoveFileExW(temporaryPath.c_str(), path.c_str(),
                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0) {
        result.error = std::error_code(static_cast<int>(::GetLastError()), std::system_category());
        std::filesystem::remove(temporaryPath, removeError);
        return result;
    }
#else
    std::FILE* file = std::fopen(temporaryPath.c_str(), "wb");
    if (file == nullptr) {
        result.error = std::error_code(errno, std::generic_category());
        return result;
    }
    result.operation = FileWriteOperation::Write;
    if (std::fwrite(content.data(), 1, content.size(), file) != content.size())
        result.error = std::error_code(errno, std::generic_category());
    const int closed = std::fclose(file);
    if (!result.error && closed != 0) {
        result.operation = FileWriteOperation::Close;
        result.error = std::error_code(errno, std::generic_category());
    }
    if (result.error) {
        std::filesystem::remove(temporaryPath, removeError);
        return result;
    }
    // POSIXのrenameは宛先があっても原子的に置き換える。
    result.operation = FileWriteOperation::Replace;
    std::filesystem::rename(temporaryPath, path, result.error);
    if (result.error) {
        std::filesystem::remove(temporaryPath, removeError);
        return result;
    }
#endif
    result.ok = true;
    result.operation = FileWriteOperation::None;
    return result;
}

bool WriteFileAtomically(const std::filesystem::path& path, std::string_view content, std::string& outError) {
    const AtomicFileWriteResult result = WriteFileAtomically(path, content);
    if (!result.ok) outError = result.Diagnostic();
    return result.ok;
}

}  // namespace rs::platform_file
