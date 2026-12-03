//
// ModelFolderPbrScan.h - モデルの置き場にある補完画像(_n・_orm)の組を探す
//
// .xファイルは開かず、定義に書かれたモデルのフォルダとその直下のサブフォルダ(1階層だけ)の
// ファイル名だけを見る。ブラウザの一覧づくり用で、ワーカースレッドから呼んでよい。
//
#pragma once

#include <string>
#include <vector>

namespace rs::legacy_pi {
struct PluginDefinition;
}

namespace rs::legacy_plugin {

// 定義の各パーツのモデルファイル(modelFile・baseModelFile・ChangeModelの候補)が置かれた
// フォルダを、baseDirを基準にUTF-8の絶対パスで返す。重複(大文字小文字の違いを含む)は1回にする。
std::vector<std::string> CollectModelFolders(const rs::legacy_pi::PluginDefinition& def, const std::wstring& baseDir);

struct ModelFolderScan {
    bool pbr = false; // 「<名前>.<拡張子>」と「<名前>_n.<拡張子>」または「<名前>_orm.<拡張子>」の組がある
    // 見たフォルダ(モデルのフォルダと直下のサブフォルダ)の「パス<TAB>更新時刻」。並びは一定。
    std::vector<std::string> stamps;
};

// foldersUtf8の各フォルダと直下のサブフォルダを調べる。同じフォルダの一覧は1回しか取らない。
ModelFolderScan ScanModelFolders(const std::vector<std::string>& foldersUtf8);

} // namespace rs::legacy_plugin
