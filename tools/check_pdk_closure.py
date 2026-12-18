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

## 两条判据（**2026-12-15 口径修正**）

> ⚠️ **口径修正的原因**（实测得出，不是设计偏好）：原 J1/J2 以「monorepo 的 27 个 pdk 入口头」
> 为口径量「独立仓的发布面」，而**两者的头集合根本不同构** —— 独立仓的 4 个 pdk 入口头
> （`pdk.h` / `tool_macros.h` / `agent_macros.h` / `safe_exec.h`）是 **sync 生成的 standalone 形态**
> （`agent_macros.h` 是带 stub 的改写版，与 monorepo 版本**不是同一份文件**）⇒
> 原口径要求独立仓发布 monorepo 的 pdk 入口头 + 其 30 个 include/ + 16 个 src/ 依赖
> ⇒ **其中含已废弃面**（`agent_loops/*` 6 个 + `cross_cutting/*` 8 个）
> ⇒ **与提案「明确不做」直接冲突** ⇒ 原 AC-2 不可满足。
>
> ⇒ 修正后：**阻塞判据只针对「独立仓已承诺发布的 contract 面」**（= 提案「附」段的口径：
> 「本提案只针对**已承诺发布的 17 个 contract 头**的**自洽性**」）；monorepo 侧的公共面纯净化
> 降级为**诊断项**（修复它需全仓头文件重组 —— `src/core/types/{budget,context,node}.h` 等
> 要搬进 `include/` ⇒ 100+ 文件受影响 ⇒ 不在本提案范围；且 **SDK 层已由
> `install(DIRECTORY src/core/ src/common/)` 覆盖** ⇒ 不是坏包问题）。

- **J1 发布面纯净化**：**contract 面**（17 个 `PDK_CONTRACT_DEPS` 头）的 include 闭包里，
  每个 `src/` 内部头都**必须已发布**（出现在 `PDK_HEADER_DEPS` 的 dst 中）。
  否则 = 「一个未发布的内部头变成了公共 ABI 依赖」⇒ 消费方
  `include <agenticdsl/contract/itool_registry.h>` 会编译失败。
- **J2 发布面双向闭包**：独立仓实有的头集合 == 期望头集合，**双向**比较。
  期望 =（contract 面闭包 ∩ `include/`）∪（`PDK_HEADER_DEPS` 的 dst）∪（`PDK_STANDALONE_ENTRY_HEADERS`）。
  缺 = 「该发没发」；多 = 「发了不该发的」。
- **J1′ monorepo 公共面纯净化（诊断，不阻塞）**：monorepo 的 pdk 入口头闭包里的 `src/` 泄漏
  —— **已知缺口**，见上。

## 第三条判据（2026-12-16 增，`pdk-release-face-content-drift-guard`）

- **J3 发布面内容一致**：`sync-pdk.sh` 的**逐字复制**发布面文件（contract 头 / extra public 头 /
  `PDK_HEADER_DEPS` / 非生成的 standalone 入口头）在 monorepo 与独立仓两侧**内容必须一致**。
  不一致 = 「改了发布面头但没跑 sync」⇒ 逐条点名并 exit 1。生成型文件（`pdk.h` / `agent_macros.h`）
  不参与比较（形态不同会假红；其存在性由 J2 管）。

## 用法

    python3 tools/check_pdk_closure.py              # 人读报告；有 gap ⇒ exit 1
    python3 tools/check_pdk_closure.py --json       # 机读
    python3 tools/check_pdk_closure.py --pdk-repo P # 指定独立仓路径
    python3 tools/check_pdk_closure.py --self-test  # 自检（含突变体，证明判据有判别力）

退出码：0 = 两条判据全过；1 = 有 gap；2 = 无法判定（独立仓缺失 / 清单解析失败）
"""
from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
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


def load_sync_lists(sync_script: Path) -> tuple[list[str], list[tuple[str, str]], list[str], list[str]]:
    """返回 (PDK_CONTRACT_DEPS, PDK_HEADER_DEPS[(src_rel, dst_rel)],
             PDK_EXTRA_PUBLIC_HEADERS, PDK_STANDALONE_ENTRY_HEADERS)。"""
    text = sync_script.read_text(encoding="utf-8")
    contracts = _parse_bash_array(text, "PDK_CONTRACT_DEPS")
    header_deps = []
    for item in _parse_bash_array(text, "PDK_HEADER_DEPS"):
        if "|" in item:
            src_rel, dst_rel = item.split("|", 1)
            header_deps.append((src_rel, dst_rel))
    extra_public = _parse_bash_array(text, "PDK_EXTRA_PUBLIC_HEADERS")
    standalone_entry = _parse_bash_array(text, "PDK_STANDALONE_ENTRY_HEADERS")
    return contracts, header_deps, extra_public, standalone_entry


# ---------------------------------------------------------------------------
# J3：发布面「逐字复制」文件的内容一致性（monorepo ↔ 独立仓）
# ---------------------------------------------------------------------------

# 生成型（sync 改写 / heredoc 生成）的 standalone 入口头 —— 形态与 monorepo 不同，
# 不参与内容比较（会比出假红）；它们的存在性由 J2 的双向闭包保证。
_GENERATED_STANDALONE_ENTRY = {"pdk.h", "agent_macros.h"}


def sync_copy_pairs(monorepo_root: Path, sync_script: Path) -> list[tuple[str, str]]:
    """J3 映射：[(monorepo 相对路径, 独立仓相对路径)] —— 只含**逐字复制**的文件。

    来源 = `sync-pdk.sh` 的既有清单（单一真源，不另抄一份）：
    contract 头（同相对路径）· extra public 头（同相对路径）· `PDK_HEADER_DEPS`（src→include 映射）·
    非生成的 standalone 入口头（`include/agenticdsl/pdk/<h>` → `include/hydraforge/pdk/<h>`）。
    """
    contracts, header_deps, extra_public, standalone_entry = load_sync_lists(sync_script)
    pairs: list[tuple[str, str]] = []
    for c in contracts:
        rel = f"include/agenticdsl/contract/{c}"
        pairs.append((rel, rel))
    for rel in extra_public:
        pairs.append((f"include/{rel}", f"include/{rel}"))
    for src_rel, dst_rel in header_deps:
        pairs.append((src_rel, dst_rel))
    for h in standalone_entry:
        if h in _GENERATED_STANDALONE_ENTRY:
            continue
        pairs.append((f"include/agenticdsl/pdk/{h}", f"include/hydraforge/pdk/{h}"))
    return pairs


def content_drift(monorepo_root: Path, pdk_repo: Path,
                  sync_script: Path) -> list[tuple[str, str]]:
    """J3 判定（可单测）：逐字复制文件两侧内容不一致（或缺文件）⇒ 返回漂移对。

    返回 [(monorepo_rel, pdk_rel)]；空 = 全一致。
    """
    out: list[tuple[str, str]] = []
    for src_rel, dst_rel in sync_copy_pairs(monorepo_root, sync_script):
        src = monorepo_root / src_rel
        dst = pdk_repo / dst_rel
        if not src.is_file() or not dst.is_file():
            out.append((src_rel, dst_rel))
            continue
        if src.read_bytes() != dst.read_bytes():
            out.append((src_rel, dst_rel))
    return out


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

def unpublished_internal_headers(graph: dict[Path, list[Path]], src_root: Path,
                                published_src: set[Path]) -> list[Path]:
    """J1 判定（可单测）：闭包里**未发布**的 src/ 内部头。

    「已发布」= 出现在 PDK_HEADER_DEPS 的 dst 里（src/ → include/ 映射）。
    """
    return sorted(
        p for p in graph
        if p.is_relative_to(src_root) and p not in published_src
    )


def check() -> dict:
    """跑两条判据，返回结构化结果。"""
    include_root = ROOT / "include"
    src_root = (ROOT / "src").resolve()
    entry_headers = sorted((include_root / "agenticdsl" / "pdk").rglob("*.h"))
    contracts, header_deps, extra_public, standalone_entry = load_sync_lists(
        ROOT / "scripts" / "sync-pdk.sh"
    )

    # ── contract 面 = 已承诺发布的那 17 个头（独立仓里逐字复制 ⇒ 闭包与 monorepo 一致）──
    contract_paths = [include_root / "agenticdsl" / "contract" / c for c in contracts]
    contract_graph, _ = include_closure(contract_paths, MONOREPO_INCLUDE_ROOTS)
    published_src = {
        (ROOT / src_rel).resolve() for src_rel, _ in header_deps
    }  # 已发布（src/ → include/ 映射）的内部头

    # J1: contract 面闭包里的 src/ 内部头必须**全部已发布**
    unpublished_src = unpublished_internal_headers(contract_graph, src_root, published_src)
    contract_include = {
        p.relative_to(include_root.resolve())
        for p in contract_graph
        if p.is_relative_to(include_root.resolve())
    }

    # J2: 独立仓集合 vs 期望集合
    pdk_repo = Path(os.environ.get("PDK_REPO", "")).expanduser() if os.environ.get("PDK_REPO") else \
        (ROOT.parent / "hydraforge-pdk")
    expected = set(contract_include)
    expected |= {Path(dst_rel).relative_to("include") if dst_rel.startswith("include/") else Path(dst_rel)
                 for _, dst_rel in header_deps}
    expected |= {Path("agenticdsl/pdk") / h for h in standalone_entry}
    # 额外公共头：原先 5 个恰好在 contract 闭包里；2026-12-18 起含可选扩展契约
    # `iturn_provider_tool_call_delta.h`（turn_provider_adapter.h 的依赖，不在 17 头闭包里）
    # ⇒ 显式并入期望集合（否则会被判成「发了不该发的」）。
    expected |= {Path(rel) for rel in extra_public}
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

    # J1′（诊断，不阻塞）: monorepo 的 pdk 入口头闭包里的 src/ 泄漏 —— 已知缺口
    full_graph, unresolved = include_closure(entry_headers, MONOREPO_INCLUDE_ROOTS)
    monorepo_leaks = unpublished_internal_headers(full_graph, src_root, published_src)

    # J3（阻塞）: 逐字复制文件的「monorepo ↔ 独立仓」内容一致（防「改了头忘 sync」静默漂移）
    sync_script = ROOT / "scripts" / "sync-pdk.sh"
    copy_pairs = sync_copy_pairs(ROOT, sync_script)
    drifted = content_drift(ROOT, pdk_repo, sync_script) if pdk_root.is_dir() else []

    ok = not unpublished_src and not missing and not extra and not drifted
    return {
        "ok": ok,
        "pdk_repo": str(pdk_repo),
        "pdk_repo_present": pdk_root.is_dir(),
        "entry_headers": len(entry_headers),
        "closure_headers": len(full_graph),
        "contract_deps": len(contracts),
        "transitive_deps": len(header_deps),
        "extra_public_headers": len(extra_public),
        "standalone_entry_headers": len(standalone_entry),
        # J1（阻塞）
        "j1_ok": not unpublished_src,
        "j1_leaks": [str(p.relative_to(ROOT)) for p in unpublished_src],
        # J2（阻塞）
        "j2_ok": not missing and not extra,
        "j2_expected": len(expected),
        "j2_actual": len(actual),
        "j2_missing": [str(p) for p in missing],
        "j2_extra": [str(p) for p in extra],
        # J3（阻塞）：发布面逐字复制文件的内容一致
        "j3_ok": not drifted,
        "j3_checked": len(copy_pairs),
        "j3_drifted": [f"{a} ↔ {b}" for a, b in drifted],
        # J1′（诊断）
        "j1p_ok": not monorepo_leaks,
        "j1p_leaks": [str(p.relative_to(ROOT)) for p in monorepo_leaks],
        "unresolved_includes": unresolved,
    }


# ---------------------------------------------------------------------------
# 发布面「独立可编译」守卫（AC-1：17 个 contract 头逐个 -fsyntax-only）
# ---------------------------------------------------------------------------

def build_published_face_tree(tree: Path, contracts: list[str], header_deps: list[tuple[str, str]],
                              extra_public: list[str]) -> Path:
    """按发布清单重建「安装树」的 include/ 面（离线、确定性、不依赖独立仓）。

    ⇒ 复刻 `cmake --install` 对 PDK 仓的产出：`install(DIRECTORY include/ ...)`
    + nlohmann 的 `install(DIRECTORY external/nlohmann_json/single_include/ ...)`。
    """
    inc = tree / "include"
    inc.mkdir(parents=True, exist_ok=True)
    for c in contracts:
        src = ROOT / "include" / "agenticdsl" / "contract" / c
        dst = inc / "agenticdsl" / "contract" / c
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    for rel in extra_public:
        src = ROOT / "include" / rel
        dst = inc / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    for src_rel, dst_rel in header_deps:
        src = ROOT / src_rel
        rel = dst_rel[len("include/"):] if dst_rel.startswith("include/") else dst_rel
        dst = inc / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
    # nlohmann（随包分发的第三方头；PDK 的头文件依赖它）
    nlohmann = inc / "nlohmann" / "json.hpp"
    nlohmann.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ROOT / "external" / "nlohmann_json" / "single_include" / "nlohmann" / "json.hpp",
                    nlohmann)
    return inc


def compile_contract_face(contracts: list[str], header_deps: list[tuple[str, str]],
                          extra_public: list[str], mutate: str = "") -> dict:
    """对发布面做「只给安装树 include」的逐头编译。

    mutate: "" = 正常；"drop-extra" = 砍掉 PDK_EXTRA_PUBLIC_HEADERS 的第 1 项（突变体）；
             "drop-header-dep" = 砍掉 PDK_HEADER_DEPS 的第 1 项（突变体）。
    """
    contracts = list(contracts)
    header_deps = list(header_deps)
    extra_public = list(extra_public)
    if mutate == "drop-extra" and extra_public:
        extra_public = extra_public[1:]
    if mutate == "drop-header-dep" and header_deps:
        header_deps = header_deps[1:]

    cxx = os.environ.get("CXX", "g++")
    results: list[tuple[str, bool, str]] = []
    with tempfile.TemporaryDirectory(prefix="pdkface-") as td:
        inc = build_published_face_tree(Path(td), contracts, header_deps, extra_public)

        def _one(c: str) -> tuple[str, bool, str]:
            target = inc / "agenticdsl" / "contract" / c
            proc = subprocess.run(
                [cxx, "-std=c++23", "-fsyntax-only", "-I", str(inc), str(target)],
                capture_output=True, text=True,
            )
            first = (proc.stderr or "").strip().splitlines()
            return (c, proc.returncode == 0, first[0] if first else "")

        # 并行编译（17 个头 ⇒ 串行约 2 分钟 ⇒ 与门禁同跑时不可接受）
        # 突变体模式下**首个失败即可**（判别力只需证明「会红」）⇒ 早退省时。
        if mutate:
            for c in contracts:
                ok, msg = _one(c)
                if not ok:
                    results.append((c, ok, msg))
                    break
        else:
            with concurrent.futures.ThreadPoolExecutor(
                max_workers=min(8, (os.cpu_count() or 4))
            ) as pool:
                results = list(pool.map(_one, contracts))
    passed = sum(1 for _, ok, _ in results if ok)
    return {
        "total": len(results),
        "passed": passed,
        "failed": [(c, msg) for c, ok, msg in results if not ok],
        "mutate": mutate,
    }


def render_compile_face(rep: dict) -> str:
    lines = ["# PDK 发布面独立可编译报告", ""]
    lines.append(f"- contract 头: **{rep['passed']}/{rep['total']}** 通过 `-std=c++23 -fsyntax-only`"
                 f"（只给安装树 include）")
    if rep["mutate"]:
        lines.append(f"- ⚠️ **突变体模式**: `{rep['mutate']}`（用于证明判据有判别力）")
    if rep["failed"]:
        lines.append(f"### 编译失败（{len(rep['failed'])}）")
        for c, msg in rep["failed"]:
            lines.append(f"  - `{c}`: {msg}")
    lines.append("")
    return "\n".join(lines)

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
            ")\n"
            "PDK_EXTRA_PUBLIC_HEADERS=(\n"
            '  "agenticdsl/contract/c.h"\n'
            ")\n"
            "PDK_STANDALONE_ENTRY_HEADERS=(\n"
            '  "pdk.h"\n'
            ")\n",
            encoding="utf-8",
        )
        contracts, hdeps, extra_public, standalone_entry = load_sync_lists(sh)
        ck("解析出 2 个 contract", contracts == ["a.h", "b.h"], f"(got {contracts})")
        ck("解析出 1 个 header dep", hdeps == [("src/x.h", "include/x.h")], f"(got {hdeps})")
        ck("解析出 1 个 extra public header", extra_public == ["agenticdsl/contract/c.h"],
           f"(got {extra_public})")
        ck("解析出 1 个 standalone entry header", standalone_entry == ["pdk.h"],
           f"(got {standalone_entry})")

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

    print("== T3: J1 判别力（未发布的内部头 ⇒ 必须报出来）=")
    with tempfile.TemporaryDirectory(prefix="pdkclosure-") as td:
        tmp = Path(td)
        (tmp / "include").mkdir()
        (tmp / "src").mkdir()
        (tmp / "include" / "pub.h").write_text("#include <inner.h>\n", encoding="utf-8")
        (tmp / "src" / "inner.h").write_text("// inner\n", encoding="utf-8")
        g, _ = include_closure([tmp / "include" / "pub.h"], [tmp / "include", tmp / "src"])
        src_root = (tmp / "src").resolve()
        inner = (tmp / "src" / "inner.h").resolve()
        # 突变体 A：内部头**未**发布 ⇒ 必须被 J1 抓到
        leaks = unpublished_internal_headers(g, src_root, published_src=set())
        ck("未发布的内部头被抓到", inner in leaks, f"(got {[str(p) for p in leaks]})")
        # 突变体 B：同一张图，声明它**已**发布 ⇒ 必须不再报
        leaks2 = unpublished_internal_headers(g, src_root, published_src={inner})
        ck("已发布的内部头不再报", not leaks2, f"(got {[str(p) for p in leaks2]})")
        # 突变体 C：include/ 下的头**永远不算**内部头泄漏（哪怕没发布）
        pub = (tmp / "include" / "pub.h").resolve()
        leaks3 = unpublished_internal_headers(g, src_root, published_src=set())
        ck("include/ 下的头不算内部头", pub not in leaks3,
           f"(got {[str(p) for p in leaks3]})")

    print("== T4: J3 内容漂移（monorepo ↔ 独立仓）判别力 ==")
    with tempfile.TemporaryDirectory(prefix="pdkclosure-") as td:
        tmp = Path(td)
        mono = tmp / "mono"
        pdk = tmp / "pdk"
        (mono / "include" / "agenticdsl" / "contract").mkdir(parents=True)
        (pdk / "include" / "agenticdsl" / "contract").mkdir(parents=True)
        sh = tmp / "s.sh"
        sh.write_text(
            "PDK_CONTRACT_DEPS=(\n"
            '  "a.h"\n'
            ")\n"
            "PDK_HEADER_DEPS=(\n"
            ")\n"
            "PDK_EXTRA_PUBLIC_HEADERS=(\n"
            ")\n"
            "PDK_STANDALONE_ENTRY_HEADERS=(\n"
            '  "pdk.h"\n'
            '  "tool_macros.h"\n'
            ")\n",
            encoding="utf-8",
        )
        (mono / "include" / "agenticdsl" / "contract" / "a.h").write_text("// v1\n", encoding="utf-8")
        (pdk / "include" / "agenticdsl" / "contract" / "a.h").write_text("// v1\n", encoding="utf-8")
        # 非生成的 standalone 入口头（tool_macros.h）映射到 hydraforge/pdk/ —— 先建两侧一致
        (mono / "include" / "agenticdsl" / "pdk").mkdir(parents=True)
        (pdk / "include" / "hydraforge" / "pdk").mkdir(parents=True)
        (mono / "include" / "agenticdsl" / "pdk" / "tool_macros.h").write_text("// t\n", encoding="utf-8")
        (pdk / "include" / "hydraforge" / "pdk" / "tool_macros.h").write_text("// t\n", encoding="utf-8")
        ck("同步后无漂移", content_drift(mono, pdk, sh) == [], f"(got {content_drift(mono, pdk, sh)})")
        (pdk / "include" / "agenticdsl" / "contract" / "a.h").write_text("// v2\n", encoding="utf-8")
        d = content_drift(mono, pdk, sh)
        ck("一个字节不同 ⇒ 捕到漂移",
           d == [("include/agenticdsl/contract/a.h", "include/agenticdsl/contract/a.h")],
           f"(got {d})")
        # 非生成的 standalone 入口头（tool_macros.h）也要比（映射到 hydraforge/pdk/）
        (pdk / "include" / "hydraforge" / "pdk" / "tool_macros.h").write_text("// t-old\n", encoding="utf-8")
        d2 = content_drift(mono, pdk, sh)
        ck("standalone 入口头（复制型）漂移也报",
           ("include/agenticdsl/pdk/tool_macros.h",
            "include/hydraforge/pdk/tool_macros.h") in d2, f"(got {d2})")
        # 生成型 pdk.h 不同 ⇒ 不比较（不假红）
        (mono / "include" / "agenticdsl" / "pdk" / "pdk.h").write_text("// monorepo\n", encoding="utf-8")
        (pdk / "include" / "hydraforge" / "pdk" / "pdk.h").write_text("// generated\n", encoding="utf-8")
        d3 = content_drift(mono, pdk, sh)
        ck("生成型 pdk.h 不同 ⇒ 不算漂移", d3 == d2, f"(got {d3})")

    print()
    if fails:
        print(f"[SELFTEST] {len(fails)} 个用例失败: {', '.join(fails)}")
        return 1
    print("[SELFTEST] 全部通过")
    return 0


def render(rep: dict) -> str:
    lines = ["# PDK 头闭包报告", ""]
    lines.append(f"- 独立仓: `{rep['pdk_repo']}` ({'存在' if rep['pdk_repo_present'] else '**缺失**'})")
    lines.append(f"- contract 面: **{rep['contract_deps']}** 头"
                 f" · 额外公共头: **{rep['extra_public_headers']}**"
                 f" · standalone 入口头: **{rep['standalone_entry_headers']}**"
                 f" · 传递依赖: **{rep['transitive_deps']}**")
    lines.append(f"- PDK 入口头: **{rep['entry_headers']}** · include 闭包: **{rep['closure_headers']}** 头")
    lines.append("")
    lines.append(f"## J1 发布面纯净化 —— {'✅' if rep['j1_ok'] else '❌'} "
                 f"（{len(rep['j1_leaks'])} 处未发布的内部头）")
    for p in rep["j1_leaks"]:
        lines.append(f"  - 未发布: `{p}`（contract 面闭包里的内部头 ⇒ 消费方编译失败）")
    lines.append("")
    lines.append(f"## J2 发布面双向闭包 —— {'✅' if rep['j2_ok'] else '❌'}")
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
    lines.append(f"## J3 发布面内容一致（monorepo ↔ 独立仓）—— {'✅' if rep['j3_ok'] else '❌'} "
                 f"（检查 {rep['j3_checked']} 个逐字复制文件）")
    if rep["j3_drifted"]:
        lines.append("  （改了发布面头但没跑 scripts/sync-pdk.sh？）")
        for d in rep["j3_drifted"]:
            lines.append(f"  - 漂移: `{d}`")
    lines.append("")
    lines.append(f"## J1′ monorepo 公共面纯净化（诊断 · **不阻塞**）—— "
                 f"{'✅' if rep['j1p_ok'] else '⚠️'} （{len(rep['j1p_leaks'])} 处泄漏）")
    lines.append("  ⚠️ **已知缺口**：修复需把 `src/core/types/{budget,context,node}.h` 等搬进 `include/`"
                 "（100+ 文件受影响）⇒ 不在 `pdk-standalone-header-closure` 范围；"
                 "且 **SDK 层已由 `install(DIRECTORY src/core/ src/common/)` 覆盖** ⇒ 不是坏包问题。")
    for p in rep["j1p_leaks"]:
        lines.append(f"  - 泄漏: `{p}`")
    lines.append("")
    return "\n".join(lines)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="PDK 头闭包守卫")
    ap.add_argument("--json", action="store_true", help="机读输出")
    ap.add_argument("--pdk-repo", default="", help="独立仓路径（默认 monorepo 同级 hydraforge-pdk）")
    ap.add_argument("--self-test", action="store_true", help="自检")
    ap.add_argument("--compile-face", action="store_true",
                    help="发布面独立可编译守卫（AC-1：逐个 contract 头 -fsyntax-only）")
    ap.add_argument("--mutate", default="", choices=["", "drop-extra", "drop-header-dep"],
                    help="突变体模式（证明判据有判别力；正常判据下不应使用）")
    args = ap.parse_args(argv)

    if args.self_test:
        return run_self_test()
    if args.pdk_repo:
        os.environ["PDK_REPO"] = args.pdk_repo

    if args.compile_face:
        contracts, header_deps, extra_public, _ = load_sync_lists(ROOT / "scripts" / "sync-pdk.sh")
        rep = compile_contract_face(contracts, header_deps, extra_public, args.mutate)
        if args.json:
            print(json.dumps(rep, indent=2, ensure_ascii=False))
        else:
            print(render_compile_face(rep))
        return 0 if not rep["failed"] else 1

    rep = check()
    if args.json:
        print(json.dumps(rep, indent=2, ensure_ascii=False))
    else:
        print(render(rep))
    if not rep["pdk_repo_present"]:
        # 独立仓缺失 ⇒ **无法判定**（不是「通过」，也不是「失败」）⇒ exit 2
        # ⇒ ctest 侧用 SKIP_RETURN_CODE 2 显式标 Skipped（见根 CMakeLists 的注册处）
        print("[SKIP] 独立仓缺失 ⇒ 无法判定发布面双向闭包（exit 2）", file=sys.stderr)
        return 2
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
