#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../world/alignment/Guid.h"
#include "../../plugins/schema/sidecar/SwitchAssignmentResolve.h"
#include "../../world/scene/SceneEntity.h"
#include "../../world/scene/TrainId.h"
#include "../../world/scene/TrainRunInfoRegistry.h"

namespace rs::world {
struct TrackGraph;
class SceneRegistry;
}

namespace rs::app {
class StaticMeshCache;

// 駅の個体へ書くスイッチの割り当てと、その解決に使う定義。
struct StationAssignmentTarget {
    const std::vector<rs::legacy_pi::SwitchDef>* switchDefs = nullptr;
    rs::legacy_pi::sidecar::SwitchAssignment assignment;
};

// 駅の個体と列車の運行情報から、書く割り当てを決める。書くものが無ければ nullopt。
using StationAssignmentResolver = std::function<std::optional<StationAssignmentTarget>(
    const rs::world::SceneEntity&, const rs::world::TrainRunInfo&)>;

// 列車ごとに、最後に近づいた/着いた番線とその運行情報を持ち、駅の個体の上書きを決める。
// 駅の表示は、その駅の番線を持つ列車のうち、いちばん新しく近づいた/着いた列車のもの。
class StationRunInfoDispatcher {
public:
    // 運行表示は保存値と分け、定義の取得元にレジストリの書き換えを持ち込まない。
    // 個体の上書きの表を、割り当てから作った表へ丸ごと差し替える。
    bool ApplySwitchAssignment(
        rs::world::SceneRegistry& registry, const rs::world::Guid& entityId,
        const std::vector<rs::legacy_pi::SwitchDef>& switchDefs,
        const rs::legacy_pi::sidecar::SwitchAssignment& assignment,
        const std::string& folderUtf8);

    void MarkPlatformLocked(rs::world::TrainId trainId, const rs::world::Guid& platformId,
                            const rs::world::TrainRunInfo& info);
    void MarkPlatformArrived(rs::world::TrainId trainId, const rs::world::Guid& platformId,
                             const rs::world::TrainRunInfo& info);
    void MarkPlatformDeparted(rs::world::TrainId trainId);
    // 列車が消えたとき、その列車の割り当てを外す。
    void RemoveTrain(rs::world::TrainId trainId);
    // 保留中の通知と列車ごとの割り当てを全部捨てる(レイアウトの読み直し用)。
    void Clear();

    void ApplyDirtyEvents(rs::world::SceneRegistry& registry, StaticMeshCache& cache,
                          const rs::world::TrackGraph& graph);
    void ApplyDirtyEvents(rs::world::SceneRegistry& registry, const rs::world::TrackGraph& graph,
                          const StationAssignmentResolver& resolver);

private:
    struct TrainStationEntry {
        rs::world::Guid platformId;
        rs::world::TrainRunInfo runInfo;
        uint64_t serial = 0;
    };

    void SetEntry(rs::world::TrainId trainId, const rs::world::Guid& platformId,
                  const rs::world::TrainRunInfo& info);
    // 影響を受けた駅の個体を、今の割り当てから決め直す。
    void ReconcileStation(rs::world::SceneRegistry& registry, const rs::world::TrackGraph& graph,
                          const rs::world::Guid& stationEntity,
                          const StationAssignmentResolver& resolver);

    std::unordered_map<rs::world::TrainId, TrainStationEntry, rs::world::GuidHash> entries_;
    // 割り当てが変わった番線。決め直す駅を、適用のときにここから引く。
    std::vector<rs::world::Guid> dirtyPlatforms_;
    uint64_t nextSerial_ = 0;
    // 最後に見たレジストリの構成の世代。
    std::optional<uint64_t> seenStructureRevision_;
};

} // namespace rs::app
