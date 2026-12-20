#pragma once

#include <map>

#include "GroupCommonSwitchSync.h"

namespace rs::app {

class SignalModelSet;

enum class SwitchLayer { Saved, RunOverride };

// PI単体表示だけに使い、配置物の発番とは共有しない予約ID。
inline constexpr rs::world::Guid kPreviewSwitchTarget = {
    0x53, 0x77, 0x69, 0x74, 0x63, 0x68, 0x50, 0x72,
    0x65, 0x76, 0x69, 0x65, 0x77, 0xff, 0xff, 0xff};

struct SwitchEditDependencies {
    rs::world::SceneRegistry* registry = nullptr;
    SignalModelSet* signalModels = nullptr;
    std::function<void(const rs::world::Guid&, std::size_t, std::int32_t)> writeSavedSignal;
    SwitchDefsLookup switchDefs;
    const std::vector<rs::legacy_pi::SwitchDef>* previewDefs = nullptr;
    std::map<std::string, std::int32_t>* previewValues = nullptr;

    // PluginSessionの定義を窓口へ取り込むとアプリ層の参照が循環するため、
    // 型が確定している呼び出し側で、単体表示の定義と値表を結ぶ。
    template<class Session>
    static SwitchEditDependencies ForPreview(Session& session) {
        SwitchEditDependencies dependencies;
        dependencies.previewDefs = &session.plugin.def.switches;
        dependencies.previewValues = &session.UserSwitches();
        return dependencies;
    }
};

class SwitchEditService {
public:
    explicit SwitchEditService(SwitchEditDependencies dependencies);
    void Set(const rs::world::Guid& target, SwitchLayer layer, std::size_t index, std::int32_t value) const;
    void ClearRunOverrides(const rs::world::Guid& target) const;

private:
    SwitchEditDependencies dependencies_;
};

} // namespace rs::app
