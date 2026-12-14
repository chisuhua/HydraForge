#!/usr/bin/env python3
"""Agents 文档形态守卫（来源：ADR-0093 / AGENTS.md 治理第 1-3 期，2026-12-13）。

**为什么需要**：根 `AGENTS.md` 不在 `docs/GOVERNANCE.md` §一 的 5 层文档分层内，
且此前**没有任何守卫** ⇒ 任何「想留个记录」的写入都往这里堆。2026-12-13 实测：
2154 行里 **865 行（40%）是流水账**，「agent 每轮都要读的契约」只占 10%。

**范围（多文件）**：ADR-0093 D3 把内容路由到多个文件，若只守 AGENTS.md，被迁出的
`engineering-patterns.md` / `testing.md` 就会成为新的无守卫堆放场。
D3 的路由表共 **10 个落点**：
  ① 根 `AGENTS.md` ② `docs/architecture/engineering-patterns.md`
  ③ `docs/guides/testing.md` ④ `tests/AGENTS.md` ⑤–⑧ `src/**/AGENTS.md`（4 个）
  ⑨ `.rddf/audits/` ⑩ `.rddf/handoffs/`（D3 的「会话工作日志」落点，2026-12-13 纳入）。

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
7. **ADR-0093 D3 的两个会话记录落点**（`.rddf/audits/` + `.rddf/handoffs/`）：
   每个 `*.md` 都过判据 2/3（禁日期形态节 + 禁别名节），且**必须登记**在
   `TARGETS` 里（上限 = 登记时的行数，**逐文件**不一刀切）。
   ⚠️ 「必须登记」是刚需：`TARGETS` 是显式清单 ⇒ 只登记已知文件时，**新增文件
   完全不受任何约束**（连判据 2/3 都不跑）⇒ 那正是「无守卫堆放场」的成因。
   语义 = **增长的显式承认**（会话记录天然会长 ⇒ 上限不是「不许长」的内容限额）。

用法：
    python3 tools/check_agents_md_shape.py            # 违规 exit 1
    python3 tools/check_agents_md_shape.py --quiet    # 仅违规时输出
    python3 tools/check_agents_md_shape.py --path F   # 单独检查某文件（突变体探针用）

输出契约：无论通过与否都打印行数与上限 —— 规模（趋势）必须可见。
"""

from __future__ import annotations

import argparse
import collections
import os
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
    # ── ADR-0093 D3 的两个「会话工作日志」路由落点 ────────────────────────────
    # ⚠️ 这两个目录此前**完全无守卫** ⇒ D3 把「会话工作日志」路由过去之后，
    #    它们就是下一个无守卫堆放场（engineering-patterns.md 当初就是这样长成 609 行）。
    #    上限 = 登记时的实测行数（**逐文件**，不一刀切：形态各异，121 ~ 417 行都有）。
    #    语义 = **增长的显式承认**：会话记录天然会长 ⇒ 上限不是「不许长」的内容限额，
    #    而是「长了必须显式登记」的可见性开关（见 check() 里 LOG_DIRS 的未登记判据）。
    (".rddf/audits/2026-10-14-p0-proposals-dual-agent-review.md", 121),
    (".rddf/audits/2026-10-14-rddf-improvements-audit.md", 123),
    (".rddf/audits/2026-10-15-r13-4-confidential-redaction-real-llm-dual-agent-review.md", 146),
    (".rddf/audits/2026-10-15-rsi-anti-cheat-real-llm-dual-agent-review.md", 131),
    (".rddf/audits/2026-10-16-r13-4-env-vars-pre-impl-dual-agent-review.md", 294),
    (".rddf/audits/2026-11-27-pi-alignment-coverage.md", 178),
    (".rddf/audits/2026-11-27-rddf-status-review.md", 164),
    (".rddf/audits/2026-12-14-rddf-doctor-triage.md", 84),
    # 2026-12-14 第二轮：R1~R7 的处置记录（R1/R2 已修、R3/R4/R7 是可裁决的表）
    (".rddf/audits/2026-12-14-tooling-leftovers-and-roadmap-decisions.md", 201),
    (".rddf/handoffs/2026-11-30-pi-alignment-continuation.md", 311),
    (".rddf/handoffs/2026-12-01-pi-alignment-phase2-continuation.md", 319),
    (".rddf/handoffs/2026-12-02-pi-alignment-phase3-remaining.md", 417),
    (".rddf/handoffs/2026-12-03-pi-alignment-phase3-closure.md", 235),
    (".rddf/handoffs/2026-12-03-pi-alignment-phase3-completion.md", 263),
    (".rddf/handoffs/2026-12-03-pi-alignment-phase3-exit.md", 290),
    (".rddf/handoffs/2026-12-04-pi-alignment-phase4-start.md", 116),
    (".rddf/handoffs/2026-12-05-pi-alignment-phase4-1-mcp.md", 265),
    (".rddf/handoffs/2026-12-06-pi-alignment-next-units.md", 176),
    (".rddf/handoffs/2026-12-07-phase4-session-ux-trust-t1.md", 143),
    (".rddf/handoffs/2026-12-08-pi-alignment-remaining-tasks.md", 265),
    (".rddf/handoffs/2026-12-08-yolo-turn-loop-e2e.md", 224),
    (".rddf/handoffs/2026-12-12-remaining-tasks.md", 92),
    (".rddf/handoffs/2026-12-13-agents-md-governance-tail.md", 160),
    (".rddf/handoffs/2026-12-14-remaining-tooling-and-roadmap.md", 181),
    (".rddf/handoffs/2026-12-14-three-repo-alignment-debts.md", 218),
]

# ── 目录型落点（ADR-0093 D3）：每个 *.md 都要过形态判据，且必须登记 ──────────
# ⚠️ TARGETS 是**显式清单** ⇒ 只登记已知文件时，**新增文件会完全不受约束**
#    （判据 2/3 也不跑）⇒ 这正是「无守卫堆放场」的成因。
#    故这两个目录下的每个 *.md 都必须：
#      ① 过判据 2/3（禁日期形态节 + 禁别名节）；
#      ② 在 TARGETS 里登记（上限 = 登记时的行数）⇒ 增长必须显式承认。
LOG_DIRS: list[str] = [".rddf/audits", ".rddf/handoffs"]

# ── 硬顶（ADR-0093 D2 第二层）：cap 不得越过此值 ──────────────────────────────
# ⚠️ 没有这一层时，D2 的「任何时刻 ≤ 400 行」只是纸面承诺 —— TARGETS 是可编辑常量，
# 单改一个数字即可越过 400 而全绿（critic SHOULD_FIX）。
CEILINGS: dict[str, int] = {"AGENTS.md": 400}

# 余量超过此值 ⇒ 提示下调基线（防止「忘记下调」让 ratchet 静默放宽）
MAX_SLACK = 20

# `## <日期>` / `### <日期>` / `#### <日期>` = 会话工作日志指纹
DATE_SECTION_RE = re.compile(r"^#{2,4}\s+\d{4}-\d{2}-\d{2}\b")

# 改名绕过的流水账节（判据 2 只认日期，这条堵别名）
# ⚠️ **级别覆盖 `##`–`####`**（与 DATE_SECTION_RE 同口径）—— ADR-0093 §D6 点名的
#    「`###` 级标题不命中」这条缝在此堵上（原式 `^##\s+` 遇 `###` 因 `#` 非空白而不匹配）。
# ⚠️ 别名逐条来自 ADR-0093 §D6 点名的缺口 + 其同族词（大小写不敏感）：
#    `## Change History` / `## Journal` / `## Change Log`（§D6 点名）+
#    Changelog / Ship Log / Ship History / Journal + 中文 日志 / 流水账 / 变更记录 / 变更历史。
#    ⚠️ ADR-0093 §D6 已声明「**防复发非穷尽式** —— 别名表是有限枚举」⇒ 本表仍是
#    有限枚举，**新增别名须同步**（否则又是一个「改名即绕过」的洞）。
LOGBOOK_SECTION_RE = re.compile(
    r"^#{2,4}\s+.*("
    r"Changelog|Change ?Log|Change ?History|Ship ?Log|Ship ?History|Journal"
    r"|日志|流水账|变更记录|变更历史"
    r")",
    re.IGNORECASE,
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
    path: pathlib.Path,
    max_lines: int,
    *,
    is_agents: bool,
    check_slack: bool = True,
    label: str | None = None,
    kind: str = "contract",
) -> list[str]:
    # 用 splitlines() 而非 split("\n")：后者对以换行结尾的文件会多出一个空项，
    # 与 `wc -l` 的语义（数换行符）差 1 ⇒ 守卫会恒报超限 1 行。
    lines = path.read_text(encoding="utf-8").splitlines()
    name = label or path.name
    v: list[str] = []
    total = len(lines)

    # ① 行数 ratchet
    if total > max_lines:
        if kind == "log":
            v.append(
                f"{name}: 行数 {total} > 登记上限 {max_lines} —— 会话记录的增长必须"
                f"**显式承认**：要么把新增内容挪到提案 / commit message，要么更新本守卫"
                f"TARGETS 里该文件的上限"
            )
        else:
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
                f"{name}:{i}: 节 `{line.strip()[:60]}` 是流水账别名"
                f"（Changelog / Change Log / Change History / Ship Log / Ship History /"
                f" Journal / 日志 / 流水账 / 变更记录 / 变更历史）"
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


def _check_log_dirs(root: pathlib.Path, listed: set[str]) -> list[str]:
    """目录型落点的判据：每个 *.md 过形态判据（2/3）+ **必须登记**在 TARGETS 里。

    抽出成独立函数 ⇒ `--self-test` 能拿一棵临时夹具树直接验证它有判别力。
    """
    violations: list[str] = []
    for d in LOG_DIRS:
        dpath = root / d
        if not dpath.is_dir():
            violations.append(f"{d}: 目录不存在（ADR-0093 D3 的路由落点没了？）")
            continue
        for p in sorted(dpath.glob("*.md")):
            rel_p = p.relative_to(root).as_posix()
            if rel_p in listed:
                continue  # 已在 TARGETS 里（行数 ratchet + 形态判据都由 check() 的主循环跑过）
            violations += check_file(
                p,
                10**9,
                is_agents=False,
                check_slack=False,
                label=rel_p,
                kind="log",
            )
            violations.append(
                f"{rel_p}: 未在 TARGETS 登记 —— 会话记录的**上限必须显式登记**"
                f"（请加一行 TARGETS 条目，上限 = 当前行数 "
                f"{len(p.read_text(encoding='utf-8').splitlines())}）"
            )
    return violations


def check(root: pathlib.Path) -> list[str]:
    violations: list[str] = []
    listed = {rel for rel, _ in TARGETS}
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
        kind = "log" if rel.startswith(tuple(LOG_DIRS)) else "contract"
        violations += check_file(
            p, max_lines, is_agents=(rel == "AGENTS.md"), label=rel, kind=kind
        )

    # ⑦ 目录型落点：清单外的**新文件**也必须过形态判据，且必须登记
    #    （TARGETS 是显式清单 ⇒ 不登记就完全不受约束 ⇒ 无守卫堆放场的成因）
    violations += _check_log_dirs(root, listed)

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


def _scratch_root() -> str:
    """临时目录根（与 scripts/*.sh 的 `mktemp -d "${TMPDIR:-/tmp/opencode}/…"` 同口径）。"""
    root = os.environ.get("TMPDIR") or "/tmp/opencode"
    return root if os.path.isdir(root) else tempfile.gettempdir()


def _self_test() -> int:
    """判别力自检（5 用例 + 1 组突变体对照）—— 覆盖 ADR-0093 D3 会话记录落点的新判据。

    | 用例 | 断言 |
    |---|---|
    | T1 | 合规的会话记录文件 ⇒ 无违规 |
    | T2 | 追加别名节（`## Changelog` / `## Change History` / `## Journal` / `### Journal`）⇒ 报「流水账别名」 |
    | T3 | 追加日期形态节（`##` / `###` / `####` 三级）⇒ 报「会话工作日志的指纹」 |
    | T4 | **未登记**的新文件 ⇒ 报「未在 TARGETS 登记」（走 `check()` 全流程 ⇒ 接线一起覆盖） |
    | T5 | 突变体对照：把 LOG_DIRS 置空 ⇒ T4 变绿 ⇒ 证明 T4 有判别力（非恒绿断言） |
    """
    import shutil
    import tempfile

    tmp = pathlib.Path(tempfile.mkdtemp(prefix="agents-shape-selftest-", dir=_scratch_root()))
    failures: list[str] = []
    try:
        d = tmp / ".rddf" / "audits"
        d.mkdir(parents=True)
        f = d / "2026-12-14-selftest.md"
        f.write_text("# 夹具\n\n正文。\n", encoding="utf-8")
        listed = {".rddf/audits/2026-12-14-selftest.md"}

        # T1 基线：合规文件 ⇒ 无违规
        v = check_file(f, 3, is_agents=False, label="fixture", kind="log")
        if v:
            failures.append(f"T1 失败: 合规文件被报违规 {v}")
        else:
            print("✓ T1 合规的会话记录 ⇒ 无违规")

        # T2 别名节（ADR-0093 §D6 点名的三个缺口 + 同族词）
        for alias in ("## Changelog", "## Change History", "## Journal", "### Journal"):
            f.write_text(f"# 夹具\n\n正文。\n\n{alias}\n\n- x\n", encoding="utf-8")
            v = check_file(f, 3, is_agents=False, label="fixture", kind="log")
            if not any("流水账别名" in x for x in v):
                failures.append(f"T2 失败: `{alias}` 未被报为别名节（violations={v}）")
                break
        else:
            print("✓ T2 别名节（## Changelog / ## Change History / ## Journal / ### Journal）⇒ 报流水账别名")

        # T3 日期形态节（`##`–`####` 四级都要命中）
        for date_head in ("## 2026-12-13 x", "### 2026-12-13 x", "#### 2026-12-13 x"):
            f.write_text(f"# 夹具\n\n正文。\n\n{date_head}\n\n- x\n", encoding="utf-8")
            v = check_file(f, 3, is_agents=False, label="fixture", kind="log")
            if not any("会话工作日志的指纹" in x for x in v):
                failures.append(f"T3 失败: `{date_head}` 未被报为日期形态节（violations={v}）")
                break
        else:
            print("✓ T3 日期形态节（## / ### / #### 三级）⇒ 报日期形态节")

        # T4 未登记的新文件 ⇒ 必须报「未在 TARGETS 登记」
        #    ⚠️ 走 **check() 全流程**（不是只调 _check_log_dirs）⇒ 连「check() 有没有
        #    真的把目录判据接上」一起覆盖。临时树里没有仓库的那些 TARGETS 文件 ⇒
        #    会多出「文件不存在」噪音 ⇒ 只取与夹具文件有关的违规。
        def fixture_violations() -> list[str]:
            return [x for x in check(tmp) if "selftest" in x]

        v = fixture_violations()
        if not any("未在 TARGETS 登记" in x for x in v):
            failures.append(f"T4 失败: 未登记文件未被报（violations={v}）")
        else:
            print("✓ T4 未登记的新文件 ⇒ 报「未在 TARGETS 登记」（含 check() 接线）")

        # T5 突变体对照：LOG_DIRS 置空 ⇒ T4 变绿 ⇒ 证明 T4 有判别力
        global LOG_DIRS
        original = LOG_DIRS
        try:
            LOG_DIRS = []
            v_mut = fixture_violations()
        finally:
            LOG_DIRS = original
        if v_mut:
            failures.append(f"T5 失败: 突变体（LOG_DIRS 置空）仍报违规 ⇒ T4 无判别力（{v_mut}）")
        else:
            print("✓ T5 突变体对照: LOG_DIRS 置空 ⇒ T4 变绿（有判别力）")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    if failures:
        for msg in failures:
            print(f"✗ {msg}", file=sys.stderr)
        print(f"FAIL: {len(failures)} 项", file=sys.stderr)
        return 1
    print("OK: 形态守卫判别力自检通过（5 用例 + 1 组突变体对照）")
    return 0


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(add_help=True)
    parser.add_argument("--quiet", action="store_true", help="仅违规时输出")
    parser.add_argument(
        "--path", default=None, help="只检查该文件（突变体探针用；跳过跨文件判据）"
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="运行判别力自检（5 用例 + 1 组突变体对照）",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(__file__).resolve().parent.parent

    if args.self_test:
        return _self_test()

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
        kind = "log" if rel and rel.startswith(tuple(LOG_DIRS)) else "contract"
        violations = check_file(
            p,
            max_lines,
            is_agents=(p.name == "AGENTS.md"),
            check_slack=False,
            label=rel or p.name,
            kind=kind,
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
