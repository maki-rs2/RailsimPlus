#pragma once

#include "../../core/LayoutWarning.h"

#include <cstddef>
#include <exception>
#include <string>
#include <vector>

#include "ActionError.h"
#include "ErrorDetail.h"
#include "../plugin_session/Rs2SceneApplier.h"

namespace rs::app {

// 識別子はログと不具合報告で使うため、表示する言語によらず同じ値を保つ。
enum class LayoutActionStatus {
    Ok,
    FileNotFound,
    FileWriteFailed,
    InvalidFormat,
    ImportFailed,
    ClassifierMissing,
    Unexpected,
    Busy,
};

ErrorSeverity SeverityOf(LayoutActionStatus status);

struct LayoutOperationWarning {
    std::string messageKey;
    ErrorDetail detail;
};

struct LayoutActionResult {
    LayoutActionStatus status = LayoutActionStatus::Ok;
    std::string messageKey;
    // detailはUIへ渡すパスや例外の素データ。diagnosticは英語の開発ログ用。
    std::string detail;
    std::string diagnostic;
    ErrorDetail failure;
    std::string stage;
    std::string exceptionType;
    std::string jsonField;
    int jsonExceptionId = 0;
    std::string savedPathUtf8;
    std::vector<rs::core::LayoutWarning> warnings;
    std::size_t absolutePluginCount = 0;
    std::string firstAbsolutePluginPath;
    size_t nodeCount = 0;
    size_t edgeCount = 0;
    size_t placementCount = 0;
    size_t sceneCount = 0;
    rs::world::Guid guid = rs::world::NilGuid();
    size_t pluginFoldersLoaded = 0;
    size_t pluginFoldersFailed = 0;
    size_t placementsAdded = 0;
    std::vector<ImportedWireSpan> wireSpans;

    bool Ok() const { return status == LayoutActionStatus::Ok; }
    static LayoutActionResult Failure(LayoutActionStatus status, const std::string& detail,
                                      const std::string& diagnostic = {});
    static LayoutActionResult FileFailure(const rs::platform_file::AtomicFileWriteResult& write);
    static LayoutActionResult ExceptionFailure(const std::string& path, const std::string& stage,
                                               const std::exception& exception);
};

} // namespace rs::app
