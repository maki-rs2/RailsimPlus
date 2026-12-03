"""UI の文言を assets/locale/strings.json を通さずに直書きしていないかを、変更した行だけに掛けて検査する。

使い方(リポジトリのルートで):
  python tools/LintUiText.py            HEAD との差分を検査する
  python tools/LintUiText.py --base REF REF との差分を検査する
  python tools/LintUiText.py --all      全行を検査する(残りの総量を見たいとき)

検査の中身:
  RML    assets/ui の .rml で、要素の本文と title・placeholder 属性、データ式の中の文字列に日本語があるもの
  C++    UI を組み立てる層(kCppDirs)とレイアウト警告の生成元(kCppFiles)の日本語リテラル。ログ・例外・static_assert は対象外
違反は「ファイル:行: 理由」で出して終了コード 1 で終わる。
"""
import argparse
import re
import subprocess
import sys

sys.stdout.reconfigure(encoding="utf-8")

kJa = re.compile(r"[぀-ヿ一-鿿]")
kCppDirs = ("src/app/action/", "src/app/rmlui/", "src/app/workspace/", "src/app/ui/", "src/app/entry/",
            "src/app/plugin_session/", "src/app/update/", "src/editor/tool/")
# 下位層ではLayoutWarningを生成するファイルだけを検査し、パーサの診断や幾何計算の理由は含めない。
kCppFiles = {
    "src/plugins/layout/PluginTreeSchema.cpp", "src/plugins/layout/RailwayPluginSetSchema.cpp",
    "src/plugins/layout/Rs2DiaImport.cpp", "src/plugins/layout/Rs2EdgeBuild.cpp", "src/plugins/layout/Rs2Import.cpp",
    "src/plugins/layout/Rs2NodeBuild.cpp", "src/plugins/layout/Rs2PlatformParent.cpp", "src/plugins/layout/Rs2Schema.cpp",
    "src/plugins/layout/Rs2WarpImport.cpp", "src/plugins/layout/SceneryTemplateParse.cpp",
    "src/plugins/layout/SceneryTemplateSchema.cpp", "src/plugins/layout/TrainGroupTemplateSchema.cpp",
    "src/plugins/schema/PluginSchema.cpp", "src/plugins/schema/SchemaParts.cpp", "src/plugins/schema/SchemaPlacement.cpp",
    "src/world/alignment/TrackGraphIntegrity.cpp", "src/world/alignment/TrackGraphWholeSerialize.cpp",
}
kCppNonUiLiterals: dict = {}
# 仮データ・開発用の画面・コマンドラインの説明は、翻訳の対象にしない
kExempt = re.compile(r"Placeholder\.cpp$|^src/app/entry/AppCommandLine\.cpp$|^src/app/rmlui/RmlUiProtoView\.cpp$"
                     r"|^src/app/rmlui/RmlUiRenderInterface\.cpp$|^assets/ui/rmlui_proto/")
kLiteral = re.compile(r'"((?:[^"\\]|\\.)*)"')
# 直前の数行にこれがあれば、ログ・例外の文言とみなす(複数行にまたがる呼び出しのため)
kNotUi = re.compile(r"spdlog::|\bthrow\b|runtime_error|static_assert|\bLog[A-Z]\w*\(")
kRmlText = re.compile(r">([^<>]*)<|\b(?:title|placeholder)=\"([^\"]*)\"|'([^']*)'")
kMessage = "UI の文言は assets/locale/strings.json に足して Localization::Text で引く"


def Run(args):
    return subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace").stdout


def ChangedLines(base: str, scanAll: bool) -> dict:
    """{ファイル: [(開始行, 終了行), ...]}。対象は kCppDirs・kCppFiles の .cpp と assets/ui の .rml。"""
    paths = ["src", "assets/ui"]
    out = {}
    if scanAll:
        for f in Run(["git", "ls-files", "--", *paths]).split():
            out[f] = [(1, 10**9)]
    else:
        cur = None
        for line in Run(["git", "diff", "-U0", "--no-color", base, "--", *paths]).splitlines():
            if line.startswith("+++ b/"):
                cur = line[6:]
            elif line.startswith("@@") and cur:
                m = re.match(r"@@ -\S+ \+(\d+)(?:,(\d+))? @@", line)
                start, count = int(m.group(1)), int(m.group(2) or 1)
                if count > 0:
                    out.setdefault(cur, []).append((start, start + count - 1))
        for f in Run(["git", "ls-files", "-o", "--exclude-standard", "--", *paths]).split():
            out[f] = [(1, 10**9)]
    return {f: r for f, r in out.items() if IsTarget(f)}


def IsTarget(f: str) -> bool:
    if kExempt.search(f):
        return False
    return (f.endswith(".cpp") and (f.startswith(kCppDirs) or f in kCppFiles)) or (f.endswith(".rml") and f.startswith("assets/ui/"))


def CppHits(lines: list, no: int, file: str) -> list:
    code = lines[no - 1].split("//")[0]
    nonUi = kCppNonUiLiterals.get(file, set())
    hits = [s for s in kLiteral.findall(code) if kJa.search(s) and s not in nonUi]
    if hits and kNotUi.search(" ".join(lines[max(0, no - 4):no])):
        return []
    return hits


def RmlHits(lines: list, no: int) -> list:
    text = re.sub(r"<!--.*?-->", "", lines[no - 1])
    # title 要素はアプリから参照されず画面にも出ないため、翻訳の対象にしない。
    if re.search(r"<title\b", text):
        return []
    return [s for g in kRmlText.findall(text) for s in g if kJa.search(s)]


def Check(changed: dict) -> list:
    out = []
    for f, ranges in sorted(changed.items()):
        with open(f, encoding="utf-8", errors="replace") as fp:
            lines = fp.read().splitlines()
        if f.endswith(".rml"):
            # 複数行のコメントの中は見ない
            inComment = [False] * (len(lines) + 1)
            state = False
            for i, l in enumerate(lines, 1):
                inComment[i] = state and "-->" not in l
                if "<!--" in l and "-->" not in l.split("<!--")[-1]:
                    state = True
                elif "-->" in l:
                    state = False
        for no in range(1, len(lines) + 1):
            if not any(a <= no <= b for a, b in ranges):
                continue
            if f.endswith(".rml"):
                hits = [] if inComment[no] else RmlHits(lines, no)
            else:
                hits = CppHits(lines, no, f)
            if hits:
                out.append(f"{f}:{no}: {kMessage}: {hits[0][:40]}")
    return out


def Main() -> int:
    ap = argparse.ArgumentParser(description="UI 文言の直書きの検査(変更した行だけ)")
    ap.add_argument("--base", default="HEAD")
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args()
    problems = Check(ChangedLines(a.base, a.all))
    for p in problems:
        print(p)
    print(f"{len(problems)} 件")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(Main())
