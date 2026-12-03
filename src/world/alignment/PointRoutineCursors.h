//
// PointRoutineCursors.h - ポイントのルーチン・条件の評価に使う文脈とカーソル。
//
#pragma once

#include <optional>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "TrackTraversal.h"
#include "../scene/TrainId.h"
#include "Guid.h"

namespace rs::world {

struct TrackNode;

// 条件レイヤ評価に必要な文脈。呼び出し側(TrainRuntime.cpp)が組み立てる。
struct PointConditionContext {
    TrainId trainId = NilGuid();
    const std::vector<int>* trainTagIds = nullptr;
    const std::unordered_set<Guid, GuidHash>* previousOccupiedBlocks = nullptr;
    double nowAbsSeconds = 0.0;
    Guid formationId = NilGuid();
};

// 保存する進行状態だけを持ち、乱数生成器は含めない。
struct PointRoutineCursorsSnapshot {
    std::unordered_map<Guid, std::unordered_map<int, int>, GuidHash> layerCursors;
    std::unordered_map<Guid, std::unordered_map<TrainId, int, GuidHash>, GuidHash> trainCursors;
    std::unordered_map<TrainId, NodeSlotOverride, GuidHash> seekDecisions;
    std::unordered_map<TrainId, NodeSlotOverride, GuidHash> heldDecisions;
};

// ポイントルーチンのカーソル保持。DiaRuntimeのroutineCursor_/trainRoutineCursor_と
// 同じ二本立て(層別/編成別)。編成別ルーチンを共有カーソルで消費すると他編成の順番が
// 進むため分ける。
struct PointRoutineCursors {
    std::unordered_map<Guid, std::unordered_map<int, int>, GuidHash> layerCursors;
    std::unordered_map<Guid, std::unordered_map<TrainId, int, GuidHash>, GuidHash> trainCursors;

    // 直近のspan構築(ResolveSeekAheadPointRoutines)で「編成が到達済みとして
    // 開通先を確定した」分岐node/面ごとの決定(共有activeSlotへは書き込まない、
    // 列車ごとの決定)。編成ごとに保持する。次回のspan構築時、この中に既に決定が
    // あるnode/面は再Dequeueせず、その決定値をそのまま使う(=RailSim II のAddSeekが
    // 「前回passのseek集合に含まれていたか」を返すのと同じ規則)。読み取り専用の
    // 前方探索(TrackForwardScan/WarpForwardScan)へslotOverrideとして渡すことで、
    // 物理到達前でも先読み結果に一貫した経路を見せる。
    std::unordered_map<TrainId, NodeSlotOverride, GuidHash> seekDecisions;

    // 在線ガードが掛かっている間、先読みで決めた開通先を預かっておく場所。ガード中の
    // 分岐はseekDecisionsへ入れない(入れると先読みspanは新しい開通をたどるのに、実際の
    // 走行はactiveSlot=古い開通をたどってずれる)。ガードが外れたとき、ここの決定を
    // そのまま使い、ルーチンのカーソルを消費し直さない。
    std::unordered_map<TrainId, NodeSlotOverride, GuidHash> heldDecisions;

    // ランダム要素(PointRoutineElement::random)の左右を決める乱数。シード固定で、
    // Clear()で初期状態へ戻るため同じ運行は再現できる。
    std::mt19937_64 rng{kRandomSeed};
    static constexpr std::mt19937_64::result_type kRandomSeed = 20260509;

    void Clear();
    void RemoveTrain(TrainId trainId);
};

}  // namespace rs::world
