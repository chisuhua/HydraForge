#!/usr/bin/env python3
"""AGENTS.md 形态守卫（来源：AGENTS.md 治理第 1 期，2026-12-13）。

**为什么需要**：根 `AGENTS.md` 不在 `docs/GOVERNANCE.md` §一 的 5 层文档分层内，
且此前**没有任何守卫** ⇒ 任何「想留个记录」的写入都往这里堆。2026-12-13 实测：
2154 行里 **865 行（40%）是流水账**（ship 记录 + 会话工作日志），而真正的
「agent 运行时契约」只占 10%。第 1 期把这些退役后，本守卫负责**防复发**。

判据（三条，只查形态，不评判内容品质）：

1. **行数 ≤ `MAX_LINES`** —— ratchet，**只减不增**。
   ⚠️ 刻意**不**写成「行数 ≤ 目标值」：目标是分期的终点，中途必然超标
   ⇒ 守卫会从第一天起就红，失去判别力。ratchet 抓的是「又往这里堆」这个**动作**。
   每期迁移完成后**下调此常量**（第 1 期 2154 → 1303；第 2 期迁 ENGINEERING
   PATTERNS 后 → ~690；第 3 期迁操作手册后 → ~330）。

2. **禁止 `## <日期>` 形态的顶级节** —— 那是「会话工作日志」的指纹。
   历史现场：8 个 `## 2026-10-14 … (ses_ec7b0fe3…)` 节（237 行）混进 AGENTS.md。
   ship 记录的正确落点是 commit `[Reverse Indicator]` / `openspec/changes/archive/` /
   提案 `## Status:` 三处（见 `docs/archive/AGENTS-md-worklog-2026.md` 的说明）。

3. **`## Recent Changes` 若存在，其下列表条目 ≤ `MAX_RECENT_ENTRIES`**。
   该段已于第 1 期退役为「指针」；若将来有人重新往里追加 ship 记录，本条会红。

用法：
    python3 tools/check_agents_md_shape.py            # 违规 exit 1
    python3 tools/check_agents_md_shape.py --quiet    # 仅违规时输出

输出契约：无论通过与否都打印当前行数与上限 —— 规模（趋势）必须可见，
否则「迁移有没有真的瘦下来」只能靠翻 git 历史。
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys

# ── ratchet 基线：每期迁移完成后下调 ──────────────────────────────────────────
# 2026-12-13 第 1 期（流水账退役）：2154 -> 1303
# 2026-12-13 第 2 期（ENGINEERING PATTERNS 609 行迁入 docs/architecture/
#                     engineering-patterns.md）：1303 -> 721
MAX_LINES = 721

# `## Recent Changes` 下的列表条目上限（该段已退役为指针，正常应为 0）
MAX_RECENT_ENTRIES = 5

# `## <日期> ...` 形态的顶级节 = 会话工作日志指纹
DATE_SECTION_RE = re.compile(r"^##\s+\d{4}-\d{2}-\d{2}\b")

RECENT_HEADING_RE = re.compile(r"^##\s+Recent Changes\b")


def check(path: pathlib.Path) -> list[str]:
    # 用 splitlines() 而非 split("\n")：后者对以换行结尾的文件会多出一个空项，
    # 与 `wc -l` 的语义（数换行符）差 1 ⇒ 守卫会恒报超限 1 行。
    lines = path.read_text(encoding="utf-8").splitlines()
    violations: list[str] = []

    # ① 行数 ratchet
    total = len(lines)
    if total > MAX_LINES:
        violations.append(
            f"行数 {total} > 上限 {MAX_LINES}（ratchet 只减不增）："
            f"AGENTS.md 是 agent 运行时契约，不是流水账。"
            f"ship 记录写进 commit [Reverse Indicator] / openspec archive / 提案 ## Status:；"
            f"会话工作日志不要进本文件。"
        )

    # ② 日期形态的顶级节
    for i, line in enumerate(lines, 1):
        if DATE_SECTION_RE.match(line):
            violations.append(
                f"{path.name}:{i}: 顶级节 `{line.strip()[:60]}` 是会话工作日志的指纹；"
                f"条目内容应落在提案 / audit / commit message 里"
            )

    # ③ Recent Changes 条目数
    start = next((i for i, l in enumerate(lines) if RECENT_HEADING_RE.match(l)), None)
    if start is not None:
        entries = 0
        for line in lines[start + 1 :]:
            if line.startswith("## "):
                break
            if line.lstrip().startswith(("- ", "* ")):
                entries += 1
        if entries > MAX_RECENT_ENTRIES:
            violations.append(
                f"`## Recent Changes` 下有 {entries} 条列表条目 > 上限 {MAX_RECENT_ENTRIES}"
                f"（该段已于治理第 1 期退役为指针，见 docs/archive/AGENTS-md-worklog-2026.md）"
            )

    return violations


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(add_help=True)
    parser.add_argument("--quiet", action="store_true", help="仅违规时输出")
    parser.add_argument(
        "--path",
        default=None,
        help="要检查的文件（默认 <本仓根>/AGENTS.md；主要供突变体探针使用）",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(__file__).resolve().parent.parent
    path = pathlib.Path(args.path) if args.path else (root / "AGENTS.md")
    if not path.is_file():
        print(f"ERROR: {path} 不存在 —— 不是本仓根？", file=sys.stderr)
        return 2

    violations = check(path)
    total = len(path.read_text(encoding="utf-8").splitlines())

    if violations:
        for v in violations:
            print(f"VIOLATION: {v}", file=sys.stderr)
        print(f"AGENTS.md: {total} 行 / 上限 {MAX_LINES} · 违规 {len(violations)} 项")
        return 1

    if not args.quiet:
        head = MAX_LINES - total
        print(f"AGENTS.md: {total} 行 / 上限 {MAX_LINES}（余量 {head} 行）· 违规 0 项")
        print("OK: 形态合规（无日期形态会话日志节；Recent Changes 未重新堆积）")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
