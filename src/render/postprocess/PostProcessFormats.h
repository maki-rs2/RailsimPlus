//
// PostProcessFormats.h - HDR配管で使うレンダーターゲット形式
//
// DX12のPSO生成側(.cpp)が使う形式定数。公開ヘッダのシグネチャには出さない。
//
#pragma once

#include <dxgiformat.h>
#include "../rhi/NativeTypes.h"

namespace rs::render {

// シーンの描画先(空・不透明・LateOpaque・ハイライト・WBOITコンポジット)の形式。
// WBOITの蓄積バッファ(kWboitAccumFormat)とは別の資源・別の定数。
constexpr rs::rhi::GpuFormat kSceneHdrFormat = rs::rhi::kGpuFormatRgba16Float;

// トーンマップパスの出力形式。本編のバックバッファのシーン用RTV(sRGB)と、
// サムネイルの撮影用RTがどちらもこの形式なので、PSOを共用できる。
// シェーダはリニア値を出力し、sRGBへの変換はRTVが行う。
constexpr rs::rhi::GpuFormat kTonemapOutputFormat = rs::rhi::kGpuFormatRgba8UnormSrgb;

} // namespace rs::render
