#include "SpeedSignalCommand.h"
#include "CommandLookup.h"

#include <algorithm>
#include <utility>
#include "../../world/alignment/TrackGraph.h"

namespace rs::editor {

AddSpeedSignalCommand::AddSpeedSignalCommand(rs::world::SpeedSignal signal)
    : signal_(std::move(signal)) {}

void AddSpeedSignalCommand::Apply(rs::world::TrackGraph& graph) {
    graph.speedSignals.push_back(signal_);
}

void AddSpeedSignalCommand::Revert(rs::world::TrackGraph& graph) {
    const size_t index =
        FindIndexByMember(graph.speedSignals, &rs::world::SpeedSignal::guid, signal_.guid);
    if (index < graph.speedSignals.size()) {
        graph.speedSignals.erase(graph.speedSignals.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

RemoveSpeedSignalCommand::RemoveSpeedSignalCommand(rs::world::Guid signalId) : signalId_(signalId) {}

void RemoveSpeedSignalCommand::Apply(rs::world::TrackGraph& graph) {
    const size_t index =
        FindIndexByMember(graph.speedSignals, &rs::world::SpeedSignal::guid, signalId_);
    removed_ = index < graph.speedSignals.size();
    if (removed_) {
        signal_ = graph.speedSignals[index];
        index_ = index;
        graph.speedSignals.erase(graph.speedSignals.begin() + static_cast<std::ptrdiff_t>(index));
    }
}

void RemoveSpeedSignalCommand::Revert(rs::world::TrackGraph& graph) {
    if (removed_) {
        graph.speedSignals.insert(
            graph.speedSignals.begin() +
                static_cast<std::ptrdiff_t>(std::min(index_, graph.speedSignals.size())),
            signal_);
    }
}

namespace {

using rs::world::SpeedSignal;

// Apply と Revert が同じ一覧を使う。
struct SpeedSignalFields {
    template <class Visit>
    void operator()(Visit visit) const {
        visit(MakeFieldLink(&SpeedSignalPropertyDelta::edge, &SpeedSignal::edge));
        visit(MakeFieldLink(&SpeedSignalPropertyDelta::block, &SpeedSignal::block));
        visit(MakeFieldLink(&SpeedSignalPropertyDelta::s, &SpeedSignal::s));
        visit(MakeFieldLink(&SpeedSignalPropertyDelta::direction, &SpeedSignal::direction));
        visit(MakeFieldLink(&SpeedSignalPropertyDelta::stages, &SpeedSignal::stages));
        visit(MakeFieldLink(&SpeedSignalPropertyDelta::switchOptions, &SpeedSignal::switchOptions));
    }
};

} // namespace

SetSpeedSignalPropertyCommand::SetSpeedSignalPropertyCommand(rs::world::Guid signalId,
                                                             SpeedSignalPropertyDelta delta)
    : signalId_(signalId), delta_(std::move(delta)) {}

void SetSpeedSignalPropertyCommand::Apply(rs::world::TrackGraph& graph) {
    const size_t index =
        FindIndexByMember(graph.speedSignals, &rs::world::SpeedSignal::guid, signalId_);
    hadOld_ = index < graph.speedSignals.size();
    if (hadOld_) {
        rs::world::SpeedSignal& signal = graph.speedSignals[index];
        oldValues_ = {};
        ApplyFieldLinks(delta_, signal, oldValues_, SpeedSignalFields{});
    }
}

void SetSpeedSignalPropertyCommand::Revert(rs::world::TrackGraph& graph) {
    const size_t index =
        FindIndexByMember(graph.speedSignals, &rs::world::SpeedSignal::guid, signalId_);
    if (hadOld_ && index < graph.speedSignals.size()) {
        rs::world::SpeedSignal& signal = graph.speedSignals[index];
        RestoreFieldLinks(oldValues_, signal, SpeedSignalFields{});
    }
}

} // namespace rs::editor
