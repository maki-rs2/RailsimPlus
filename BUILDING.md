# Railsim Plus のビルド

ビルドには Visual Studio 2022(C++23)、CMake 3.28 以上、Windows SDK が要ります。

## ビルド

初回のビルドのときだけネットワークにつないでおいてください。依存ライブラリは CMake の FetchContent が自動で取ってきます。

```powershell
cmake -S . -B build
cmake --build build --config Release --target RailsimPlus
```

## 起動

```powershell
.\build\Release\RailsimPlus.exe --help
```

起動オプションの一覧が出ます。

## 配布用 ZIP を作る

展開してそのまま動く、ポータブル版の ZIP を作ります。`build/` の下に `RailsimPlus-win64.zip` ができます。

```powershell
cmake --build build --config Release --target RailsimPlus
cpack --config build/CPackConfig.cmake -C Release
```

効果音の `shutter.wav`・`focus.wav` は素材の利用条件のためこのリポジトリに含めていません。2つが無いままでもビルドはできますが、その音は鳴らず、`cpack` はエラーで止まります。ZIP を作るには、`assets/sounds/ui/` に置いてビルドし直してください(出典は `assets/sounds/ui/CREDITS.md`)。

ZIP には exe、実行に要る DLL(VC++ ランタイムを含みます)、`README.txt`、ライセンス一式が入ります。フォント・標準の空・UI 効果音・UI の画面ファイルと画像は exe に内蔵し、素材のライセンスと出典は `licenses/` に同梱します。ZIP に入れるものは `cmake/ReleasePackage.cmake` で決めています。
