# 使っているライブラリと素材のライセンス

Railsim Plus は GNU Lesser General Public License v2.1 で配布しています(全文は `LICENSE`)。
このファイルには配布物に含まれるもの、または配布物が使っている第三者の成果物と、そのライセンスを載せています。

## RailSim II のソースコード(移植元)

- 出典: https://github.com/aizentranza/railsim2(Kinoshita Naoki 氏、LGPL-2.1)
- 振り子傾斜・車輪回転・車体姿勢・カーブの分割・架線柱の配置など、一部の処理をこのソースから移植しています。
  移植した箇所には、ソースのコメントに移植元のクラス名・関数名を書いています(`移植` で検索できます)。
- Railsim Plus は RailSim II の非公式の互換ソフトで、RailSim II とその作者とは関係ありません。
- RailSim II の非公式の拡張版 RailSim II -k-build の拡張形式も読み込めます。-k-build のソースやバイナリは取り込んでいません。

## ライブラリ

| 名前 | 用途 | ライセンス | 配布形態 |
|---|---|---|---|
| OpenAL Soft | 音声再生 | LGPL-2.0 | DLL(動的リンク) |
| assimp | .x の読み込み | BSD-3-Clause | 静的リンク |
| RmlUi | UI | MIT | 静的リンク |
| FreeType | フォント描画 | FreeType License(FTL)を選択 | 静的リンク |
| DirectXTK12 / DirectXTex / DirectXMesh | DX12 補助・画像・メッシュ | MIT | 静的リンク |
| nlohmann/json | JSON | MIT | ヘッダのみ |
| spdlog | ログ | MIT | 静的リンク |
| CLI11 | コマンドライン | BSD-3-Clause | ヘッダのみ |
| magic_enum | 列挙の文字列化 | MIT | ヘッダのみ |
| miniaudio | 音声デコード | MIT-0 / Public Domain | 静的リンク |
| miniz | 更新用 ZIP の読み込み | MIT | 静的リンク |
| WinPixEventRuntime | GPU 計測(PIX) | MIT | DLL |
| Catch2 | テスト(配布物には含めません) | BSL-1.0 | - |

各ライセンスの全文は `licenses/` フォルダに1ファイルずつ置いています(ビルド時に取得したソースの `LICENSE` と、内蔵フォントのライセンスのコピー)。配布物にもこのフォルダを入れています。
FreeType は FTL の全文、OpenAL Soft は本体の `COPYING` と、同梱の pffft の `LICENSE` を置いています。

## 素材

フォント・標準の空・UI の画面ファイルと画像・UI 効果音は、実行ファイルに内蔵しています。UI 効果音の出典は、配布 ZIP では `licenses/UiSounds-CREDITS.md`、ソースでは `assets/sounds/ui/CREDITS.md` にあります。

| 素材 | 出典 | ライセンス |
|---|---|---|
| 内蔵フォント `NotoSansJP-VariableFont_wght.ttf` | Google Fonts(Noto Sans JP) | SIL OFL 1.1(`licenses/NotoSansJP-OFL.txt`) |
| 標準の空の遠景 `Landscape.png` | Poly Haven「lilienstein」を加工 | CC0 |
| UI アイコンのうち、下の自作のもの以外 | Lucide(lucide-icons/lucide)を白1色に加工 | ISC。一部は Feather 由来で MIT(`licenses/Lucide.txt`) |
| UI アイコン `mode_train`・`mode_signal`・`radio_dot`・`toggle_knob`・`loading_train` | Railsim Plus で作成 | Railsim Plus と同じ(LGPL-2.1-only) |
| UI 効果音 `click`・`toggle`・`tab_switch`・`confirm`・`node_place`・`delete`・`train_place`・`warning`(.wav) | Freesound の音を加工(作者と元の URL は効果音の出典に記載) | CC0 1.0 |
| UI 効果音 `shutter.wav`・`focus.wav` | Pixabay の音を加工(作者と元の URL は効果音の出典に記載) | Pixabay Content License。音声ファイル単体での再配布・販売はできません(公開リポジトリには含めていません) |
| UI 効果音 `error.wav` | Railsim Plus で作成 | Railsim Plus と同じ(LGPL-2.1-only) |
