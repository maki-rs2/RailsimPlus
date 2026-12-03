#include "SceneryTemplateParse.h"

#include <filesystem>
#include "SceneryTemplateResolve.h"
#include "Rs2Import.h"
#include "../schema/parser/Parser.h"
#include "../../platform/text/Encoding.h"

namespace rs::legacy_layout {

SceneryTemplateParseResult ParseSceneryTemplateFile(const std::string& pathUtf8,
                                                   const std::vector<std::string>& roots) {
    SceneryTemplateParseResult result;
    const std::filesystem::path path(rs::platform_text::Utf8ToWide(pathUtf8));
    result.roots = roots.empty()
        ? std::vector<std::string>{rs::platform_text::WideToUtf8(path.parent_path().parent_path().wstring())}
        : roots;
    rs::legacy_pi::Diagnostics diagnostics;
    const rs::legacy_pi::PiDocument document = rs::legacy_pi::ParseFile(path.wstring(), diagnostics);
    if (diagnostics.HasErrors()) {
        result.warnings.push_back({"layout.warning.file.unreadable", pathUtf8, true});
        return result;
    }
    result.def = ParseSceneryTemplate(document, result.warnings);
    result.ok = result.def.found;
    return result;
}

SceneryTemplateSummary SummarizeSceneryTemplate(const SceneryTemplateParseResult& parsed) {
    return {parsed.def.entries.size(),
            parsed.def.entries.size() - ResolveSceneryTemplate(parsed.def, parsed.roots).size()};
}

std::vector<std::string> SceneryTemplateDependencyFolders(const SceneryTemplateParseResult& parsed) {
    std::vector<std::string> folders;
    for (const SceneryTemplateEntry& entry : parsed.def.entries) {
        if (entry.plugin.empty()) continue;
        // 未解決のフォルダも含めると、欠けていた定義が追加されたときにもキーが変わる。
        for (const std::string& root : parsed.roots) {
            folders.push_back(ResolveTrackPluginFolder(root,
                parsed.def.kind == SceneryTemplateKind::Station ? "Station" : "Struct", entry.plugin));
        }
    }
    return folders;
}

} // namespace rs::legacy_layout
