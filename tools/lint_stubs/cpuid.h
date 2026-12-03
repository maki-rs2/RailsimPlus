// clang-tidy 用の空の cpuid.h。
// VS 付属の clang-tidy には clang 標準のヘッダ(cpuid.h)が無く、clang として解析すると DirectXMath.h が
// これを include して解析が止まる(その翻訳単位は検査されない)。DirectXMath が cpuid.h の機能を使うのは
// __cpuid が定義されているときだけなので、空でよい。tools/Lint.py が -isystem でこの置き場を渡す。
#pragma once
