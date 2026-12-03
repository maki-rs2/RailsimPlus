#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace rs::app {

std::string DumpRslJson(const nlohmann::json& value);
// 出力で例外になった文字列を、その JSON フィールドの位置へ結びつける。
std::string FindInvalidJsonString(const nlohmann::json& value, const std::string& path = "");

}  // namespace rs::app
