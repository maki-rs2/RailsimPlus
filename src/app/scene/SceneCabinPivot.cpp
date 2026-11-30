//
// SceneCabinPivot.cpp - 運転台視点のカブピボット(FrontCabin/TailCabin)解決
// (SceneTrainController.h宣言、SceneTrainController.cpp/SceneTrainRenderSubmit.cppから
// 分離)。
//
#include "SceneTrainController.h"
#include "../camera/CameraFollowRotation.h"

#include <cstring>

#include "../../plugins/schema/PluginSchema.h"

namespace rs::app {

namespace {

// def.partsの中から label と一致するパーツのワールド行列(partWorlds添字は
// defParts添字と同一)を返す。_LOCAL/_WORLD等のシステム名は恒等行列扱いする
// (rs::legacy_pi::resolveJoint3D/DynamicJointPlacementと同じ規約)。
bool ResolveJointFrame(const std::vector<rs::legacy_pi::ModelPart>& defParts,
                      const std::vector<rs::core::Mat4>& partWorlds, const std::string& label,
                      rs::core::Mat4& out) {
    if (rs::legacy_pi::IsSystemJointTargetName(label)) {
        out = rs::core::Mat4::Identity();
        return true;
    }
    for (size_t i = 0; i < defParts.size() && i < partWorlds.size(); ++i) {
        if (defParts[i].label == label) {
            out = partWorlds[i];
            return true;
        }
    }
    return false;
}

} // namespace

bool SelectCabinLeadCar(const std::vector<bool>& carReversedInOrder, bool travelReversed,
                        size_t& outLeadIndex, bool& outTailCabin) {
    if (carReversedInOrder.empty()) return false;
    outLeadIndex = travelReversed ? carReversedInOrder.size() - 1 : 0;
    outTailCabin = travelReversed != carReversedInOrder[outLeadIndex];
    return true;
}

bool ResolveCabinLeadCarEntityId(const rs::world::SceneRegistry& registry, TrainId trainId,
                                 bool travelReversed, rs::world::Guid& outLeadCarEntityId,
                                 bool& outTailCabin) {
    TrainCarOrderIndex index;
    return ResolveCabinLeadCarEntityId(index, registry, trainId, travelReversed,
                                       outLeadCarEntityId, outTailCabin);
}

bool ResolveCabinLeadCarEntityId(TrainCarOrderIndex& index,
                                 const rs::world::SceneRegistry& registry, TrainId trainId,
                                 bool travelReversed, rs::world::Guid& outLeadCarEntityId,
                                 bool& outTailCabin) {
    const TrainCarOrderIndex::Entry* entry = index.Find(registry, trainId);
    if (entry == nullptr) return false;
    size_t leadIndex = 0;
    if (!SelectCabinLeadCar(entry->reversed, travelReversed, leadIndex, outTailCabin)) return false;
    outLeadCarEntityId = entry->entityIds[leadIndex];
    return true;
}

const SceneSlotPool::Slot* FindTrainCarSlot(const std::vector<SceneSlotPool::Slot>& slots,
                                            const rs::world::Guid& carEntityId) {
    for (const SceneSlotPool::Slot& candidate : slots) {
        if (candidate.used && candidate.isTrainCar && candidate.entityId == carEntityId) return &candidate;
    }
    return nullptr;
}

const SceneSlotPool::Slot* SceneTrainController::ResolveLeadCarSlot(
    const rs::world::SceneRegistry& registry, const std::vector<Slot>& slots,
    TrainId trainId, bool travelReversed, bool& outTailCabin) const {
    rs::world::Guid leadCarEntityId = rs::world::NilGuid();
    if (!ResolveCabinLeadCarEntityId(carOrderIndex_, registry, trainId, travelReversed,
                                     leadCarEntityId, outTailCabin)) {
        return nullptr;
    }
    const auto found = leadCarSlotIndices_.find(trainId);
    if (found != leadCarSlotIndices_.end() && found->second < slots.size()) {
        const Slot& slot = slots[found->second];
        if (slot.used && slot.isTrainCar && slot.entityId == leadCarEntityId) return &slot;
    }
    const SceneSlotPool::Slot* slot = FindTrainCarSlot(slots, leadCarEntityId);
    if (slot != nullptr) {
        leadCarSlotIndices_[trainId] = static_cast<size_t>(slot - slots.data());
    } else {
        leadCarSlotIndices_.erase(trainId);
    }
    return slot;
}

bool SceneTrainController::ResolveCarFollowPose(const std::vector<SceneSlotPool::Slot>& slots,
                          const rs::world::Guid& carEntityId, CarFollowPose& out) const {
    const SceneSlotPool::Slot* slot = FindTrainCarSlot(slots, carEntityId);
    if (slot == nullptr) return false;
    const SceneSlotPool::CarRenderSnapshot& car = slot->carSnapshot;
    if (!car.carPickValid || !car.carVisible) return false;

    // 箱は車体の行列(carPickFrame)のローカル座標。上面の中央をワールドへ置く(row-vector: v' = v * M)。
    const double localX = (static_cast<double>(car.carPickAabbMin[0]) + car.carPickAabbMax[0]) * 0.5;
    const double localY = car.carPickAabbMax[1];
    const double localZ = (static_cast<double>(car.carPickAabbMin[2]) + car.carPickAabbMax[2]) * 0.5;
    const float* frame = car.carPickFrame.m;
    out.anchor = {localX * frame[0] + localY * frame[4] + localZ * frame[8] + frame[12],
                  localX * frame[1] + localY * frame[5] + localZ * frame[9] + frame[13],
                  localX * frame[2] + localY * frame[6] + localZ * frame[10] + frame[14]};
    out.rotation = {{frame[0], frame[1], frame[2]}, {frame[4], frame[5], frame[6]},
                    {frame[8], frame[9], frame[10]}};
    return true;
}

bool SceneTrainController::ResolveCabinPivot(const rs::world::SceneRegistry& registry,
                                             const std::vector<SceneSlotPool::Slot>& slots,
                                             TrainId trainId, bool travelReversed,
                                             bool& outTailCabin,
                                             rs::core::Mat4& outPivotWorld) const {
    const SceneSlotPool::Slot* slot = ResolveLeadCarSlot(registry, slots, trainId, travelReversed, outTailCabin);
    if (slot == nullptr || !slot->carSnapshot.carSnapshotValid ||
        slot->carSnapshot.carDefPartWorlds.empty()) {
        return false;
    }

    // 4. 明示/フォールバックいずれかで確定済みのJoint3DRefを選ぶ
    //    (PluginSchema.cppのResolveCabinFallbackが読込時に補完済み)。
    const rs::legacy_pi::TrainInfo& trainInfo = slot->session.plugin.def.trainInfo;
    const rs::legacy_pi::Joint3DRef* joint =
        outTailCabin ? (trainInfo.hasTailCabin ? &trainInfo.tailCabin : nullptr)
                     : (trainInfo.hasFrontCabin ? &trainInfo.frontCabin : nullptr);
    if (joint == nullptr) return false;

    // 5. target/DirLink/UpLinkのラベルをdef.partsのワールド行列へ解決する。
    const std::vector<rs::legacy_pi::ModelPart>& defParts = slot->session.plugin.def.parts;
    const std::vector<rs::core::Mat4>& partWorlds = slot->carSnapshot.carDefPartWorlds;
    rs::core::Mat4 targetFrame{}, dirFrame{}, upFrame{};
    if (!ResolveJointFrame(defParts, partWorlds, joint->target, targetFrame) ||
        !ResolveJointFrame(defParts, partWorlds, joint->dirLink, dirFrame) ||
        !ResolveJointFrame(defParts, partWorlds, joint->upLink, upFrame)) {
        return false;
    }

    float outWorld[16];
    rs::legacy_pi::ComposeJoint3DWorld(*joint, dirFrame.m, upFrame.m, targetFrame.m, outWorld);
    std::memcpy(outPivotWorld.m, outWorld, sizeof(outWorld));
    return true;
}

} // namespace rs::app
