//
// SceneRegistry.cpp
//
#include "SceneRegistry.h"

#include <algorithm>
#include <utility>

namespace rs::world {

namespace {

int32_t SwitchValueAt(const std::vector<int32_t>& options, size_t index) {
    return index < options.size() ? options[index] : 0;
}

// 範囲外の番号は0として比べる。
bool SameSwitchValues(const std::vector<int32_t>& a, const std::vector<int32_t>& b) {
    const size_t count = std::max(a.size(), b.size());
    for (size_t index = 0; index < count; ++index) {
        if (SwitchValueAt(a, index) != SwitchValueAt(b, index)) return false;
    }
    return true;
}

} // namespace

Guid SceneRegistry::AddEntity(SceneEntity entity) {
    entity.guid = GenerateGuid();
    const Guid guid = entity.guid;
    const bool persistent = IsUserPlacement(entity);
    entities_.push_back(std::move(entity));
    guidToIndex_[guid] = entities_.size() - 1;
    MarkStructureChanged(persistent);
    return guid;
}

Guid SceneRegistry::RestoreEntity(SceneEntity entity) {
    // .rs2取り込みのように元データがGUIDを持たない経路でもここへ来るため、
    // 未採番なら発番する(既存のGUIDは.rsl再読込での同一性のため保持する)。
    // 同じguidが既にいるときは振り直す(索引が上書きされて片方が引けなくなるのを避ける)。
    if (GuidIsNil(entity.guid) || guidToIndex_.count(entity.guid) > 0) entity.guid = GenerateGuid();
    const Guid guid = entity.guid;
    const bool persistent = IsUserPlacement(entity);
    entities_.push_back(std::move(entity));
    guidToIndex_[guid] = entities_.size() - 1;
    MarkStructureChanged(persistent);
    return guid;
}

Guid SceneRegistry::RestoreEntityAt(size_t index, SceneEntity entity) {
    if (GuidIsNil(entity.guid) || guidToIndex_.count(entity.guid) > 0) entity.guid = GenerateGuid();
    const Guid guid = entity.guid;
    const bool persistent = IsUserPlacement(entity);
    const size_t position = std::min(index, entities_.size());
    entities_.insert(entities_.begin() + static_cast<std::ptrdiff_t>(position), std::move(entity));
    RebuildIndex();
    MarkStructureChanged(persistent);
    return guid;
}

void SceneRegistry::RemoveEntity(const Guid& guid) {
    const std::unordered_map<Guid, size_t, GuidHash>::iterator found = guidToIndex_.find(guid);
    if (found == guidToIndex_.end()) return;
    const bool persistent = IsUserPlacement(entities_[found->second]);
    entities_.erase(entities_.begin() + static_cast<std::ptrdiff_t>(found->second));
    // eraseで後続要素のインデックスが全てずれるため、マップを丸ごと再構築する
    // (削除は稀な操作なのでO(N)再構築でよい)。
    RebuildIndex();
    MarkStructureChanged(persistent);
}

void SceneRegistry::RemoveByCategory(SceneEntityCategory category) {
    RemoveUserPlacementsIf([category](const SceneEntity& e) { return e.category == category; });
}

void SceneRegistry::UpdatePlacement(const Guid& guid, ScenePlacement placement) {
    const std::unordered_map<Guid, size_t, GuidHash>::iterator found = guidToIndex_.find(guid);
    if (found == guidToIndex_.end()) return;
    entities_[found->second].placement = std::move(placement);
    ++entities_[found->second].placementRevision;
}


void SceneRegistry::CommitPlacement(const Guid& guid, ScenePlacement placement) {
    const std::unordered_map<Guid, size_t, GuidHash>::iterator found = guidToIndex_.find(guid);
    if (found == guidToIndex_.end()) return;
    SceneEntity& entity = entities_[found->second];
    const FreePlacement* currentFree = std::get_if<FreePlacement>(&entity.placement);
    const FreePlacement* nextFree = std::get_if<FreePlacement>(&placement);
    if (currentFree != nullptr && nextFree != nullptr &&
        currentFree->position.x == nextFree->position.x && currentFree->position.y == nextFree->position.y &&
        currentFree->position.z == nextFree->position.z && currentFree->yawDeg == nextFree->yawDeg &&
        currentFree->pitchDeg == nextFree->pitchDeg && currentFree->rollDeg == nextFree->rollDeg) return;
    bool alreadyPending = false;
    for (const PlacementChange& change : pendingPlacementChanges_) {
        if (change.entityId == guid) { alreadyPending = true; break; }
    }
    if (!alreadyPending) pendingPlacementChanges_.push_back({guid, entity.placement});
    entity.placement = std::move(placement);
    ++entity.placementRevision;
    ++revision_;
    if (IsUserPlacement(entity)) ++persistentRevision_;
}


void SceneRegistry::UpdatePlacementWithScene(const Guid& guid, ScenePlacement placement,
                                             size_t placementSceneIndex) {
    const std::unordered_map<Guid, size_t, GuidHash>::iterator found = guidToIndex_.find(guid);
    if (found == guidToIndex_.end()) return;
    entities_[found->second].placement = std::move(placement);
    entities_[found->second].placementSceneIndex = placementSceneIndex;
    ++entities_[found->second].placementRevision;
}

void SceneRegistry::RecordSwitchChange(const Guid& guid, const std::vector<int32_t>& previousOptions) {
    // 同じ個体が続けて変わっても、積み直しに要るのは最初の変更前の値だけ。
    bool alreadyPending = false;
    for (const SwitchChange& change : pendingSwitchChanges_) {
        if (change.entityId == guid) { alreadyPending = true; break; }
    }
    if (!alreadyPending) pendingSwitchChanges_.push_back({guid, previousOptions});
}

void SceneRegistry::SetSwitchOption(const Guid& guid, size_t index, int32_t value) {
    const std::unordered_map<Guid, size_t, GuidHash>::iterator found = guidToIndex_.find(guid);
    if (found == guidToIndex_.end()) return;
    SceneEntity& entity = entities_[found->second];
    if (SwitchValueAt(entity.switchOptions, index) == value) return;
    // 上書きが効いている番号は、保存値を変えても表示用の値が変わらない。
    const bool displayFollows = !IsDisplayOverridden(guid, index);
    std::vector<int32_t> previousDisplay;
    if (displayFollows) previousDisplay = DisplaySwitchOptions(entity);
    if (index >= entity.switchOptions.size()) entity.switchOptions.resize(index + 1, 0);
    entity.switchOptions[index] = value;
    RebuildDisplayOptions(entity);
    if (IsUserPlacement(entity)) ++persistentRevision_;
    if (!displayFollows) return;
    RecordSwitchChange(guid, previousDisplay);
    ++revision_;
}

bool SceneRegistry::SetRuntimeSwitchOption(const Guid& guid, size_t index, int32_t value) {
    const std::unordered_map<Guid, size_t, GuidHash>::iterator found = guidToIndex_.find(guid);
    if (found == guidToIndex_.end()) return false;
    const SceneEntity& entity = entities_[found->second];
    RunSwitchOverrides& overrides = runtimeSwitchOverrides_[guid];
    const RunSwitchOverrides::iterator existing = overrides.find(index);
    if (existing != overrides.end() && existing->second == value) return false;
    if (!NotifiesRunOverrideChanges(entity)) {
        overrides[index] = value;
        return false;
    }
    // 上書きの値が今の表示と同じでも、表へは残す(以降の保存値の変更で表示が動かないようにする)。
    const bool displayChanges = SwitchValueAt(DisplaySwitchOptions(entity), index) != value;
    std::vector<int32_t> previousDisplay;
    if (displayChanges) previousDisplay = DisplaySwitchOptions(entity);
    overrides[index] = value;
    RebuildDisplayOptions(entity);
    if (!displayChanges) return false;
    RecordSwitchChange(guid, previousDisplay);
    ++revision_;
    return true;
}

bool SceneRegistry::ReplaceRuntimeSwitchOptions(const Guid& guid, RunSwitchOverrides overrides) {
    const SceneEntity* entity = FindEntity(guid);
    if (entity == nullptr) {
        runtimeSwitchOverrides_.erase(guid);
        displaySwitchOptions_.erase(guid);
        return false;
    }
    const std::unordered_map<Guid, RunSwitchOverrides, GuidHash>::iterator current = runtimeSwitchOverrides_.find(guid);
    const bool hadOverrides = current != runtimeSwitchOverrides_.end();
    if (overrides.empty() ? !hadOverrides : (hadOverrides && current->second == overrides)) return false;
    const bool notifies = NotifiesRunOverrideChanges(*entity);
    std::vector<int32_t> previousDisplay;
    if (notifies) previousDisplay = DisplaySwitchOptions(*entity);
    if (overrides.empty()) runtimeSwitchOverrides_.erase(guid);
    else runtimeSwitchOverrides_[guid] = std::move(overrides);
    RebuildDisplayOptions(*entity);
    if (!notifies || SameSwitchValues(previousDisplay, DisplaySwitchOptions(*entity))) return false;
    RecordSwitchChange(guid, previousDisplay);
    ++revision_;
    return true;
}

void SceneRegistry::ClearRuntimeSwitchOptions(const Guid& guid) {
    ReplaceRuntimeSwitchOptions(guid, {});
}

const std::vector<int32_t>& SceneRegistry::DisplaySwitchOptions(const SceneEntity& entity) const {
    const auto shown = displaySwitchOptions_.find(entity.guid);
    return shown == displaySwitchOptions_.end() ? entity.switchOptions : shown->second;
}

bool SceneRegistry::NotifiesRunOverrideChanges(const SceneEntity& entity) {
    // 車両のスロットは毎tick上書きを読み直すので通知が要らない。
    // 通知すると世代が進み、GPUの解放と再アップロードが起きる。
    return entity.category != SceneEntityCategory::Car;
}

bool SceneRegistry::IsDisplayOverridden(const Guid& guid, size_t index) const {
    if (!displaySwitchOptions_.contains(guid)) return false;
    const std::unordered_map<Guid, RunSwitchOverrides, GuidHash>::const_iterator overrides = runtimeSwitchOverrides_.find(guid);
    return overrides != runtimeSwitchOverrides_.end() && overrides->second.contains(index);
}

void SceneRegistry::RebuildDisplayOptions(const SceneEntity& entity) {
    const std::unordered_map<Guid, RunSwitchOverrides, GuidHash>::const_iterator overrides = runtimeSwitchOverrides_.find(entity.guid);
    if (overrides == runtimeSwitchOverrides_.end() || overrides->second.empty() || !NotifiesRunOverrideChanges(entity)) {
        displaySwitchOptions_.erase(entity.guid);
        return;
    }
    std::vector<int32_t>& display = displaySwitchOptions_[entity.guid];
    display = entity.switchOptions;
    for (const std::pair<const size_t, int32_t>& entry : overrides->second) {
        // 範囲外の0は伸ばさない(末尾の0の有無で別の値として扱わないため)。
        if (entry.first >= display.size()) {
            if (entry.second == 0) continue;
            display.resize(entry.first + 1, 0);
        }
        display[entry.first] = entry.second;
    }
}

const SceneRegistry::RunSwitchOverrides& SceneRegistry::RuntimeSwitchOverrides(const Guid& guid) const {
    static const RunSwitchOverrides kEmpty;
    const std::unordered_map<Guid, RunSwitchOverrides, GuidHash>::const_iterator found = runtimeSwitchOverrides_.find(guid);
    return found == runtimeSwitchOverrides_.end() ? kEmpty : found->second;
}

void SceneRegistry::ReplaceEntityPlugin(const Guid& guid, std::string folderUtf8,
                                        std::vector<int32_t> switchOptions) {
    const std::unordered_map<Guid, size_t, GuidHash>::iterator found = guidToIndex_.find(guid);
    if (found == guidToIndex_.end()) return;
    SceneEntity& entity = entities_[found->second];
    entity.folderUtf8 = std::move(folderUtf8);
    entity.switchOptions = std::move(switchOptions);
    runtimeSwitchOverrides_.erase(guid);
    displaySwitchOptions_.erase(guid);
    MarkStructureChanged(IsUserPlacement(entity));
}

const SceneEntity* SceneRegistry::FindEntity(const Guid& guid) const {
    const std::unordered_map<Guid, size_t, GuidHash>::const_iterator found = guidToIndex_.find(guid);
    return found == guidToIndex_.end() ? nullptr : &entities_[found->second];
}

std::vector<SceneRegistry::SwitchChange> SceneRegistry::TakePendingSwitchChanges() {
    std::vector<SwitchChange> taken;
    taken.swap(pendingSwitchChanges_);
    return taken;
}

std::vector<SceneRegistry::PlacementChange> SceneRegistry::TakePendingPlacementChanges() {
    std::vector<PlacementChange> taken;
    taken.swap(pendingPlacementChanges_);
    return taken;
}

void SceneRegistry::MarkStructureChanged(bool persistent) {
    ++revision_;
    ++structureRevision_;
    if (persistent) ++persistentRevision_;
}

void SceneRegistry::RemoveUserPlacementsIf(const std::function<bool(const SceneEntity&)>& matches) {
    const size_t before = entities_.size();
    entities_.erase(std::remove_if(entities_.begin(), entities_.end(),
                                    [&matches](const SceneEntity& e) {
                                        return IsUserPlacement(e) && matches(e);
                                    }),
                    entities_.end());
    if (entities_.size() != before) {
        RebuildIndex();
        MarkStructureChanged(true);
    }
}

void SceneRegistry::RebuildIndex() {
    guidToIndex_.clear();
    guidToIndex_.reserve(entities_.size());
    for (size_t i = 0; i < entities_.size(); ++i) {
        guidToIndex_[entities_[i].guid] = i;
    }
    // 消えた個体の上書きと表示用の値の控えは捨てる。
    std::erase_if(displaySwitchOptions_, [this](const auto& entry) { return !guidToIndex_.contains(entry.first); });
    std::erase_if(runtimeSwitchOverrides_, [this](const auto& entry) { return !guidToIndex_.contains(entry.first); });
}

} // namespace rs::world
