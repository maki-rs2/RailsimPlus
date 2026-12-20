#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../../plugins/schema/sidecar/PluginSidecarCommon.h"
#include "../../world/scene/TrainRunInfoRegistry.h"

namespace rs::legacy_pi {
struct SwitchDef;
namespace sidecar { struct TrainSidecar; }
}

namespace rs::world { class SceneRegistry; }

namespace rs::app {

class TrainRunInfoSwitchCache {
public:
    using SidecarGetter = std::function<const rs::legacy_pi::sidecar::TrainSidecar&(const std::string&)>;

    // 運行情報の比較と世代の確認は、車両ループの前に編成ごとに1回行う。
    void PrepareTrain(rs::world::TrainId trainId, const rs::world::TrainRunInfo* runInfo,
                      uint64_t generation);
    const rs::legacy_pi::sidecar::SwitchAssignment& AssignmentFor(
        rs::world::TrainId trainId, const rs::world::Guid& carId, const std::string& folder,
        const std::string& definitionFile, const std::vector<rs::legacy_pi::SwitchDef>& switchDefs, const SidecarGetter& getSidecar,
        rs::world::SceneRegistry& registry);
    void Remove(rs::world::TrainId trainId);
    void Clear();

private:
    // 車両ごとの割り当ての控え。作ったときのフォルダと定義ファイルも持ち、プラグインを置き換えたら使わない。
    struct CarAssignment {
        std::string folder;
        std::string definitionFile;
        rs::legacy_pi::sidecar::SwitchAssignment assignment;
    };
    struct TrainEntry {
        rs::world::TrainRunInfo runInfo;
        std::unordered_map<rs::world::Guid, CarAssignment, rs::world::GuidHash> cars;
    };
    std::unordered_map<rs::world::TrainId, TrainEntry, rs::world::GuidHash> trains_;
    std::unordered_set<std::string> warnedFolders_;
    uint64_t generation_ = 0;
};

} // namespace rs::app
