//
// StaticBandedSceneryInstances.cpp
//
#include "StaticBandedSceneryInstances.h"

#include <algorithm>
#include <cstring>

#include "StaticInstanceKey.h"

namespace rs::app {

namespace {

// 行列の作り直しに使うのは基準姿勢の向きだけで、視点の位置は使わない(位置が追従するものは扱わない)。
bool SameOrientation(const rs::core::Mat4& a, const rs::core::Mat4& b) {
    constexpr size_t kRotationBytes = 12 * sizeof(float); // 行ベクトル規約の4x4の、平行移動より前の3行
    return std::memcmp(a.m, b.m, kRotationBytes) == 0;
}

} // namespace

void StaticBandedSceneryInstances::Reset() {
    assigner_.Clear();
    worlds_.clear();
    groupOfMember_.clear();
    inverses_.clear();
    facings_.clear();
    facingKeys_.clear();
    facingMembers_.clear();
    pendingFacingKeys_.clear();
    appliedFrames_.reset();
}

size_t StaticBandedSceneryInstances::AddGroup(const std::string& baseKey,
                                              const StaticMeshVariantSet& variants) {
    const size_t group = assigner_.AddGroup(baseKey, variants.bandStarts, variants.variantOfBand,
                                            variants.variants.size(), variants.sharedStateMask);
    facings_.resize(group + 1);
    facings_[group] = variants.facing;
    if (variants.facing) {
        for (size_t i = 0; i < variants.variants.size(); ++i) {
            facingKeys_[MakeStaticVariantKey(baseKey, i, variants.variants.size())] = group;
        }
    }
    return group;
}

void StaticBandedSceneryInstances::AddMember(size_t groupIndex, const float world[16],
                                             const rs::world::Guid& id) {
    const float position[3] = {world[12], world[13], world[14]};
    const size_t member = assigner_.AddMember(groupIndex, position);
    worlds_.emplace_back();
    inverses_.push_back(rs::core::Mat4::Identity());
    groupOfMember_.push_back(groupIndex);
    SetWorld(member, world);
    if (facings_[groupIndex]) facingMembers_[id] = member;
}

bool StaticBandedSceneryInstances::MoveFacingMember(const rs::world::Guid& id, const float world[16]) {
    const auto found = facingMembers_.find(id);
    if (found == facingMembers_.end()) return false;
    const float position[3] = {world[12], world[13], world[14]};
    const std::string key = assigner_.MoveMember(found->second, position);
    if (!key.empty()) pendingFacingKeys_.insert(key);
    SetWorld(found->second, world);
    return true;
}

void StaticBandedSceneryInstances::SetWorld(size_t member, const float world[16]) {
    std::copy(world, world + 16, worlds_[member].begin());
    if (!facings_[groupOfMember_[member]]) return;
    rs::core::Mat4 placement{};
    std::copy(world, world + 16, placement.m);
    inverses_[member] = rs::core::Mat4::Identity();
    rs::core::InvertMat4(placement, inverses_[member]);
}

void StaticBandedSceneryInstances::SetView(const float eye[3], float viewerFovYRadians) {
    std::copy(eye, eye + 3, eye_);
    fovYRadians_ = viewerFovYRadians;
    hasView_ = true;
}

size_t StaticBandedSceneryInstances::ApplyPending(
    double nowSeconds, double intervalSeconds, const rs::world::SceneSharedSwitchValues& shared,
    const ClearKeysFn& clearKeys, const AddInstanceFn& addInstance) {
    if (!hasView_ || assigner_.MemberCount() == 0) return 0;
    if (!assigner_.DueForUpdate(nowSeconds, intervalSeconds, shared)) return 0;
    const std::unordered_set<std::string> changedKeys =
        assigner_.Update(eye_, fovYRadians_, nowSeconds, shared);
    if (changedKeys.empty()) return 0;
    std::unordered_set<std::string> fixedKeys;
    for (const std::string& key : changedKeys) {
        (facingKeys_.contains(key) ? pendingFacingKeys_ : fixedKeys).insert(key);
    }
    if (!fixedKeys.empty()) clearKeys(fixedKeys);
    for (const std::string& key : fixedKeys) {
        for (const size_t member : assigner_.MembersOfKey(key)) {
            addInstance(key, worlds_[member].data());
        }
    }
    return changedKeys.size();
}

size_t StaticBandedSceneryInstances::ApplyViewFacing(const SystemJointFrames& world, const ReplaceFn& replace) {
    if (facingKeys_.empty()) return 0;
    const bool cameraTurned = !appliedFrames_ || !SameOrientation(appliedFrames_->camera, world.camera);
    const bool lightTurned = !appliedFrames_ || !SameOrientation(appliedFrames_->light, world.light);
    if (cameraTurned || lightTurned) {
        for (const auto& [key, group] : facingKeys_) {
            const ViewFacing& facing = *facings_[group];
            if ((cameraTurned && facing.Uses(&SystemJointFrames::camera)) ||
                (lightTurned && facing.Uses(&SystemJointFrames::light))) {
                pendingFacingKeys_.insert(key);
            }
        }
        appliedFrames_ = world;
    }
    for (const std::string& key : pendingFacingKeys_) {
        const ViewFacing& facing = *facings_[facingKeys_.at(key)];
        facingScratch_.clear();
        for (const size_t member : assigner_.MembersOfKey(key)) {
            rs::core::Mat4 placement{};
            std::copy(worlds_[member].begin(), worlds_[member].end(), placement.m);
            const rs::core::Mat4 oriented = ViewFacingWorld(facing, world, placement, inverses_[member]);
            rs::render::OrientedInstance& instance = facingScratch_.emplace_back();
            std::copy(oriented.m, oriented.m + 16, instance.world);
            std::copy(placement.m, placement.m + 16, instance.placement);
        }
        replace(key, facingScratch_);
    }
    const size_t replaced = pendingFacingKeys_.size();
    pendingFacingKeys_.clear();
    return replaced;
}

} // namespace rs::app
