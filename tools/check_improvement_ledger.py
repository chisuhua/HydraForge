#!/usr/bin/env python3
"""提案台账守卫：手写路线图表 ↔ 提案目录的机械校验（提案 `improvement-creation-ledger-wiring`）。

## 为什么需要

新建一份提案要动**三处**：提案文件的 `## Status:`、生成段（`gen-improvement-index.py`）、
手写路线图表。三处各有守卫，但**手写表此前零守卫** —— 于是会出现本仓实测过的形态：
提案已改 `⛔ CANCELLED`，手写表那一行仍写 `🔴 OPEN`（2026-12-13 `add-improve-format-conflict`
收尾时撞到，手工同步才补上）。

## 判据（三条）

1. **手写表的链接目标必须存在**（抓悬空链接 —— 提案被改名/删除后手写表没跟上）；
2. **手写表内不得重复**同一提案（同一提案两行 ⇒ 状态二义）；
3. **带 `<!-- ledger-required -->` 标记的提案必须出现在手写表**
   （新提案由 `tools/new-improvement.py` 写入该标记 ⇒ 「新建后漏登记」可机判）。

## 为什么用「标记」而不是「所有提案都必须在手写表」

手写表是**路线图视图**（Phase / Priority / 工作流状态 / 主题），不是全量索引
（全量在生成段）—— 实测 111 份提案只有 15 行在手写表，非终态 25 份里 20 份不在。
⇒ 「全量覆盖」判据会让守卫**从第一天起就红**，而那 20 份是历史选择、不是缺陷。
标记法只约束**新**提案，存量不追溯（同本仓 ratchet 惯例）。

用法：
    python3 tools/check_improvement_ledger.py
    python3 tools/check_improvement_ledger.py --list

退出码：0 = 合规；1 = 违规；2 = 结构不可解析（手写表或提案目录缺失）。
"""

from __future__ import annotations

import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMPL_DIR = os.path.join(ROOT, ".rddf", "improvements")
INDEX = os.path.join(ROOT, ".rddf", "improvement-suggestions.md")
BEGIN = "<!-- BEGIN GENERATED INDEX -->"
MANUAL_HEADING = "## 当前路线图工作流"

REQUIRED_MARK = "<!-- ledger-required -->"
ROW_RE = re.compile(r"^\|\s*\[([^\]]+)\]\(([^)]+)\)\s*\|")


def read_manual_rows(path: str) -> list[tuple[int, str, str]]:
    """返回 [(行号, 显示名, 链接目标)]，只取 `## 当前路线图工作流` 到生成段之间。"""
    lines = open(path, encoding="utf-8").read().splitlines()
    try:
        a = next(i for i, l in enumerate(lines) if l.startswith(MANUAL_HEADING))
    except StopIteration:
        raise SystemExit(f"ERROR: {path} 缺 `{MANUAL_HEADING}` 段")
    try:
        b = next(i for i, l in enumerate(lines) if BEGIN in l)
    except StopIteration:
        raise SystemExit(f"ERROR: {path} 缺 `{BEGIN}` 生成段标记")
    rows = []
    for i in range(a, b):
        m = ROW_RE.match(lines[i])
        if m:
            rows.append((i + 1, m.group(1), m.group(2)))
    return rows


def has_required_mark(name: str) -> bool:
    """提案是否**声明了** ledger-required 标记。

    ⚠️ 必须独占一行（`line.strip() == REQUIRED_MARK`），不能用子串包含：
    本提案自身在正文里**提到**这个标记（解释机制），子串匹配会把它当成声明
    ⇒ 立刻误报「含标记但未登记」（2026-12-13 实测）。同 docs_drift_audit 场景 4
    的「提到 ≠ 声明」教训。
    """
    path = os.path.join(IMPL_DIR, name + ".md")
    return any(l.strip() == REQUIRED_MARK
               for l in open(path, encoding="utf-8").read().splitlines())


def stem_of(target: str) -> str:
    return target[:-3] if target.endswith(".md") else target


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="打印手写表与标记提案清单后 exit 0")
    args = ap.parse_args(argv)

    if not os.path.isdir(IMPL_DIR):
        print(f"ERROR: {IMPL_DIR} 不存在 —— 不是本仓根？", file=sys.stderr)
        return 2
    if not os.path.isfile(INDEX):
        print(f"ERROR: {INDEX} 不存在", file=sys.stderr)
        return 2

    proposals = {os.path.splitext(os.path.basename(p))[0]
                 for p in glob.glob(os.path.join(IMPL_DIR, "*.md"))}
    rows = read_manual_rows(INDEX)
    marked = sorted(n for n in proposals if has_required_mark(n))

    if args.list:
        print(f"手写表 {len(rows)} 行 / 提案 {len(proposals)} 份 / 带标记 {len(marked)} 份")
        for ln, name, target in rows:
            print(f"  L{ln}: {name} -> {target}")
        if marked:
            print(f"  标记提案: {marked}")
        return 0

    violations: list[str] = []
    manual_stems = {stem_of(t) for _, _, t in rows}

    # ① 悬空链接
    for ln, _name, target in rows:
        if stem_of(target) not in proposals:
            violations.append(
                f"{INDEX}:{ln}: 手写表指向 `{target}`，但 `.rddf/improvements/"
                f"{stem_of(target)}.md` 不存在 —— 提案被改名/删除后手写表没跟上"
            )

    # ② 手写表内重复
    seen: dict[str, int] = {}
    for ln, _name, target in rows:
        s = stem_of(target)
        if s in seen:
            violations.append(
                f"{INDEX}:{ln}: 提案 `{s}` 在**手写表内重复**（首次出现于 L{seen[s]}）"
                f" —— 同一提案两行会让状态二义"
            )
        else:
            seen[s] = ln

    # ③ 带标记的提案必须在手写表
    for name in marked:
        if name not in manual_stems:
            violations.append(
                f".rddf/improvements/{name}.md: 含 `{REQUIRED_MARK}` 标记，但**未登记进手写表**"
                f" —— 用 tools/new-improvement.py 创建会同时登记；手工创建请补手写表一行"
            )

    scale = f"手写表 {len(rows)} 行 / 提案 {len(proposals)} 份 / 带标记 {len(marked)} 份"
    if violations:
        for v in violations:
            print(f"VIOLATION: {v}", file=sys.stderr)
        print(f"{scale} · 违规 {len(violations)} 项")
        return 1

    print(f"{scale} · 违规 0 项")
    print("OK: 手写表无悬空链接、无重复；带标记的提案均已登记")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
