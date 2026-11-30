#pragma once

#include <string>
#include <unordered_map>

#include <RmlUi/Core/Types.h>

#include "../../core/Math.h"
#include "../workspace/AnchoredElementPlacement.h"

namespace Rml {
class Element;
class ElementDocument;
}

namespace rs::app::rmlui {

struct AnchoredElementSize {
    double width = 0.0;
    double height = 0.0;
};

using AnchoredElementSizes = std::unordered_map<std::string, AnchoredElementSize>;
using AnchoredElements = std::unordered_map<std::string, Rml::Element*>;

// 3Dの点に貼り付けるカードの余白(dp)。値の出どころはworkspace.rcssの`--gap-x`
// (C++からRCSSの変数は読めないため合わせて書く)。
constexpr double kAnchoredEdgeMarginDp = 8.0; // 動かせる範囲の端からカードまで
constexpr double kAnchoredGapDp = 8.0;        // 貼り付け先の点からカードまで

workspace::ClipPoint ProjectAnchoredPoint(const rs::core::Vec3& point, const rs::core::Mat4& viewProj);

// 前フレームでレイアウトされた要素の大きさを、対象のIDごとに読む。
AnchoredElementSizes MeasureAnchoredElementSizes(Rml::ElementDocument* document, const char* selector,
                                                const char* idAttribute, AnchoredElements* elementsById = nullptr);

// 全体の配置を求め、縦に積む場合はその内側のずれを足してデータモデルへ渡す。
void PlaceAnchoredElementPosition(const workspace::AnchoredElementPlacement& placement,
                                  Rml::String& left, Rml::String& top, double verticalOffset = 0.0);

// 未表示の要素はinputの大きさで置き、レイアウト済みなら測定値を使う。
void PlaceMeasuredAnchoredElement(const AnchoredElementSizes& measured, const std::string& id,
                                  workspace::AnchoredElementPlacementInput input,
                                  Rml::String& left, Rml::String& top);

// 選択対象の近くに出す操作ボタン。測定した寸法と固定UIの範囲で画面端へ寄せる。
void PlaceSelectionActionButton(Rml::ElementDocument* document, const char* selector, const char* idAttribute,
                                const std::string& id, const workspace::ClipPoint& anchor,
                                double screenWidth, double screenHeight, Rml::String& left, Rml::String& top);

} // namespace rs::app::rmlui
