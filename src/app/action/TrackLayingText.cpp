//
// TrackLayingText.cpp - 敷設設定・敷設プレビューの表示用の文と表
//
#include "TrackLayingText.h"

#include <cstdio>

#include "../locale/Localization.h"

namespace rs::app {
namespace {

// snprintfで書式化してstd::stringにする。文はどれも数行・数十文字なので固定バッファで足りる。
template <typename... Args>
std::string Format(const char* format, Args... args) {
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), format, args...);
    return std::string(buffer);
}

std::string LayingReasonText(const Localization& localization, std::string_view key, int trackNumber) {
    return ExpandLocalizedText(localization.Text(key), {{"{line}", std::to_string(trackNumber)}});
}

} // namespace

const TransitionChoice& TransitionChoiceAt(int comboIndex) {
    if (comboIndex < 0 || comboIndex >= kTransitionChoiceCount) return kTransitionChoices[0];
    return kTransitionChoices[static_cast<std::size_t>(comboIndex)];
}

int TransitionComboIndexOf(bool enabled, rs::world::AlignmentSegment::TransitionShape shape) {
    if (!enabled) return 0;
    for (int index = 1; index < kTransitionChoiceCount; ++index) {
        if (kTransitionChoices[static_cast<std::size_t>(index)].shape == shape) return index;
    }
    return 0;
}

std::string FormatFixed(float value, int decimals) {
    return Format("%.*f", decimals, static_cast<double>(value));
}

std::string ArcPreviewModeLabel(const Localization& localization, ArcPreviewMode mode) {
    switch (mode) {
    case ArcPreviewMode::SCurve: return localization.Text("laying.preview.s_curve");
    case ArcPreviewMode::EndNodeSnap: return localization.Text("laying.preview.end_node");
    case ArcPreviewMode::AngleSnap: return localization.Text("laying.preview.angle_snap");
    case ArcPreviewMode::Free: return localization.Text("laying.preview.free");
    }
    return localization.Text("laying.preview.free");
}

std::string FormatPlaceHeight(const Localization& localization, const TrackLayingViewModel& viewModel) {
    return ExpandLocalizedText(localization.Text("laying.status.place_height"),
                               {{"{height}", FormatFixed(viewModel.placeHeight, kPlaceHeightDecimals)}});
}

std::vector<TextLine> TransitionNoticeLines(const Localization& localization, const TrackLayingViewModel& viewModel) {
    std::vector<TextLine> lines;
    if (!viewModel.transitionEnabled) return lines;
    // 3点フィレットの幾何拘束(緩和長≤R×旋回角)で指定値が入りきらない場合、
    // プレビューの実効緩和長(=この形状での上限)を明示する。
    if (viewModel.transitionShortened) {
        lines.push_back({ExpandLocalizedText(localization.Text("laying.status.transition_shortened"),
                                {{"{maximum}", FormatFixed(viewModel.effectiveTransitionLength, 1)},
                                 {"{requested}", FormatFixed(viewModel.transitionLength, 1)}}),
                         TextSeverity::Warning});
    }
    return lines;
}

std::vector<TextLine> LayingStatusLines(const Localization& localization, const TrackLayingViewModel& viewModel) {
    std::vector<TextLine> lines;
    if (viewModel.sideRejected) {
        const std::string reason = LayingReasonText(localization, viewModel.sideRejectReason,
                                                    viewModel.sideRejectTrackNumber);
        lines.push_back({ExpandLocalizedText(localization.Text("laying.status.cannot_commit"), {{"{reason}", reason}}),
                         TextSeverity::Error});
    }
    if (!viewModel.commitRejectReason.empty()) {
        const std::string reason = LayingReasonText(localization, viewModel.commitRejectReason,
                                                    viewModel.commitRejectTrackNumber);
        lines.push_back({ExpandLocalizedText(localization.Text("laying.status.cannot_lay"), {{"{reason}", reason}}),
                         TextSeverity::Error});
    }
    if (viewModel.selectedStartNodeCount != 0) {
        lines.push_back({ExpandLocalizedText(localization.Text("laying.status.start_selection"),
                                             {{"{count}", std::to_string(viewModel.selectedStartNodeCount)}}),
                         TextSeverity::Normal});
    }
    if (viewModel.startSelectionRejected) {
        lines.push_back({localization.Text(viewModel.startSelectionRejectReason ? viewModel.startSelectionRejectReason
                                                              : "laying.status.invalid_selection"),
                         TextSeverity::Error});
    }
    if (viewModel.showEndNodeProgress) {
        lines.push_back({ExpandLocalizedText(localization.Text("laying.status.end_selection"), {{"{count}", std::to_string(viewModel.selectedEndNodeCount)},
                                 {"{total}", std::to_string(viewModel.activeTrackCount)}}),
                         TextSeverity::Normal});
    }
    return lines;
}

std::vector<TextLine> ArcPreviewLines(const Localization& localization, const ArcPreviewViewModel& preview) {
    std::vector<TextLine> lines;
    switch (preview.kind) {
    case ArcPreviewKind::AwaitingMidpoint:
        lines.push_back({localization.Text("laying.preview.awaiting_midpoint"), TextSeverity::Normal});
        break;
    case ArcPreviewKind::EndSnapUnreachable:
        lines.push_back({localization.Text("laying.preview.end_unreachable"), TextSeverity::Error});
        break;
    case ArcPreviewKind::Solved: {
        const std::string mode = ArcPreviewModeLabel(localization, preview.mode);
        if (preview.isStraightFallback) {
            lines.push_back({ExpandLocalizedText(localization.Text("laying.preview.straight"), {{"{mode}", mode}, {"{length}", FormatFixed(preview.totalLength, 2)}}),
                             TextSeverity::Normal});
        } else if (preview.isSCurve) {
            lines.push_back({ExpandLocalizedText(localization.Text("laying.preview.biarc"),
                                    {{"{mode}", mode}, {"{angle}", FormatFixed(preview.turnAngleDeg, 2)},
                                     {"{radius1}", FormatFixed(preview.radius1, 2)}, {"{radius2}", FormatFixed(preview.radius2, 2)}}),
                             TextSeverity::Normal});
        } else {
            lines.push_back({ExpandLocalizedText(localization.Text("laying.preview.arc"),
                                    {{"{mode}", mode}, {"{angle}", FormatFixed(preview.turnAngleDeg, 2)},
                                     {"{radius}", FormatFixed(preview.radius, 2)}}),
                             TextSeverity::Normal});
            if (preview.transitionLength > 0.0f) {
                lines.push_back({ExpandLocalizedText(localization.Text("laying.preview.transition_segments"),
                                        {{"{before}", FormatFixed(preview.preLineLength, 2)},
                                         {"{transition}", FormatFixed(preview.transitionLength, 1)},
                                         {"{arc}", FormatFixed(preview.arcLength, 2)},
                                         {"{after}", FormatFixed(preview.postLineLength, 2)}}),
                                 TextSeverity::Normal});
            } else {
                lines.push_back({ExpandLocalizedText(localization.Text("laying.preview.segments"),
                                        {{"{before}", FormatFixed(preview.preLineLength, 2)},
                                         {"{arc}", FormatFixed(preview.arcLength, 2)},
                                         {"{after}", FormatFixed(preview.postLineLength, 2)}}),
                                 TextSeverity::Normal});
            }
        }
        break;
    }
    case ArcPreviewKind::Rejected:
        lines.push_back({ExpandLocalizedText(localization.Text("laying.status.cannot_commit"),
                         {{"{reason}", localization.Text(preview.rejectReason ? preview.rejectReason : "laying.status.unknown_reason")}}),
                         TextSeverity::Error});
        break;
    case ArcPreviewKind::None:
        break;
    }
    return lines;
}

} // namespace rs::app
