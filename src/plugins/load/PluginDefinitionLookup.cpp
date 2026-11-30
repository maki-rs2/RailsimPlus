#include "PluginDefinitionLookup.h"

#include "PluginPaths.h"
#include "../schema/PluginSchema.h"
#include "../schema/Rs1PluginConvert.h"
#include "../schema/parser/Parser.h"
#include "../../platform/text/Encoding.h"

namespace rs::legacy_plugin {
rs::legacy_pi::ParsedDefinitionResult ParsePluginDefinitionFile(const std::wstring& defFile) {
    return rs::legacy_pi::GetPluginDefinitionCache().Get(defFile, [&defFile]() {
        rs::legacy_pi::ParsedDefinitionResult result;
        rs::legacy_pi::Diagnostics diagnostics;
        bool readOk = false;
        std::string text = rs::platform_text::ReadFileAsUtf8(defFile, readOk);
        if (!readOk) {
            diagnostics.Error(0, 0, "ファイルを開けません");
        } else {
            const rs::legacy_pi::PluginType type =
                rs::legacy_pi::Rs1PluginTypeFromPath(rs::platform_text::WideToUtf8(defFile));
            if (type != rs::legacy_pi::PluginType::Unknown)
                text = rs::legacy_pi::ConvertRs1Plugin(text, type, diagnostics);
        }
        rs::legacy_pi::PiDocument doc = rs::legacy_pi::Parse(text, diagnostics);
        result.diagItems = diagnostics.Items();
        if (doc.nodes.empty()) return result;
        result.def = rs::legacy_pi::BuildPluginDefinition(std::move(doc));
        result.ok = true;
        return result;
    });
}

rs::legacy_pi::ParsedDefinitionResult LoadPluginDefinition(const std::string& folderUtf8) {
    const std::vector<std::wstring> definitionFiles = FindDefinitionFiles(rs::platform_text::Utf8ToWide(folderUtf8));
    if (definitionFiles.empty()) return {};
    return ParsePluginDefinitionFile(definitionFiles.front());
}
} // namespace rs::legacy_plugin
