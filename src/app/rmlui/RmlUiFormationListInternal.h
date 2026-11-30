#pragma once

#include <optional>
#include <string>

#include <RmlUi/Core/Types.h>

#include "../../world/alignment/GuidJson.h"

namespace rs::app::rmlui {

// 編成一覧のビューをデータモデルの登録(RmlUiFormationListViewModel.cpp)と本体に分けたときに共有する、
// データモデルの型・バインド名・補助。

// カード内の車両1両。反転車両は印を付けて示す。
struct FormationCarModel {
    Rml::String label;
    bool reversed = false;
    bool focused = false;
    // 車両の絵のソース名("pbimg:..."、反転車両は反対側から撮った画像)。届くまでは空。
    Rml::String image;
    bool operator==(const FormationCarModel&) const = default;
};

// 編成カードのタグ1つ。idはタグの定義のid(外すときの引数)。
struct FormationTagModel {
    int id = 0;
    Rml::String label;
    bool operator==(const FormationTagModel&) const = default;
};

// 編成カード1枚。indexはイベントselect_formationの引数、idは編成のguid(16進)で、
// 削除・名前編集・右クリックメニューの対象に使う。
struct FormationCardModel {
    int index = 0;
    Rml::String id;
    Rml::String name;
    int carCount = 0;
    bool selected = false;
    // この編成から置いた列車があるか(カードに「配置済み」を出す)。
    bool placed = false;
    // 先頭車のアイコンのソース名(先頭が反転していれば進行方向の前面が写る向き)。車両が無い・届くまでは空。
    Rml::String icon;
    Rml::Vector<FormationCarModel> cars;
    Rml::Vector<FormationTagModel> tags;
    // まだ付いていないタグ(追加の候補)。
    Rml::Vector<FormationTagModel> freeTags;
    bool operator==(const FormationCardModel&) const = default;
};

struct FormationListModel {
    bool sectionVisible = false;
    bool panelVisible = false;
    Rml::Vector<FormationCardModel> cards;
    bool placementReversedHead = false;
    // 名前を編集中のカードのid。編集中でなければ空。
    Rml::String editingId;
    // タグを入力中のカードのid。閉じていれば空。
    Rml::String tagPickerId;
};

// 登録(RegisterModel)と更新(Refresh)の両方で使うバインド名。
inline constexpr const char* kSectionVisibleKey = "formationSectionVisible";
inline constexpr const char* kPanelVisibleKey = "formationPanelVisible";
inline constexpr const char* kFormationCardsKey = "formationCards";
inline constexpr const char* kPlacementReversedHeadKey = "placementReversedHead";
inline constexpr const char* kEditingIdKey = "formationEditingId";
inline constexpr const char* kTagPickerIdKey = "formationTagPickerId";

// カードのidは編成のguidの16進文字列。
inline std::optional<rs::world::Guid> ParseCardId(const std::string& cardId) {
    return rs::world::GuidFromHex(cardId);
}

} // namespace rs::app::rmlui
