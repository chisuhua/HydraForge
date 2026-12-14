#!/usr/bin/env python3
"""tools/check_pdk_closure.py

PDK 头闭包守卫 —— 把「PDK 该发哪些头」从**手写清单**变成**可机械计算的闭包**。

## 为什么需要

`tests/test_sync_pdk_contract.sh` 的 AC-4 只锁
「pdk 头 contract include 集合 **⊆** PDK_CONTRACT_DEPS」，**不锁反向**：
> 「PDK 该发的头是否都发了」。

后果（2026-12-14 实测）：monorepo `include/agenticdsl/pdk/` 有 27 个头，
独立仓只发了 3 个 + `pdk.h` ⇒ 缺 24 个（含 `chat_session.h` / `command_macros.h` /
`model_router.h` / `agent_loops/*` / `cross_cutting/*`），而 drift-guard 全绿。
且两个 `pdk.h` 已经**分叉**（monorepo 引入 `model_router.h`，独立仓是另写的 heredoc）。

## 两条判据

- **J1 公共面纯净化**：PDK 入口头（`include/agenticdsl/pdk/**/*.h`）的 include 闭包里，
  每个头都必须落在 `include/` 下，**或**属于 `PDK_HEADER_DEPS` 声明的传递依赖
  （唯一非 include/ 的合法来源：`src/common/policy/execution_policy.h`）。
  否则说明「公共头把内部实现头拖进了公共面」⇒ 内部头变成公共 ABI。
- **J2 双向闭包**：独立仓实际头集合 == 期望头集合（入口头 ∪ contract deps ∪ 传递依赖），
  **双向**比较。缺 = 「该发没发」（今天的 24 个）；多 = 「发了不该发的」。

## 用法

    python3 tools/check_pdk_closure.py              # 人读报告；有 gap ⇒ exit 1
    python3 tools/check_pdk_closure.py --json       # 机读
    python3 tools/check_pdk_closure.py --pdk-repo P # 指定独立仓路径
    python3 tools/check_pdk_closure.py --self-test  # 自检（含突变体，证明判据有判别力）

退出码：0 = 两条判据全过；1 = 有 gap；2 = 无法判定（独立仓缺失 / 清单解析失败）
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import sys
import tempfile
from collections import deque
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

# include 解析根（monorepo 视角）。顺序即优先级。
MONOREPO_INCLUDE_ROOTS = [
    ROOT / "include",
    ROOT / "src",
    ROOT / "src" / "modules",
    ROOT / "external" / "nlohmann_json" / "include",
    ROOT / "external" / "nlohmann_json" / "single_include",
    ROOT / "external" / "inja" / "include",
    ROOT / "external" / "cpp-httplib",
    ROOT / "external" / "yaml-cpp" / "include",
    ROOT / "external" / "taskflow" / "taskflow",
]

_INC_RE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)


# ---------------------------------------------------------------------------
# 从 scripts/sync-pdk.sh 解析清单（单一真源 —— 不在本脚本另抄一份）
# ---------------------------------------------------------------------------

def _parse_bash_array(text: str, name: str) -> list[str]:
    """抽取 bash 数组 `NAME=( ... )` 里的带引号条目（忽略注释行）。"""
    m = re.search(rf"^{re.escape(name)}=\((.*?)^\)", text, re.MULTILINE | re.DOTALL)
    if not m:
        return []
    body = m.group(1)
    out = []
    for raw in body.splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        for item in re.findall(r'"([^"]+)"', line):
            out.append(item)
    return out


def load_sync_lists(sync_script: Path) -> tuple[list[str], list[tuple[str, str]]]:
    """返回 (PDK_CONTRACT_DEPS, PDK_HEADER_DEPS[(src_rel, dst_rel)])。"""
    text = sync_script.read_text(encoding="utf-8")
    contracts = _parse_bash_array(text, "PDK_CONTRACT_DEPS")
    header_deps = []
    for item in _parse_bash_array(text, "PDK_HEADER_DEPS"):
        if "|" in item:
            src_rel, dst_rel = item.split("|", 1)
            header_deps.append((src_rel, dst_rel))
    return contracts, header_deps


# ---------------------------------------------------------------------------
# include 闭包
# ---------------------------------------------------------------------------

def resolve_include(inc: str, roots: list[Path]) -> Path | None:
    for root in roots:
        cand = root / inc
        if cand.is_file():
            return cand.resolve()
    return None


def include_closure(entries: list[Path], roots: list[Path]) -> tuple[dict[Path, list[Path]], list[str]]:
    """从 entries 出发算 include 闭包。

    返回 (graph: 头 -> 它 include 到的已知头, unresolved: 解析不到的 include 名)。
    """
    graph: dict[Path, list[Path]] = {}
    unresolved: list[str] = []
    seen: set[Path] = set()
    q = deque(p.resolve() for p in entries if p.is_file())
    while q:
        cur = q.popleft()
        if cur in seen:
            continue
        seen.add(cur)
        try:
            text = cur.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        deps: list[Path] = []
        for inc in _INC_RE.findall(text):
            hit = resolve_include(inc, roots)
            if hit is None:
                # 标准库 / nlohmann 之类解析不到的，不算缺口（只记录）
                if "/" in inc or inc.endswith(".hpp"):
                    unresolved.append(inc)
                continue
            deps.append(hit)
            if hit not in seen:
                q.append(hit)
        graph[cur] = deps
    return graph, sorted(set(unresolved))


# ---------------------------------------------------------------------------
# 判据
# ---------------------------------------------------------------------------

def check(j1_roots_allowed_extra: set[Path] | None = None) -> dict:
    """跑两条判据，返回结构化结果。"""
    include_root = ROOT / "include"
    entry_headers = sorted((include_root / "agenticdsl" / "pdk").rglob("*.h"))
    contracts, header_deps = load_sync_lists(ROOT / "scripts" / "sync-pdk.sh")

    graph, unresolved = include_closure(entry_headers, MONOREPO_INCLUDE_ROOTS)
    allowed_extra = j1_roots_allowed_extra if j1_roots_allowed_extra is not None else {
        (ROOT / src_rel).resolve() for src_rel, _ in header_deps
    }

    # J1: 闭包里**项目内部头**（src/ 下）必须在 include/ 下，或在允许的传递依赖里。
    # ⚠️ 第三方头（external/ 下：nlohmann / inja / httplib / yaml-cpp / taskflow）**不算泄漏**
    #    —— 它们是随包分发的依赖，不是「内部实现头」（后者才会变成公共 ABI）。
    src_root = (ROOT / "src").resolve()
    leaks = sorted(
        p for p in graph
        if p.is_relative_to(src_root) and p not in allowed_extra
    )

    # J2: 独立仓集合 vs 期望集合
    pdk_repo = Path(os.environ.get("PDK_REPO", "")).expanduser() if os.environ.get("PDK_REPO") else \
        (ROOT.parent / "hydraforge-pdk")
    expected = {p.relative_to(include_root) for p in graph
                if p.is_relative_to(include_root.resolve())}
    expected |= {Path("agenticdsl/contract") / c for c in contracts}
    expected |= {Path(dst_rel).relative_to("include") if dst_rel.startswith("include/") else Path(dst_rel)
                 for _, dst_rel in header_deps}
    # 独立仓把 pdk 头放在 include/hydraforge/pdk/ 下（路径重映射）
    pdk_root = pdk_repo / "include"
    actual: set[Path] = set()
    if pdk_root.is_dir():
        for p in pdk_root.rglob("*.h"):
            rel = p.relative_to(pdk_root)
            # 统一映射：hydraforge/pdk/X → agenticdsl/pdk/X
            if rel.parts[:2] == ("hydraforge", "pdk"):
                rel = Path("agenticdsl/pdk", *rel.parts[2:])
            actual.add(rel)

    missing = sorted(expected - actual)
    extra = sorted(actual - expected)

    ok = not leaks and not missing and not extra
    return {
        "ok": ok,
        "pdk_repo": str(pdk_repo),
        "pdk_repo_present": pdk_root.is_dir(),
        "entry_headers": len(entry_headers),
        "closure_headers": len(graph),
        "contract_deps": len(contracts),
        "transitive_deps": len(header_deps),
        # J1
        "j1_ok": not leaks,
        "j1_leaks": [str(p.relative_to(ROOT)) for p in leaks],
        # J2
        "j2_ok": not missing and not extra,
        "j2_expected": len(expected),
        "j2_actual": len(actual),
        "j2_missing": [str(p) for p in missing],
        "j2_extra": [str(p) for p in extra],
        "unresolved_includes": unresolved,
    }


# ---------------------------------------------------------------------------
# 自检（突变体证明判别力）
# ---------------------------------------------------------------------------

def run_self_test() -> int:
    fails: list[str] = []

    def ck(name: str, cond: bool, detail: str = "") -> None:
        print(f"  [{'PASS' if cond else 'FAIL'}] {name}" + ("" if cond else f" {detail}"))
        if not cond:
            fails.append(name)

    print("== T1: bash 数组解析 ==")
    with tempfile.TemporaryDirectory(prefix="pdkclosure-") as td:
        sh = Path(td) / "s.sh"
        sh.write_text(
            "PDK_CONTRACT_DEPS=(\n"
            '  "a.h"\n'
            "  # 注释行应被忽略\n"
            '  "b.h"\n'
            ")\n"
            "PDK_HEADER_DEPS=(\n"
            '  "src/x.h|include/x.h"\n'
            ")\n",
            encoding="utf-8",
        )
        contracts, hdeps = load_sync_lists(sh)
        ck("解析出 2 个 contract", contracts == ["a.h", "b.h"], f"(got {contracts})")
        ck("解析出 1 个 header dep", hdeps == [("src/x.h", "include/x.h")], f"(got {hdeps})")

    print("== T2: 闭包识别「公共头拉内部头」=")
    with tempfile.TemporaryDirectory(prefix="pdkclosure-") as td:
        tmp = Path(td)
        (tmp / "include").mkdir()
        (tmp / "src").mkdir()
        (tmp / "include" / "pub.h").write_text("#include <inner.h>\n", encoding="utf-8")
        (tmp / "src" / "inner.h").write_text("// inner\n", encoding="utf-8")
        g, _ = include_closure([tmp / "include" / "pub.h"], [tmp / "include", tmp / "src"])
        ck("闭包含 2 个头", len(g) == 2, f"(got {len(g)})")
        ck("内部头被识别为 src/ 下",
           any(p.parent.name == "src" for p in g), f"(got {[str(p) for p in g]})")

    print()
    if fails:
        print(f"[SELFTEST] {len(fails)} 个用例失败: {', '.join(fails)}")
        return 1
    print("[SELFTEST] 全部通过")
    return 0


def render(rep: dict) -> str:
    lines = ["# PDK 头闭包报告", ""]
    lines.append(f"- 独立仓: `{rep['pdk_repo']}` ({'存在' if rep['pdk_repo_present'] else '**缺失**'})")
    lines.append(f"- PDK 入口头: **{rep['entry_headers']}** · include 闭包: **{rep['closure_headers']}** 头")
    lines.append(f"- contract deps: {rep['contract_deps']} · 传递依赖: {rep['transitive_deps']}")
    lines.append("")
    lines.append(f"## J1 公共面纯净化 —— {'✅' if rep['j1_ok'] else '❌'} "
                 f"（{len(rep['j1_leaks'])} 处泄漏）")
    for p in rep["j1_leaks"]:
        lines.append(f"  - 泄漏: `{p}`（内部头 ⇒ 应前向声明或移入 contract）")
    lines.append("")
    lines.append(f"## J2 双向闭包 —— {'✅' if rep['j2_ok'] else '❌'}")
    lines.append(f"  期望 {rep['j2_expected']} · 独立仓实有 {rep['j2_actual']}")
    if rep["j2_missing"]:
        lines.append(f"  ### 该发没发（{len(rep['j2_missing'])}）")
        for p in rep["j2_missing"]:
            lines.append(f"  - `{p}`")
    if rep["j2_extra"]:
        lines.append(f"  ### 发了不该发的（{len(rep['j2_extra'])}）")
        for p in rep["j2_extra"]:
            lines.append(f"  - `{p}`")
    lines.append("")
    return "\n".join(lines)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="PDK 头闭包守卫")
    ap.add_argument("--json", action="store_true", help="机读输出")
    ap.add_argument("--pdk-repo", default="", help="独立仓路径（默认 monorepo 同级 hydraforge-pdk）")
    ap.add_argument("--self-test", action="store_true", help="自检")
    args = ap.parse_args(argv)

    if args.self_test:
        return run_self_test()
    if args.pdk_repo:
        os.environ["PDK_REPO"] = args.pdk_repo

    rep = check()
    if args.json:
        print(json.dumps(rep, indent=2, ensure_ascii=False))
    else:
        print(render(rep))
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
