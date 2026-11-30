//
// UiFont.h - UIフォント(Noto Sans JP可変フォント)のバイト列と太さ指定の共通処理
//
// RmlUiとビューポート注記(GlyphAtlas)の2系統が同じフォントファイルを共有する
// ための土台。可変フォントの太さは名前付きインスタンス(wght軸)経由でFreeTypeへ
// 指定する必要があり、その面番号の解決をここへ集約する。
//
#pragma once

#include <cstdint>
#include <span>

#include <ft2build.h>
#include FT_FREETYPE_H

namespace rs::platform_font {

// UIフォント(Noto Sans JP可変フォント)のソースツリー相対パス。
inline constexpr const char* kUiFontRelativePath = "assets/fonts/NotoSansJP-VariableFont_wght.ttf";

// UI全体で使う太さ(wght軸の値)。SemiBold相当。
inline constexpr uint16_t kUiFontWeight = 600;

// FreeTypeのANSIのファイル名処理を通さずに開く。bytesは面を破棄するまで保持する。
FT_Error OpenFontFace(FT_Library library, std::span<const std::uint8_t> bytes, long faceIndex, FT_Face* face);

// bytes の可変フォントから、wght軸の値がweightに一致する名前付きインスタンスの
// 面番号(FreeTypeのface_index、上位16bitに名前付きインスタンス番号を格納した値)を
// 返す。可変フォントでない・一致するインスタンスが無い・読込失敗の場合は0を返し
// (=デフォルトインスタンス)、spdlogで警告を1回だけ出す。
long FindNamedInstanceFaceIndex(std::span<const std::uint8_t> bytes, uint16_t weight);

} // namespace rs::platform_font
