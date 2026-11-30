#pragma once

#include "SceneryTemplateSchema.h"

namespace rs::legacy_layout {

struct SceneryTemplateParseResult {
    bool ok = false;
    SceneryTemplateDef def;
    std::vector<std::string> roots;
    std::vector<rs::core::LayoutWarning> warnings;
};

// ルートが空なら、ファイルの祖父ディレクトリを使う。
SceneryTemplateParseResult ParseSceneryTemplateFile(const std::string& pathUtf8,
                                                   const std::vector<std::string>& roots = {});
struct SceneryTemplateSummary {
    std::size_t entryCount = 0;
    std::size_t missingCount = 0;
};
SceneryTemplateSummary SummarizeSceneryTemplate(const SceneryTemplateParseResult& parsed);
std::vector<std::string> SceneryTemplateDependencyFolders(const SceneryTemplateParseResult& parsed);

} // namespace rs::legacy_layout
