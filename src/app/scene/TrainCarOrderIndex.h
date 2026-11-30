//
// TrainCarOrderIndex.h - 編成ごとの車両を連結順に並べた索引
//
// 先頭車の解決は毎フレーム編成の数だけ呼ばれるので、全エンティティの走査は
// レジストリの構成(StructureRevision)が変わったときだけにする。位置の更新では構成は変わらない。
//
#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "../../world/scene/TrainId.h"

namespace rs::world {
class SceneRegistry;
}

namespace rs::app {

class TrainCarOrderIndex {
public:
    struct Entry {
        std::vector<rs::world::Guid> entityIds;
        std::vector<bool> reversed;
    };

    const Entry* Find(const rs::world::SceneRegistry& registry, rs::world::TrainId trainId);
    void Clear();

private:
    const rs::world::SceneRegistry* registry_ = nullptr;
    uint64_t structureRevision_ = 0;
    std::unordered_map<rs::world::TrainId, Entry, rs::world::GuidHash> entries_;
};

} // namespace rs::app
