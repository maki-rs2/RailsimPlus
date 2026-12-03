//
// DiaCardCandidates.h - ダイヤモードで3D画面に出すカード(番線・分岐)のうち、どれを出すかを選ぶ(RmlUi非依存)
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "AnchoredElementPlacement.h"
#include "../../world/alignment/Guid.h"

namespace rs::world { struct TrackGraph; }

namespace rs::app::workspace {

enum class DiaCardKind { Platform, Point, Station };

struct DiaCardTraits { const char* title; bool station; };
inline constexpr DiaCardTraits kDiaCardKinds[] = {
    {"workspace.dia.open_platform", false}, {"workspace.dia.open_point", false}, {"workspace.dia.open_station", true}};
inline const DiaCardTraits& GetDiaCardTraits(DiaCardKind kind) { return kDiaCardKinds[static_cast<std::size_t>(kind)]; }

struct DiaCardCandidate {
    DiaCardKind kind = DiaCardKind::Platform;
    rs::world::Guid id = rs::world::NilGuid();
    std::string name;
    bool selected = false;
    ClipPoint clip; // 追従する点の、カメラ変換後の位置
    rs::world::Guid stationId = rs::world::NilGuid();
    std::size_t platformCount = 0;
};

// カメラの後ろと画面の外のものを捨て、番線と分岐を合わせて、画面の中心に近い順に maxCount 件まで残す。
// 中心からの距離が同じものは、渡された順を保つ。
std::vector<DiaCardCandidate> ChooseVisibleDiaCards(std::vector<DiaCardCandidate> candidates, std::size_t maxCount);
std::vector<DiaCardCandidate> GroupDiaStationCards(std::vector<DiaCardCandidate> candidates,
                                                  const rs::world::TrackGraph& graph,
                                                  const rs::world::Guid& expandedStation);

struct DiaCardRect {
    DiaCardKind kind = DiaCardKind::Platform;
    rs::world::Guid id = rs::world::NilGuid();
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
};

// 左タブで開いている番線とは別に、表示したカードの矩形と範囲選択を保持する。
struct DiaCardSelection {
    std::vector<DiaCardRect> cards;
    std::vector<rs::world::Guid> platforms;
    rs::world::Guid expandedStation = rs::world::NilGuid();
    double stationExpansionSeconds = 0.0;
    std::uint32_t stationAccent = 0;

    bool OpenStation(const rs::world::Guid& station);
    bool CloseStation();
    double StationExpansion(double durationSeconds) const;

    bool IsSelected(const rs::world::Guid& id) const;
    void SelectInRect(double startX, double startY, double endX, double endY, bool extend);
    std::optional<DiaCardRect> SelectedBounds() const;
};

} // namespace rs::app::workspace
