#include "PointDiaCommand.h"

#include <utility>

#include "../../world/alignment/TrackGraph.h"

namespace rs::editor {

namespace {

using rs::world::TrackNode;

// Apply と Revert が同じ一覧を使う。
struct PointDiaFields {
    template <class Visit>
    void operator()(Visit visit) const {
        visit(MakeFieldLink(&PointDiaDelta::name, &TrackNode::pointName));
        visit(MakeFieldLink(&PointDiaDelta::stationId, &TrackNode::pointStationId));
        visit(MakeFieldLink(&PointDiaDelta::routine, &TrackNode::pointRoutine));
        visit(MakeFieldLink(&PointDiaDelta::formationRoutines, &TrackNode::pointFormationRoutines));
        visit(MakeFieldLink(&PointDiaDelta::tagRoutines, &TrackNode::pointTagRoutines));
        visit(MakeFieldLink(&PointDiaDelta::conditions, &TrackNode::pointConditions));
        visit(MakeFieldLink(&PointDiaDelta::formationConditions, &TrackNode::pointFormationConditions));
        visit(MakeFieldLink(&PointDiaDelta::tagConditions, &TrackNode::pointTagConditions));
    }
};

} // namespace

SetPointDiaCommand::SetPointDiaCommand(rs::world::Guid nodeId, PointDiaDelta delta)
    : nodeId_(nodeId), delta_(std::move(delta)) {}

// delta に設定されている項目だけを適用し、変更前の値を oldValues_ へ保存する。
void SetPointDiaCommand::Apply(rs::world::TrackGraph& graph) {
    const auto found = graph.nodes.find(nodeId_);
    if (found == graph.nodes.end()) {
        hadOld_ = false;
        return;
    }
    rs::world::TrackNode& node = found->second;
    oldValues_ = {};
    ApplyFieldLinks(delta_, node, oldValues_, PointDiaFields{});
    hadOld_ = true;
}

void SetPointDiaCommand::Revert(rs::world::TrackGraph& graph) {
    const auto found = graph.nodes.find(nodeId_);
    if (!hadOld_ || found == graph.nodes.end()) return;
    rs::world::TrackNode& node = found->second;
    RestoreFieldLinks(oldValues_, node, PointDiaFields{});
}

} // namespace rs::editor
