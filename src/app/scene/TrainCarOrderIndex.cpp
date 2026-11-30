#include "TrainCarOrderIndex.h"

#include <algorithm>

#include "../../world/scene/SceneRegistry.h"

namespace rs::app {

const TrainCarOrderIndex::Entry* TrainCarOrderIndex::Find(
    const rs::world::SceneRegistry& registry, rs::world::TrainId trainId) {
    if (registry_ != &registry || structureRevision_ != registry.StructureRevision()) {
        entries_.clear();
        std::unordered_map<rs::world::TrainId, std::vector<const rs::world::SceneEntity*>,
                           rs::world::GuidHash> groups;
        for (const rs::world::SceneEntity& entity : registry.Entities()) {
            if (entity.category == rs::world::SceneEntityCategory::Car) {
                groups[entity.trainId].push_back(&entity);
            }
        }
        for (auto& [id, cars] : groups) {
            std::sort(cars.begin(), cars.end(),
                      [](const rs::world::SceneEntity* left, const rs::world::SceneEntity* right) {
                          return left->carOrder < right->carOrder;
                      });
            Entry& entry = entries_[id];
            entry.entityIds.reserve(cars.size());
            entry.reversed.reserve(cars.size());
            for (const rs::world::SceneEntity* car : cars) {
                entry.entityIds.push_back(car->guid);
                entry.reversed.push_back(car->reversed);
            }
        }
        registry_ = &registry;
        structureRevision_ = registry.StructureRevision();
    }
    const auto found = entries_.find(trainId);
    return found != entries_.end() ? &found->second : nullptr;
}

void TrainCarOrderIndex::Clear() {
    registry_ = nullptr;
    structureRevision_ = 0;
    entries_.clear();
}

} // namespace rs::app
