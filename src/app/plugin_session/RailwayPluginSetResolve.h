//
// RailwayPluginSetResolve.h - RailwayPluginSet\*.txt(敷設テンプレート)1本のパースと、
// Check=yesの各要素のフォルダ解決だけを行う純粋な関数。PluginSelectorは触らない。
//
// 適用(ApplyRailwayPluginSetFile)と、適用せず内容だけ見る表示(サムネイル)の両方が使う。
//
#pragma once

#include "../../core/LayoutWarning.h"

#include <string>
#include <vector>

namespace rs::app {

// 敷設テンプレートの複線の指定(MultiTrack・TrackNum・TrackInterval)。
struct RailwayPluginSetTrackSpec {
    bool multiTrack = false;
    int trackNum = 1;
    float trackInterval = 0.0f;

    // 敷設する本数。MultiTrack=no、または TrackNum が1以下なら単線。
    int LayingTrackCount() const { return multiTrack && trackNum > 1 ? trackNum : 1; }
};

struct RailwayPluginSetResolveResult {
    bool ok = false;  // パースでき、敷設テンプレートの形式だったか
    std::string settingName;
    // Check=yesで、フォルダ名を解決できた要素の絶対パス(Rail/Tie/Girder/Pier/Line/Poleの順)。
    // 読み込めるかは確かめない。
    std::vector<std::string> folders;
    RailwayPluginSetTrackSpec track;
    std::vector<rs::core::LayoutWarning> warnings;
};

// pluginRootUtf8が空なら、setPathUtf8の親の親をinstallRootとする。
RailwayPluginSetResolveResult ResolveRailwayPluginSetFile(const std::string& setPathUtf8,
                                                          const std::string& pluginRootUtf8 = {});

} // namespace rs::app
