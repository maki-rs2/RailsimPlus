#include "Rs2Import.h"

#include "../../core/Epsilon.h"
#include "Rs2RailBlockImport.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../../platform/text/Encoding.h"
#include "../../world/alignment/Alignment.h"
#include "../../world/alignment/EdgeShapeBuild.h"
#include "../../world/alignment/PlatformRegistry.h"
#include "../../world/alignment/PointName.h"
#include "../../world/alignment/TrackTraversal.h"
#include "../../world/scene/ScenePlacement.h"
#include "../../world/time/SolarModeNames.h"
#include "Rs2CurveFit.h"
#include "Rs2EdgeBuild.h"
#include "Rs2DiaImport.h"
#include "../../world/alignment/TrackGraphIntegrity.h"
#include "Rs2NodeBuild.h"

namespace rs::legacy_layout {

using rs::core::Vec3;
using rs::world::Guid;
using rs::world::ImportedPluginLink;
using rs::world::TrackEdge;
using rs::world::TrackGraph;
using rs::world::TrackNode;
using rs::world::TrackNodeSample;

std::string ResolveTrackPluginFolder(const std::string& installRootUtf8, const char* kindDir,
                                    const std::string& pluginName) {
    if (pluginName.empty()) return {};
    std::filesystem::path root(rs::platform_text::Utf8ToWide(installRootUtf8));
    std::filesystem::path full =
        root / rs::platform_text::Utf8ToWide(kindDir) / rs::platform_text::Utf8ToWide(pluginName);
    return rs::platform_text::WideToUtf8(full.wstring());
}

std::string ResolveTrackPluginFolder(const std::vector<std::string>& roots, const char* kindDir,
                                    const std::string& pluginName) {
    for (const std::string& root : roots) {
        const std::string folder = ResolveTrackPluginFolder(root, kindDir, pluginName);
        std::error_code error;
        if (!folder.empty() && std::filesystem::is_directory(rs::platform_text::Utf8ToWide(folder), error))
            return folder;
    }
    return {};
}

std::string Rs2PlacementSubject(const std::string& kind, const Rs2Address& address) {
    static constexpr std::pair<const char*, const char*> kSubjects[] = {
        {"Struct", "struct"}, {"Station", "station"}, {"Pier", "pier"}, {"Pole", "pole"}, {"Surface", "surface"}};
    for (const auto& [raw, subject] : kSubjects) {
        if (kind == raw) return rs::core::LayoutWarningSubject(subject, address);
    }
    return kind + " " + address;
}

std::string Rs2TrainGroupSubject(const std::string& name, const Rs2Address& address) {
    return name.empty() ? rs::core::LayoutWarningSubject("train", address)
                        : rs::core::LayoutWarningSubject("train_named", name);
}

TrackGraph ImportTrackGraph(const Rs2Scene& scene, const std::string& installRootUtf8,
                            std::vector<rs::core::LayoutWarning>& warnings, AddressMap* outAddresses,
                            Rs2PendingTrainRoutines* outPendingTrainRoutines,
                            const StationNameLookup& stationDisplayName,
                            const std::function<std::string(std::size_t)>& platformName) {
    TrackGraph graph;

    // パス1: 全 Address → Guid を採番。
    AddressMap addrMap;
    for (const Rs2RailConnector& c : scene.railConnectors) {
        if (Rs2AddressIsNull(c.address)) {
            warnings.push_back({"layout.warning.rs2.unnumbered_connector", rs::core::LayoutWarningSubject("connector", c.address), true});
            continue;
        }
        if (!addrMap.connectorGuids.try_emplace(c.address, rs::world::GenerateGuid()).second) {
            warnings.push_back({"layout.warning.rs2.duplicate_connector_number", rs::core::LayoutWarningSubject("connector", c.address), false});
            addrMap.connectorGuids[c.address] = rs::world::GenerateGuid();
        }
    }
    for (const Rs2RailWay& w : scene.railWays) {
        if (Rs2AddressIsNull(w.address)) {
            warnings.push_back({"layout.warning.rs2.unnumbered_track", rs::core::LayoutWarningSubject("track", w.address), true});
            continue;
        }
        if (!addrMap.wayGuids.try_emplace(w.address, rs::world::GenerateGuid()).second) {
            warnings.push_back({"layout.warning.rs2.duplicate_track_number", rs::core::LayoutWarningSubject("track", w.address), false});
            addrMap.wayGuids[w.address] = rs::world::GenerateGuid();
        }
    }

    // パス2a: ノード構築(edgeのcantA/cantB参照に先立って必要)。
    for (const Rs2RailConnector& c : scene.railConnectors) {
        if (Rs2AddressIsNull(c.address)) continue;
        std::vector<PendingPointTrainRoutine>* pendingPoints =
            outPendingTrainRoutines == nullptr ? nullptr : &outPendingTrainRoutines->points;
        TrackNode node = BuildNode(c, addrMap, warnings, pendingPoints);
        graph.nodes[node.guid] = node;
    }

    // パス2b: エッジ構築。PierLink/PoleLink解決用の索引を先に1度だけ構築する。
    const ImportedPluginIndex famIndex = BuildImportedPluginIndex(scene);

    for (const Rs2RailWay& w : scene.railWays) {
        if (Rs2AddressIsNull(w.address)) continue;
        TrackEdge edge = BuildEdge(w, addrMap, graph, installRootUtf8, famIndex, warnings);
        if (rs::world::GuidIsNil(edge.nodeA) || rs::world::GuidIsNil(edge.nodeB)) continue;
        graph.edges[edge.guid] = edge;
    }

    BuildRailBlocksFromNames(graph, scene.railWays, addrMap);

    // 駅停車統合: 番線表の構築。
    for (const Rs2PlacedInstance& placedInstance : scene.placements) {
        if (placedInstance.kind != "Station") continue;

        const std::string stationName = Rs2StationName(placedInstance, stationDisplayName);
        const ConvertedPlatformRoutines stationRoutines =
            ConvertDiaRoutineToPlatformRoutine(placedInstance.diaInst, warnings);
        // 線路が解決できた番線だけを先に集める。1本だけの配置は駅を作らず、未所属の番線にする
        // (駅にまとめる意味が無く、一覧で「1番線」だけが並ぶと区別できないため)。
        std::vector<std::pair<size_t, std::vector<Guid>>> resolved;
        for (size_t platformOrder = 0; platformOrder < placedInstance.platforms.size(); ++platformOrder) {
            const Rs2PlatformInst& platformInst = placedInstance.platforms[platformOrder];
            if (platformInst.railList.empty()) continue;
            std::vector<Guid> railEdges;
            for (const Rs2Address& railAddress : platformInst.railList) {
                const rs::world::Guid edgeGuid = addrMap.ResolveWay(railAddress);
                if (!rs::world::GuidIsNil(edgeGuid)) railEdges.push_back(edgeGuid);
            }
            if (railEdges.empty()) {
                warnings.push_back({"layout.warning.rs2.platform_without_track", Rs2PlatformLabel(placedInstance, platformOrder, stationDisplayName), false});
                continue;
            }
            resolved.emplace_back(platformOrder, std::move(railEdges));
        }
        if (resolved.empty()) continue;
        const bool standalone = resolved.size() == 1;
        const Guid stationId = standalone
            ? rs::world::NilGuid()
            : rs::world::RegisterStation(graph, stationName, placedInstance.address);

        for (auto& [platformOrder, railEdges] : resolved) {
            const Rs2PlatformInst& platformInst = placedInstance.platforms[platformOrder];
            rs::world::PlatformStopInfo platformInfo;
            platformInfo.railEdges = std::move(railEdges);
            platformInfo.id = rs::world::GenerateGuid();
            platformInfo.stationId = stationId;
            // .rs2フォーマット自体に番線名の項目が無いため(Rs2PlatformInstにname無し)、
            // 駅内の出現順から仮名を振る。未所属にした番線は駅名で呼ぶ。
            const std::size_t number = platformOrder + 1;
            platformInfo.name = standalone ? stationName
                              : platformName ? platformName(number)
                                             : std::to_string(number);
            platformInfo.stoppable = platformInst.stoppable;
            platformInfo.stationAddress = placedInstance.address;
            platformInfo.indexInStation = static_cast<int>(platformOrder);
            platformInfo.openDoor[0] = platformInst.openDoor[0];
            platformInfo.openDoor[1] = platformInst.openDoor[1];
            platformInfo.routine = stationRoutines.defaultRoutine;

            const rs::world::Guid platformId = platformInfo.id;
            rs::world::RegisterPlatform(graph, std::move(platformInfo));
            if (outPendingTrainRoutines != nullptr) {
                for (const DiaTrainGroupRoutine& entry :
                     stationRoutines.trainGroups) {
                    outPendingTrainRoutines->platforms.push_back({platformId, entry.trainGroup, entry.routine});
                }
            }
        }
    }

    const std::vector<rs::core::LayoutWarning> repairs = rs::world::SanitizeTrackGraph(graph);
    warnings.insert(warnings.end(), repairs.begin(), repairs.end());
    // RailSim II の PointInst に名前が無い分岐へ既定名を振る(名前があるものはそのまま)。
    rs::world::AssignDefaultPointNames(graph);
    const std::vector<rs::core::LayoutWarning> problems = rs::world::ValidateTrackGraph(graph);
    warnings.insert(warnings.end(), problems.begin(), problems.end());

    if (outAddresses) *outAddresses = addrMap;
    return graph;
}

std::vector<ImportedPlacement> ImportPlacements(const Rs2Scene& scene,
                                                const std::string& installRootUtf8,
                                                std::vector<rs::core::LayoutWarning>& warnings) {
    std::vector<ImportedPlacement> out;
    out.reserve(scene.placements.size());
    for (const Rs2PlacedInstance& p : scene.placements) {
        ImportedPlacement ip;
        ip.kind = p.kind;
        ip.address = p.address;
        ip.pluginFolderUtf8 = ResolveTrackPluginFolder(installRootUtf8, p.kind.c_str(), p.pluginName);
        // PolePlugin="" の Pole は RailSim II でも正規のデータ(架線だけを敷いたときに RailSim II が作る、
        // メッシュを持たない架線の端点。RailSim II の CPole は描画せず、接続点は Pos そのもの)。
        // 描画しない扱いも架線の端点としての解決も RailSim II と同じなので、警告を出さない。
        const bool emptyPoleAnchor = p.kind == "Pole" && p.pluginName.empty();
        if (ip.pluginFolderUtf8.empty() && !emptyPoleAnchor) {
            warnings.push_back({"layout.warning.rs2.unspecified_placement_plugin", Rs2PlacementSubject(p.kind, p.address) + ": " + p.pluginName, true});
        }
        const Vec3 up = p.hasUp ? p.up : Vec3(0.0f, 1.0f, 0.0f);
        // 架線柱(Upキー無し)は常に鉛直に立つ。OrigDirの勾配は姿勢へ反映せず、水平成分だけ使う。
        const Vec3 dir = p.hasUp ? p.dir : rs::world::HorizontalForward(p.dir);
        ip.placement = rs::world::DecomposeFreePlacement(p.pos, dir, up);
        ip.switchOptions = p.switchOptions;
        out.push_back(ip);
    }
    return out;
}

void ApplyRs2TimeToGameClock(const Rs2Time& time, rs::world::GameClock& clock,
                              rs::world::SolarOverrides& overrides,
                              std::vector<rs::core::LayoutWarning>& warnings) {
    if (!time.present) return;

    const int realYear = time.year + 1;
    const int realMonth = time.month + 1;
    const int realDay = time.day + 1;
    const int64_t dayNumber = rs::world::FromDateParts({realYear, realMonth, realDay});

    // SumDaysは年初(1/1)からの通算日数のはず(CSaveFile.cppコンストラクタ参照)。
    // Dateを正としてdayNumberを決定し、SumDaysは整合性検証のみに使う
    // (不一致は保存データの想定外パターンとして警告するに留め、読込は続行する)。
    const int64_t jan1 = rs::world::FromDateParts({realYear, 1, 1});
    const int64_t expectedSumDays = dayNumber - jan1;
    if (expectedSumDays != time.sumDays) {
        warnings.push_back({"layout.warning.rs2.inconsistent_date", "Time.SumDays: " + rs::core::LayoutWarningSubject("expected", std::to_string(expectedSumDays)) + ", " + rs::core::LayoutWarningSubject("actual", std::to_string(time.sumDays)), false});
    }

    const double secondsOfDay =
        time.hour * 3600.0 + time.minute * 60.0 + time.second + time.frame / 30.0;
    clock.SetDateTime(dayNumber, secondsOfDay);

    const int tsIdx = std::clamp(time.timeScaleIndex, 0, 9);
    const int spIdx = std::clamp(time.simulationSpeedIndex, 0, 4);
    // TimeScale(1tickあたりの進む量)×SimulationSpeed(倍速)の積が、
    // このプロジェクトのGameClock::TimeScale()(実秒あたりのゲーム内秒数)に
    // 対応する(RailSim II の CSaveFile::Simulate による)。
    clock.SetTimeScale(double(kTimeScaleTable[tsIdx]) * double(kSimSpeedTable[spIdx]));

    overrides.earthRotationMode = rs::world::EarthRotationModeFromIndex(time.earthRotationMode);
    overrides.earthRevolutionMode = rs::world::EarthRevolutionModeFromIndex(time.earthRevolutionMode);
}

} // namespace rs::legacy_layout
