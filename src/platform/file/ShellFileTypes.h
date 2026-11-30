//
// ShellFileTypes.h - ShellPickerのファイル選択で使う、ファイルの種類の絞り込みの定義
//
// ファイル選択で使う種類の定義はここに1つだけ置く。
//
#pragma once

#include "ShellPickerDialog.h"

namespace rs::platform_file {

// レイアウト(.rsl / .rs2)。
inline const ShellFileType kLayoutFileType{"レイアウト (*.rsl, *.rs2)", "*.rsl;*.rs2"};
// テンプレートなどのテキスト(.txt)。
inline const ShellFileType kTextFileType{"テキスト (*.txt)", "*.txt"};

} // namespace rs::platform_file
