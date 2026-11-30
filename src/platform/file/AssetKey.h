#pragma once

#include <string>
#include <string_view>

namespace rs::platform_file {

// 仮想パスはドライブ名やプラグインの実ファイルパスから区別する。
inline constexpr std::string_view kAssetUrlPrefix = "rs-asset:/";

bool IsAssetUrl(std::string_view path);
// キーまたは仮想パスの区切りと . / .. を正規化する。assets/ の外や実パスは空を返す。
std::string NormalizeAssetKey(std::string_view key);
std::string MakeAssetUrl(std::string_view key);

} // namespace rs::platform_file
