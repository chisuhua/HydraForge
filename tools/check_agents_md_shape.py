#!/usr/bin/env python3
"""Agents 文档形态守卫（来源：ADR-0093 / AGENTS.md 治理第 1-3 期，2026-12-13）。

**为什么需要**：根 `AGENTS.md` 不在 `docs/GOVERNANCE.md` §一 的 5 层文档分层内，
且此前**没有任何守卫** ⇒ 任何「想留个记录」的写入都往这里堆。2026-12-13 实测：
2154 行里 **865 行（40%）是流水账**，「agent 每轮都要读的契约」只占 10%。

**范围（多文件）**：ADR-0093 D3 把内容路由到多个文件，若只守 AGENTS.md，被迁出的
`engineering-patterns.md` / `testing.md` 就会成为新的无守卫堆放场。

判据：

1. **行数 ≤ 上限**（ratchet，只减不增）。⚠️ 刻意**不**用「行数 ≤ 目标值」：目标值是
   分期终点，中途必然超标 ⇒ 守卫从第一天起就红。ratchet 抓的是「又往这里堆」这个动作。
   每期迁移完成后**下调** `TARGETS` 里的上限。
2. **禁止 `##`–`####` 级 `<日期>` 形态的节** —— 会话工作日志的指纹。
   历史现场：8 个 `## 2026-10-14 …` 节（237 行）混进 AGENTS.md。
3. **禁止改名的流水账节**：`## Changelog` / `## Ship Log` / `## 日志` / `## 流水账` 等
   —— 判据 2 只认日期，改名即绕过（oracle R2.c）。
4. **`## Recent Changes` 条目数 = 0**（该段已退役为指针）。条目统计同时认
   `- ` / `* ` / `1. ` / 表格行 —— 只数 `- ` 是可绕过的（oracle R2.a/b）。
5. **模式索引表构成判据**（AGENTS.md 专有）：索引表编号集合必须 == `{1..12, 15, 16}`，
   且与 `engineering-patterns.md` 的 `#### N.` 集合**相等**。索引表是 268 处
   「模式 #N」出向引用的唯一锚点，此前**无守卫** ⇒ 「删 100 行契约 + 加 100 行流水账」
   总量不变但构成已坏（oracle R2.d）。
6. **余量提示（MAX_SLACK）**：行数比上限低超过 `MAX_SLACK` ⇒ exit 1 并提示下调基线。
   否则「忘记下调」会让 ratchet 变成「允许回升到旧值」的口子（oracle：未完成项 2 机判化）。

用法：
    python3 tools/check_agents_md_shape.py            # 违规 exit 1
    python3 tools/check_agents_md_shape.py --quiet    # 仅违规时输出
    python3 tools/check_agents_md_shape.py --path F   # 单独检查某文件（突变体探针用）

输出契约：无论通过与否都打印行数与上限 —— 规模（趋势）必须可见。
"""

from __future__ import annotations

import argparse
import collections
import pathlib
import re
import sys

# ── ratchet 基线：每期迁移完成后下调 ──────────────────────────────────────────
# (相对路径, 行数上限)
TARGETS: list[tuple[str, int]] = [
    # 2026-12-13 第 1 期（流水账退役）：2154 -> 1303
    # 2026-12-13 第 2 期（ENGINEERING PATTERNS 迁入 engineering-patterns.md）：1303 -> 721
    # 2026-12-13 第 3 期（操作手册迁入 docs/guides/testing.md）：721 -> 371
    # 2026-12-13（ADR-0093 缺项 B：删 §Recent Changes 退役段 12 行 -> 3 行紧凑指针）：371 -> 363
    # 2026-12-13 提案 ledger-wiring：新增「新建提案」入口指针 1 行（合法内容增长，
    # CEILINGS 硬顶 400 未动；登记见 .rddf/reviews/adr-0093.md §5）
    ("AGENTS.md", 364),
    # ADR-0093 D3 的三个路由落点，各给上限（= 迁入时的实测值，只减不增）
    ("docs/architecture/engineering-patterns.md", 765),
    ("docs/guides/testing.md", 379),
    ("tests/AGENTS.md", 286),
    # D3 把「模块/测试目录专属陷阱」路由到各目录 AGENTS.md ⇒ 它们同样会被往里堆内容
    # （critic SHOULD_FIX：D3 路由表的落点若无守卫，会成新的无守卫堆放场）
    ("src/common/llm/AGENTS.md", 65),
    ("src/common/tools/AGENTS.md", 17),
    ("src/modules/executor/AGENTS.md", 30),
    ("src/modules/scheduler/AGENTS.md", 23),
]

# ── 硬顶（ADR-0093 D2 第二层）：cap 不得越过此值 ──────────────────────────────
# ⚠️ 没有这一层时，D2 的「任何时刻 ≤ 400 行」只是纸面承诺 —— TARGETS 是可编辑常量，
# 单改一个数字即可越过 400 而全绿（critic SHOULD_FIX）。
CEILINGS: dict[str, int] = {"AGENTS.md": 400}

# 余量超过此值 ⇒ 提示下调基线（防止「忘记下调」让 ratchet 静默放宽）
MAX_SLACK = 20

# `## <日期>` / `### <日期>` / `#### <日期>` = 会话工作日志指纹
DATE_SECTION_RE = re.compile(r"^#{2,4}\s+\d{4}-\d{2}-\d{2}\b")

# 改名绕过的流水账节（判据 2 只认日期，这条堵别名）
LOGBOOK_SECTION_RE = re.compile(
    r"^##\s+.*(Changelog|Ship ?Log|Ship ?History|日志|流水账|变更记录)", re.IGNORECASE
)

# ⚠️ 不区分大小写 + 别名：`## recent changes` 原会同时逃过 RECENT_HEADING_RE（大小写敏感）
# 与 LOGBOOK_SECTION_RE（不含 Recent Changes）⇒ 整段流水账不触发任何判据（critic BLOCKER 4a）。
RECENT_HEADING_RE = re.compile(
    r"^##\s+(Recent ?Changes|Change ?Log|Changelog|变更记录)\b", re.IGNORECASE
)

# AGENTS.md 的模式索引表编号集合（ADR-0093：`#5` 重复两次、`#13`/`#14` 空缺，均逐字保留）
EXPECTED_PATTERN_IDS = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 15, 16}

def _pattern_index_ids(lines: list[str]) -> collections.Counter:
    """从 `## ENGINEERING PATTERNS` 段内的索引表提取编号**多重集**。

    ⚠️ 用 Counter 而非 set：`#5` 在决策层与治理层各出现一次（既有编号形态），
    set 比较无法发现「删掉其中一份」（critic SHOULD_FIX）。
    """
    try:
        a = next(i for i, l in enumerate(lines) if l.startswith("## ENGINEERING PATTERNS"))
    except StopIteration:
        return set()
    b = next((i for i, l in enumerate(lines[a + 1 :], a + 1) if l.startswith("## ")), len(lines))
    ids: collections.Counter = collections.Counter()
    for line in lines[a:b]:
        m = re.match(r"^\|\s*(\d+)\s*\|", line)
        if m:
            ids[int(m.group(1))] += 1
    return ids


def _pattern_body_ids(text: str) -> collections.Counter:
    """从工程模式库正文提取 `#### N.` 编号**多重集**（同 `_pattern_index_ids` 的理由）。"""
    return collections.Counter(
        int(m.group(1)) for m in re.finditer(r"^#### (\d+)\.", text, re.MULTILINE)
    )


def check_file(
    path: pathlib.Path, max_lines: int, *, is_agents: bool, check_slack: bool = True
) -> list[str]:
    # 用 splitlines() 而非 split("\n")：后者对以换行结尾的文件会多出一个空项，
    # 与 `wc -l` 的语义（数换行符）差 1 ⇒ 守卫会恒报超限 1 行。
    lines = path.read_text(encoding="utf-8").splitlines()
    name = path.name
    v: list[str] = []
    total = len(lines)

    # ① 行数 ratchet
    if total > max_lines:
        v.append(
            f"{name}: 行数 {total} > 上限 {max_lines}（ratchet 只减不增）—— "
            f"是 agent 运行时契约，不是流水账。ship 记录写进 commit [Reverse Indicator] / "
            f"openspec archive / 提案 ## Status:；会话日志不要进本文件。"
        )
    # ⑥ 余量过大 ⇒ 基线该下调了
    #    与「形态」判据解耦：这是对 TARGETS 维护的建议，突变体探针（上限=HUGE）须跳过。
    elif check_slack and max_lines - total > MAX_SLACK:
        v.append(
            f"{name}: 行数 {total} 比上限 {max_lines} 低 {max_lines - total} 行"
            f"（> MAX_SLACK={MAX_SLACK}）⇒ 请把 TARGETS 里的上限下调到 {total}，"
            f"否则 ratchet 实际允许回升到 {max_lines}。"
        )

    # ②③ 日期形态 / 改名绕过的日志节
    for i, line in enumerate(lines, 1):
        if DATE_SECTION_RE.match(line):
            v.append(
                f"{name}:{i}: 节 `{line.strip()[:60]}` 是会话工作日志的指纹；"
                f"条目内容应落在提案 / audit / commit message 里"
            )
        elif LOGBOOK_SECTION_RE.match(line):
            v.append(
                f"{name}:{i}: 节 `{line.strip()[:60]}` 是流水账别名（Changelog / Ship Log / 日志…）"
                f"—— 判据 2 只认日期，别名同样禁止"
            )

    if is_agents:
        # ④ 退役段必须是**纯指针**：只允许 blockquote（> …）与空行。
        #    ⚠️ 原实现只数 `- `/`* `/有序/表格 ⇒ **裸段落不计**（critic BLOCKER 4b），
        #    而 ADR D6 自己就把该条列为待闭缝隙 ⇒ 现改为「非指针内容行数必须为 0」。
        start = next((i for i, l in enumerate(lines) if RECENT_HEADING_RE.match(l)), None)
        if start is not None:
            bad = 0
            for line in lines[start + 1 :]:
                if line.startswith("## "):
                    break
                st = line.strip()
                if not st or st.startswith(">"):
                    continue
                bad += 1
            if bad > 0:
                v.append(
                    f"{name}: `{lines[start].strip()[:44]}` 段内有 {bad} 行**非指针内容**"
                    f"（列表/表格/裸段落都算；要求 0）—— 该段已于治理第 1 期退役为指针，"
                    f"见 docs/archive/AGENTS-md-worklog-2026.md"
                )

        # ⑤ 模式索引表构成判据
        idx_ids = _pattern_index_ids(lines)
        if set(idx_ids) != EXPECTED_PATTERN_IDS:
            v.append(
                f"{name}: 模式索引表编号集合 {sorted(set(idx_ids))} ≠ 期望 "
                f"{sorted(EXPECTED_PATTERN_IDS)} —— 索引表是 268 处「模式 #N」出向引用的"
                f"唯一锚点，不得增删条目（新增模式须同步本守卫的 EXPECTED_PATTERN_IDS）"
            )

    return v


def check(root: pathlib.Path) -> list[str]:
    violations: list[str] = []
    for rel, max_lines in TARGETS:
        p = root / rel
        if not p.is_file():
            violations.append(f"{rel}: 文件不存在（TARGETS 里的路径过期？）")
            continue
        ceiling = CEILINGS.get(rel)
        if ceiling is not None and max_lines > ceiling:
            violations.append(
                f"{rel}: TARGETS 上限 {max_lines} > 硬顶 {ceiling}（ADR-0093 D2 第二层）—— "
                f"硬顶不随迁移订正，越过它即等于单方面放宽了本 ADR 的决策值"
            )
        violations += check_file(p, max_lines, is_agents=(rel == "AGENTS.md"))

    # ⑤ 续：索引表 ↔ 工程模式库正文 双向一致
    agents = root / "AGENTS.md"
    body = root / "docs/architecture/engineering-patterns.md"
    if agents.is_file() and body.is_file():
        idx = _pattern_index_ids(agents.read_text(encoding="utf-8").splitlines())
        ids = _pattern_body_ids(body.read_text(encoding="utf-8"))
        if set(idx) != set(ids) or idx != ids:
            violations.append(
                f"索引表 {sorted(idx.elements())} ≠ engineering-patterns.md 的 `#### N.` "
                f"{sorted(ids.elements())} —— "
                f"两者是同一模式集的锚点与正文，必须一致（防「删契约换行数」）"
            )
    return violations


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(add_help=True)
    parser.add_argument("--quiet", action="store_true", help="仅违规时输出")
    parser.add_argument(
        "--path", default=None, help="只检查该文件（突变体探针用；跳过跨文件判据）"
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(__file__).resolve().parent.parent

    if args.path:
        p = pathlib.Path(args.path)
        if not p.is_file():
            print(f"ERROR: {p} 不存在", file=sys.stderr)
            return 2
        rel = None
        try:
            rel = p.resolve().relative_to(root.resolve()).as_posix()
        except ValueError:
            pass
        max_lines = dict(TARGETS).get(rel or "", 10**9)
        # ⚠️ 必须 check_slack=False：--path 是突变体探针入口，上限可能是 10**9
        # （文件不在 TARGETS 内）⇒ slack 判据必然触发，会淹没目标规则（critic BLOCKER 5）。
        violations = check_file(
            p, max_lines, is_agents=(p.name == "AGENTS.md"), check_slack=False
        )
        print(f"{p.name}: {len(p.read_text(encoding='utf-8').splitlines())} 行 / 上限 {max_lines}")
        for x in violations:
            print(f"VIOLATION: {x}", file=sys.stderr)
        print(f"违规 {len(violations)} 项")
        return 1 if violations else 0

    violations = check(root)
    if violations:
        for x in violations:
            print(f"VIOLATION: {x}", file=sys.stderr)
        print(f"违规 {len(violations)} 项")
        return 1

    if not args.quiet:
        for rel, max_lines in TARGETS:
            total = len((root / rel).read_text(encoding="utf-8").splitlines())
            print(f"  {rel}: {total} 行 / 上限 {max_lines}")
        print("OK: 形态合规（无日期/别名形态日志节；索引表与正文一致；Recent Changes 未堆积）")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
