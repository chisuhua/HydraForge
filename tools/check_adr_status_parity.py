#!/usr/bin/env python3
"""ADR 状态解析的对拍守卫（change `2026-12-09-adr-index-audit-status-alignment`）。

背景：同一批 ADR 的状态被**三个**工具各自解析（`adr_lint.py` / `adr_relationships.py` /
`doc_metrics.py`），历史上三份正则**历来不同**（`📋 Audit` 分支缺一边、`**` 不容忍、
`## 状态变更` 被当成状态章节）⇒ `relationships.md` 与 `active-status.md` 的计数互相矛盾。

本脚本只报**可机判**的三类，不扩大到正文质量：

1. **逐文件对拍**：被两个工具共同扫描的 ADR（`adr_relationships` 扫描集中**非**
   impl-scope 的部分），两侧解析出的状态标签（去 `*` 后）必须相同。
2. **白名单**：`adr_relationships` 产出的每个状态都必须 ∈ 7 标签白名单
   （`docs/adr-management/STATUS-GLOSSARY.md`），否则说明正则造出了白名单外标签。
3. **文件集对账**：两侧的「非 impl-scope 扫描集」大小必须一致
   （防止某一侧悄悄多扫/漏扫；impl-scope 文档两侧口径**有意不同**，不在此列）。

用法：
    python3 tools/check_adr_status_parity.py            # 不一致 exit 1
    python3 tools/check_adr_status_parity.py --quiet    # 只打印一行结论

输出契约：无论通过与否都打印「对拍 N 份 / 不一致 M 项」—— 规模必须可见。
"""

from __future__ import annotations

import argparse
import importlib.util
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
ADR_DIR = ROOT / "docs" / "adr"

# 7 标签白名单（与 docs/adr-management/STATUS-GLOSSARY.md 一一对应）
WHITELIST = {
    "✅ Approved",
    "🟡 Partial",
    "❌ Not Implemented",
    "⛔ Superseded",
    "🔍 Proposed",
    "📋 Reserved",
    "📋 Audit",
}

# 已知且**有意**的解析分歧（空 = 当前无）。
# 登记格式：文件名 -> 理由（必须能在 ADR 正文里核对）。新增条目前先问：
# 「这是工具的判据错，还是 ADR 正文的状态字段确实自相矛盾？」——后者应先修正文。
KNOWN_DIVERGENCES: dict[str, str] = {}


def _load(name: str, path: pathlib.Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:  # pragma: no cover - 环境异常
        raise RuntimeError(f"无法加载 {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _is_impl_scope(name: str) -> bool:
    return "impl-scope" in name or name.endswith("-audit.md")


def _norm(status: str) -> str:
    return status.replace("*", "").strip()


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description="ADR 状态解析对拍守卫")
    parser.add_argument("--quiet", action="store_true", help="只打印一行结论")
    args = parser.parse_args(argv)

    if not ADR_DIR.is_dir():
        print(f"ERROR: {ADR_DIR} 不存在 —— 不是本仓根？", file=sys.stderr)
        return 2

    try:
        rel = _load("adr_relationships", ROOT / "tools" / "adr_relationships.py")
        dm = _load("doc_metrics", ROOT / "tools" / "doc_metrics.py")
    except Exception as exc:  # noqa: BLE001 - 任何加载失败都是环境问题
        print(f"ERROR: 加载工具失败: {exc}", file=sys.stderr)
        return 2

    compared = 0
    problems: list[str] = []

    for path in rel._candidate_paths(ADR_DIR):
        parsed = rel.parse_adr(path)
        if parsed is None:
            continue
        status = _norm(parsed["status"])
        if status not in WHITELIST:
            problems.append(f"{path.name}: 状态 {status!r} 不在 7 标签白名单")

        if _is_impl_scope(path.name):
            # 两侧扫描口径**有意不同**：doc_metrics 排除审计文档（它们不参与 ADR 状态计数）
            continue

        other = _norm(dm._first_status(path))
        compared += 1
        if status == other:
            continue
        reason = KNOWN_DIVERGENCES.get(path.name)
        if reason is None:
            problems.append(
                f"{path.name}: adr_relationships={status!r} 与 doc_metrics={other!r} 不一致"
            )

    # 文件集对账：doc_metrics 的 (main + plugin) 计数 vs 本脚本比对的份数
    expected = 0
    for sub in [ADR_DIR] + [ADR_DIR / s for s in rel.ADR_SUBDIRS]:
        if not sub.is_dir():
            continue
        for path in sub.glob("adr-*.md"):
            if dm._is_adr_file(path):
                expected += 1
    if expected != compared:
        problems.append(
            f"文件集不一致: doc_metrics 计数 {expected} 份，对拍只覆盖 {compared} 份"
            "（两侧扫描集应当相同；impl-scope 文档除外）"
        )

    if problems:
        if not args.quiet:
            for p in problems:
                print(f"✗ {p}")
        print(f"对拍 {compared} 份 / 不一致 {len(problems)} 项")
        return 1

    if not args.quiet:
        print(f"✓ {len(WHITELIST)} 标签白名单 · 逐文件状态对拍无分歧")
    print(f"对拍 {compared} 份 / 不一致 0 项")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
