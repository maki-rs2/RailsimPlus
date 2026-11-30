#include "FrameProfileRecord.h"

namespace rs::app {

void FrameProfileRecord::AddTick(const SceneTrainController::TickStats& train, double trainTickMs,
                                 const SceneSceneryRuntime::TickStats& scenery, double sceneryTickMs) {
    (*this)[FrameMetric::TrainTickMs] += trainTickMs;
    (*this)[FrameMetric::SceneryTickMs] += sceneryTickMs;
    (*this)[FrameMetric::TrainGroups] += static_cast<double>(train.groups);
    (*this)[FrameMetric::TrainVehicles] += static_cast<double>(train.vehicles);
    (*this)[FrameMetric::ScenerySlots] += static_cast<double>(scenery.slots);
    (*this)[FrameMetric::ScenerySkipped] += static_cast<double>(scenery.skipped);
    (*this)[FrameMetric::SceneryRecomputed] += static_cast<double>(scenery.recomputed);
    trainPhases.Add(train.phases);
    sceneryPhases.Add(scenery.phases);
}

void FrameProfileRecord::AddSubmit(const SceneTrainController::RenderSubmitStats& submit) {
    (*this)[FrameMetric::TrainSubmitMs] += submit.submitMs;
    (*this)[FrameMetric::CarRuntimeMs] += submit.runtimeMs;
    (*this)[FrameMetric::CarPartWorldMs] += submit.partWorldMs;
    (*this)[FrameMetric::CarBatchMs] += submit.batchMs;
    (*this)[FrameMetric::CarFallbackMs] += submit.fallbackMs;
    (*this)[FrameMetric::CarFallbackMaterialMs] += submit.fallbackMaterialMs;
    (*this)[FrameMetric::EnsureBatchMs] += submit.ensureBatchMs;
    (*this)[FrameMetric::BatchedCars] += static_cast<double>(submit.batchedCars);
    (*this)[FrameMetric::FallbackCars] += static_cast<double>(submit.fallbackCars);
    (*this)[FrameMetric::BatchKeys] += static_cast<double>(submit.batchKeys);
    (*this)[FrameMetric::SingleCarKeys] += static_cast<double>(submit.singleCarKeys);
    (*this)[FrameMetric::ContentKeys] += static_cast<double>(submit.contentKeys);
    (*this)[FrameMetric::Folders] += static_cast<double>(submit.folders);
    (*this)[FrameMetric::ModelSwaps] += static_cast<double>(submit.modelSwaps);
    (*this)[FrameMetric::GeometryUploads] += static_cast<double>(submit.geometryUploads);
    (*this)[FrameMetric::EnsureBatchCalls] += static_cast<double>(submit.ensureBatchCalls);
    (*this)[FrameMetric::EnsureBatchFailures] += static_cast<double>(submit.ensureBatchFailures);
}

} // namespace rs::app
