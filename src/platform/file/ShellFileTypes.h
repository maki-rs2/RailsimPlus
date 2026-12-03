//
// ShellFileTypes.h - ShellPickerのファイル選択で使う、ファイルの種類の絞り込みの定義
//
// ファイル選択で使う種類の拡張子はここに1つだけ置く。種類の名前は画面の文言なので、呼び出し側が
// 今の言語で引いて ShellFileType を作る。
//
#pragma once

#include "ShellPickerDialog.h"

namespace rs::platform_file {

// レイアウト(.rsl / .rs2)。
inline constexpr const char* kLayoutFilePattern = "*.rsl;*.rs2";

} // namespace rs::platform_file
