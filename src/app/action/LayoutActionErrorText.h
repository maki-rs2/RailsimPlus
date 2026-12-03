// レイアウト操作の失敗を画面へ出す文言に変換する。
#pragma once

#include <string>

namespace rs::app {

struct LayoutActionResult;
class Localization;

std::string LayoutActionErrorMessage(const LayoutActionResult& result, const Localization& localization);
std::string LayoutActionErrorDetail(const LayoutActionResult& result, const Localization& localization);

} // namespace rs::app
