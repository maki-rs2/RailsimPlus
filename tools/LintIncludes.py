"""src/ の #include の向きと循環を検査し、依存のたまり具合(Lakos の NCCD)を数える。

例: python tools/LintIncludes.py            層の向きと循環を検査する(違反があれば終了コード 1)
    python tools/LintIncludes.py --record   今の循環を基準値(tools/IncludeCycles.json)に書き直す
    python tools/LintIncludes.py --metrics  NCCD などの値を出す

検査の中身:
  層の向き   下の層のファイルが上の層のヘッダを include しない(kLayerLevel。同じ段どうしは可)
  循環       同じ名前の .h と .cpp を1つの部品とみなし、部品どうしが include で相互参照になっているものを探す。
             今ある相互参照は基準値に記録し、新しくできる・大きくなる・つながって1つになるとエラーにする
数える値:
  ヘッダの NCCD  ヘッダだけでたどった依存の合計を、同じ数の部品で組んだ平衡二分木の値で割ったもの。
                 再コンパイルの範囲に対応する。Lakos の目安では良い構成で 0.85〜1.10
  部品の NCCD    .cpp からの include も含めて、部品単位で同じように計算したもの。設計上の依存の絡まり
  延べ数         全 .cpp が読むプロジェクト内ヘッダの数の合計
"""
import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import IncludeFanout as fanout  # noqa: E402

sys.stdout.reconfigure(encoding="utf-8")
ROOT = fanout.ROOT
kBaseline = os.path.join(ROOT, "tools", "IncludeCycles.json")

# 下から順の段。下の段のファイルは上の段のヘッダを include しない。
# core と platform はどちらも他の層を読まない土台なので同じ段にする
kLayerLevel = {"core": 0, "platform": 0, "world": 1, "sim": 2, "render": 3, "plugins": 4, "editor": 5, "app": 6}
# 逆向きのまま残している include(読む側, 読まれる側)。消えたら警告で知らせる
kLayerExceptions = {
    ("src/render/resource/MaterialOverwrite.cpp", "src/plugins/schema/parser/Parser.h"),
    ("src/sim/particle/ParticleEmitterParams.h", "src/plugins/schema/EffectorSchema.h"),
}


def SrcGraph() -> dict:
    """src/ のファイル → src/ 内で include しているファイル(どちらもリポジトリからの相対パス)。"""
    includes = fanout.BuildIncludeMap(fanout.CollectFiles())
    graph = {}
    for f, targets in includes.items():
        rel = fanout.Rel(f)
        if rel.startswith("src/"):
            graph[rel] = [t for t in (fanout.Rel(g) for g in targets) if t.startswith("src/")]
    return graph


def Layer(path: str) -> str:
    return path.split("/")[1]


def Component(path: str) -> str:
    return os.path.splitext(path)[0]


def CheckLayers(graph: dict) -> list:
    out = []
    used = set()
    for f in sorted(graph):
        for g in graph[f]:
            if kLayerLevel[Layer(f)] >= kLayerLevel[Layer(g)]:
                continue
            if (f, g) in kLayerExceptions:
                used.add((f, g))
                continue
            out.append(f"{f}:1: 下の層({Layer(f)})から上の層({Layer(g)})を include しない: {g}")
    for f, g in sorted(kLayerExceptions - used):
        out.append(f"警告: {f}:1: 層の向きの例外 {g} が不要になった。tools/LintIncludes.py の kLayerExceptions から外す")
    return out


def ComponentGraph(graph: dict) -> dict:
    edges = {}
    for f, targets in graph.items():
        c = Component(f)
        edges.setdefault(c, set()).update(Component(g) for g in targets if Component(g) != c)
    return edges


def Cycles(edges: dict) -> list:
    """強連結成分のうち2部品以上のもの(Tarjan 法。深い再帰を避けて明示スタックで回す)。"""
    index, low, onStack, stack, result = {}, {}, set(), [], []
    counter = 0
    for root in sorted(edges):
        if root in index:
            continue
        work = [(root, iter(sorted(edges.get(root, ()))))]
        index[root] = low[root] = counter
        counter += 1
        stack.append(root)
        onStack.add(root)
        while work:
            v, it = work[-1]
            w = next(it, None)
            if w is not None:
                if w not in index:
                    index[w] = low[w] = counter
                    counter += 1
                    stack.append(w)
                    onStack.add(w)
                    work.append((w, iter(sorted(edges.get(w, ())))))
                elif w in onStack:
                    low[v] = min(low[v], index[w])
                continue
            work.pop()
            if work:
                low[work[-1][0]] = min(low[work[-1][0]], low[v])
            if low[v] == index[v]:
                members = []
                while True:
                    w = stack.pop()
                    onStack.discard(w)
                    members.append(w)
                    if w == v:
                        break
                if len(members) > 1:
                    result.append(sorted(members))
    return sorted(result, key=lambda m: (-len(m), m))


def LoadBaseline() -> list:
    if not os.path.exists(kBaseline):
        return []
    with open(kBaseline, encoding="utf-8") as fp:
        return [set(m) for m in json.load(fp)["cycles"]]


def CheckCycles(graph: dict) -> list:
    out = []
    baseline = LoadBaseline()
    current = Cycles(ComponentGraph(graph))
    for members in current:
        if any(set(members) <= b for b in baseline):
            continue
        out.append(f"{members[0]}:1: include の相互参照が新しくできたか大きくなった({len(members)} 部品: "
                   f"{', '.join(members[:6])}{' ...' if len(members) > 6 else ''})。"
                   "相互参照を作った include をやめるか、共通部分を別の部品へ切り出す")
    for b in baseline:
        if not any(b <= set(m) for m in current):
            out.append("警告: tools/IncludeCycles.json:1: 記録した相互参照が小さくなった。"
                       "python tools/LintIncludes.py --record で基準値を書き直す")
            break
    return out


def Closures(edges: dict) -> dict:
    out = {}
    for start in edges:
        seen, stack = set(), [start]
        while stack:
            v = stack.pop()
            if v not in seen:
                seen.add(v)
                stack.extend(edges.get(v, ()))
        out[start] = seen
    return out


def Nccd(edges: dict) -> float:
    n = len(edges)
    ccd = sum(len(s) for s in Closures(edges).values())
    balanced = (n + 1) * math.log2(n + 1) - n
    return ccd / balanced if balanced else 0.0


def Metrics(graph: dict) -> list:
    headerEdges = {f: set(t) for f, t in graph.items() if f.endswith(".h")}
    closures = Closures({f: set(t) for f, t in graph.items()})
    reads = sum(len(closures[f]) - 1 for f in graph if f.endswith(".cpp"))
    return [("ヘッダのNCCD", f"{Nccd(headerEdges):.2f}"), ("部品のNCCD", f"{Nccd(ComponentGraph(graph)):.2f}"),
            ("読むヘッダの延べ数", str(reads))]


def Record(graph: dict) -> None:
    cycles = Cycles(ComponentGraph(graph))
    with open(kBaseline, "w", encoding="utf-8", newline="\n") as fp:
        json.dump({"cycles": cycles}, fp, ensure_ascii=False, indent=1)
        fp.write("\n")
    print(f"{len(cycles)} 個の相互参照を記録した({sum(len(m) for m in cycles)} 部品)")


def Main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--record", action="store_true")
    ap.add_argument("--metrics", action="store_true")
    a = ap.parse_args()
    graph = SrcGraph()
    if a.record:
        Record(graph)
        return 0
    if a.metrics:
        print("、".join(f"{name} {value}" for name, value in Metrics(graph)))
        return 0
    problems = CheckLayers(graph) + CheckCycles(graph)
    for p in problems:
        print(p)
    real = [p for p in problems if not p.startswith("警告: ")]
    print(f"{len(real)} 件")
    return 1 if real else 0


if __name__ == "__main__":
    sys.exit(Main())
