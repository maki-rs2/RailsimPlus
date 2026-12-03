#pragma once

#include <array>
#include <string>
#include <string_view>

#include "../../world/alignment/PlatformRoutine.h"

namespace rs::app {
class Localization;
}

namespace rs::app::workspace {

// 運行情報の書換の項目。keyは RunInfoChange::Field の番号で、画面の候補と操作の両方がこの表を引く。
struct DiaRunInfoFieldName {
    const char* labelKey;
    int key;
};
inline constexpr std::array<DiaRunInfoFieldName, 5> kDiaRunInfoFieldNames = {{
    {"workspace.dia.run_info_type", static_cast<int>(rs::world::RunInfoChange::Field::Type)},
    {"workspace.dia.run_info_destination", static_cast<int>(rs::world::RunInfoChange::Field::Destination)},
    {"workspace.dia.run_info_line_name", static_cast<int>(rs::world::RunInfoChange::Field::LineName)},
    {"workspace.dia.run_info_train_number", static_cast<int>(rs::world::RunInfoChange::Field::TrainNumber)},
    {"workspace.dia.run_info_duty_number", static_cast<int>(rs::world::RunInfoChange::Field::DutyNumber)},
}};

std::string DiaRunInfoFieldLabel(const Localization& localization, rs::world::RunInfoChange::Field field);

// 動作の表示名。画面の動作の識別子は rs::world::DiaActionKey。
std::string DiaActionLabel(const Localization& localization, rs::world::DiaAction action);

// 発車時刻の表示。秒が0なら「時:分」、そうでなければ「時:分:秒」。
std::string FormatDiaTime(const rs::world::DiaTimeOfDay& time);
// 「時:分」か「時:分:秒」を読む。分・秒は0〜59、時は0以上。読めなければ false。
bool ParseDiaTime(std::string_view text, rs::world::DiaTimeOfDay& out);

// 停車秒数の表示(整数なら小数点なし)と読み取り(0以上の数)。
std::string FormatDiaSeconds(double seconds);
bool ParseDiaSeconds(std::string_view text, double& out);

// 分岐の開通方向の表示。hand は 0=左・1=右で、random が true のときは hand を見ない。
std::string FormatPointHand(const Localization& localization, int hand, bool random = false);
// 画面の比較値と操作で使う識別子('left' / 'right' / 'random')を生成・読み取りする。
std::string PointHandValue(int hand, bool random = false);
bool ParsePointHand(std::string_view text, int& hand, bool& random);

} // namespace rs::app::workspace
