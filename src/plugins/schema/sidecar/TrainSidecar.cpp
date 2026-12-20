//
// TrainSidecar.cpp - 列車向けプラグイン拡張JSONの読込
//
#include "TrainSidecar.h"

#include <set>

#include "PluginSidecarParsing.h"
#include "../../../platform/text/Encoding.h"

namespace rs::legacy_pi::sidecar {

TrainSidecar LoadTrainSidecar(const std::wstring& pluginFolder) {
    TrainSidecar sidecar;
    rs::legacy_pi::Diagnostics diag;
    const std::string diagContext = rs::platform_text::WideToUtf8(pluginFolder);
    const std::optional<nlohmann::json> root = ReadSidecarJsonFile(
        pluginFolder, kTrainSidecarFileName, diagContext, diag);
    if (!root.has_value()) {
        sidecar.diagnostics = diag.Items();
        return sidecar;
    }

    const std::set<std::string> kReservedKeys{"sounds"};
    sidecar.table = ParseSwitchMappingTable(*root, kReservedKeys, diagContext, diag);
    if (root->contains("sounds")) {
        sidecar.hasSounds = true;
        sidecar.soundsRawJson = (*root)["sounds"].dump();
    }
    sidecar.loaded = true;
    sidecar.diagnostics = diag.Items();
    return sidecar;
}

std::vector<std::string> CollectTrainRunInfoSwitchLabels(const TrainSidecar& sidecar) {
    if (!sidecar.loaded) return {};
    std::set<std::string> labels;
    for (const auto* table : {&sidecar.table.type, &sidecar.table.destination, &sidecar.table.lineName}) {
        if (!table->has_value()) continue;
        for (const auto& [value, assignment] : (*table)->entries)
            for (const auto& [label, option] : assignment) labels.insert(label);
    }
    for (const auto* table : {&sidecar.table.trainNumber, &sidecar.table.dutyNumber}) {
        if (!table->has_value()) continue;
        for (const DigitSwitchDigit& digit : **table) labels.insert(digit.switchLabel);
    }
    return {labels.begin(), labels.end()};
}

} // namespace rs::legacy_pi::sidecar
