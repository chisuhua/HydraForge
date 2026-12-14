#!/usr/bin/env python3
"""提案台账守卫：手写路线图表 ↔ 提案目录的机械校验（提案 `improvement-creation-ledger-wiring`）。

## 为什么需要

新建一份提案要动**三处**：提案文件的 `## Status:`、生成段（`gen-improvement-index.py`）、
手写路线图表。三处各有守卫，但**手写表此前零守卫** —— 于是会出现本仓实测过的形态：
提案已改 `⛔ CANCELLED`，手写表那一行仍写 `🔴 OPEN`（2026-12-13 `add-improve-format-conflict`
收尾时撞到，手工同步才补上）。

## 判据（五条）

1. **手写表的链接目标必须存在**（抓悬空链接 —— 提案被改名/删除后手写表没跟上）；
2. **手写表内不得重复**同一提案（同一提案两行 ⇒ 状态二义）；
3. **带 `<!-- ledger-required -->` 标记的提案必须出现在手写表**
   （新提案由 `tools/new-improvement.py` 写入该标记 ⇒ 「新建后漏登记」可机判）；
4. **索引文件里每个 `.md` 链接都必须能解析到真实文件**（相对索引文件所在目录）。
   ⚠️ 判据 1 只比对**文件名 stem** ⇒ 链接**路径写错**照样放行：实测 2026-12-14
   生成段的 126 处链接写成 `[name](name.md)`，从 `.rddf/` 解析到 `.rddf/<name>.md`
   （不存在，真实位置是 `.rddf/improvements/<name>.md`）⇒ 全断而守卫全绿。
   判据 4 按 markdown 相对链接语义解析 ⇒ 路径写错即红（覆盖手写表 + 生成段两处）。
5. **手写表的 Status 单元必须与提案 `## Status:` 同词**（同一份 `rddf_status` 词表）。
   历史现场：2026-12-14 实测 15 行里 **10 行标 `🔴 open` / `🟡 draft`，而提案早已 SHIPPED**、
   5 行标 open/draft 实为 PARTIAL —— 两份视图分叉了两个月没被任何守卫发现（判据 1/2/3/4
   都不看 Status 列）。词表解析与 `check_rddf_status.py` **共用同一模块**（`tools/rddf_status.py`）
   ⇒ 不允许出现第二套判据。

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

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rddf_status import parse_status, parse_status_token  # noqa: E402  单一词表真源

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMPL_DIR = os.path.join(ROOT, ".rddf", "improvements")
INDEX = os.path.join(ROOT, ".rddf", "improvement-suggestions.md")
BEGIN = "<!-- BEGIN GENERATED INDEX -->"
MANUAL_HEADING = "## 当前路线图工作流"

REQUIRED_MARK = "<!-- ledger-required -->"
ROW_RE = re.compile(r"^\|\s*\[([^\]]+)\]\(([^)]+)\)\s*\|")
# 索引文件里的 markdown 链接（只看 .md 目标；http(s)/锚点不解析）
LINK_RE = re.compile(r"\[[^\]]*\]\(([^)\s]+\.md)\)")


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


def read_manual_status(path: str) -> list[tuple[int, str, str]]:
    """返回 [(行号, 提案 stem, Status 单元原文)]，只取手写表段（与 read_manual_rows 同界）。"""
    lines = open(path, encoding="utf-8").read().splitlines()
    a = next(i for i, l in enumerate(lines) if l.startswith(MANUAL_HEADING))
    b = next(i for i, l in enumerate(lines) if BEGIN in l)
    out: list[tuple[int, str, str]] = []
    for i in range(a, b):
        m = ROW_RE.match(lines[i])
        if not m:
            continue
        cells = [c.strip() for c in lines[i].strip().strip("|").split("|")]
        if len(cells) < 4:
            continue
        out.append((i + 1, stem_of(m.group(2)), cells[3]))
    return out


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
    """取链接目标的**文件名 stem**（不含目录、不含 .md）。

    ⚠️ 必须用 basename：链接带目录前缀（`improvements/<name>.md`）是**正确形态**，
    只按整串截 .md 会得到 `improvements/<name>` ⇒ 与提案 stem 对不上（2026-12-14）。
    """
    base = os.path.basename(target)
    return base[:-3] if base.endswith(".md") else base


def check_link_paths(index_path: str, text: str) -> list[str]:
    """判据 4：索引文件里每个 `.md` 链接都必须解析到真实文件。

    按 markdown 相对链接语义：相对**索引文件所在目录**解析。
    """
    violations: list[str] = []
    base = os.path.dirname(os.path.abspath(index_path))
    for ln, line in enumerate(text.splitlines(), 1):
        for m in LINK_RE.finditer(line):
            target = m.group(1)
            resolved = os.path.normpath(os.path.join(base, target))
            if not os.path.isfile(resolved):
                violations.append(
                    f"{index_path}:{ln}: 链接 `{target}` 解析到 `{resolved}` —— "
                    f"该文件不存在（链接必须相对索引文件所在目录 `.rddf/`）"
                )
    return violations


def check_manual_status(index_path: str, impl_dir: str,
                         proposals: set[str]) -> list[str]:
    """判据 5：手写表 Status 单元 ↔ 提案 `## Status:` 同词（词表单一真源）。"""
    violations: list[str] = []
    for ln, stem, cell in read_manual_status(index_path):
        if stem not in proposals:
            continue  # 悬空链接已由判据 1 报过，不重复计
        parsed = parse_status(open(os.path.join(impl_dir, stem + ".md"),
                                   encoding="utf-8").read())
        if parsed is None:
            continue  # `## Status:` 行数 != 1 由 gen-improvement-index --check 负责
        proposal_word = parsed[0]
        manual_word = parse_status_token(cell)
        if not manual_word:
            violations.append(
                f"{index_path}:{ln}: 手写表 Status 单元 `{cell}` 无法解析成词表里的词"
                f"（改用 SHIPPED / PARTIAL / OPEN / BLOCKED / GATED / SUPERSEDED /"
                f" CANCELLED / FUTURE-TRACKER 之一）"
            )
        elif proposal_word and manual_word != proposal_word:
            violations.append(
                f"{index_path}:{ln}: 手写表 Status `{manual_word}` ≠ 提案 "
                f"`{stem}.md` 的 `## Status:` `{proposal_word}`"
                f" —— 两份视图分叉（以提案为准，改手写表这一格）"
            )
    return violations


def _self_test() -> int:
    """判别力自检（7 用例 + 2 组突变体对照）—— 覆盖判据 4（链接路径）与判据 5（Status 同词）。

    | 用例 | 断言 |
    |---|---|
    | T1 | 规范链接 `improvements/foo.md`（文件存在）⇒ 无违规 |
    | T2 | **旧形态**链接 `foo.md`（文件在 `improvements/` 下）⇒ 违规（断链被抓住） |
    | T3 | 指向完全不存在文件的链接 ⇒ 违规 |
    | T4 | 突变体对照：关掉判据 4 ⇒ T2/T3 变绿 ⇒ 证明判据 4 有判别力 |
    """
    import shutil
    import tempfile

    scratch = os.environ.get("TMPDIR") or "/tmp/opencode"
    if not os.path.isdir(scratch):
        scratch = tempfile.gettempdir()
    tmp = tempfile.mkdtemp(prefix="improvement-ledger-selftest-", dir=scratch)
    failures: list[str] = []
    try:
        idx_dir = os.path.join(tmp, ".rddf")
        impl_dir = os.path.join(idx_dir, "improvements")
        os.makedirs(impl_dir)
        with open(os.path.join(impl_dir, "foo.md"), "w", encoding="utf-8") as f:
            f.write("# foo\n")
        index_path = os.path.join(idx_dir, "improvement-suggestions.md")

        def write_index(link: str) -> str:
            text = (
                "# Improvement Suggestions\n\n"
                "## 当前路线图工作流\n\n"
                f"| [foo]({link}) | 0 | P2 | 🔴 open | t |\n\n"
                "<!-- BEGIN GENERATED INDEX -->\n"
                f"| [foo]({link}) | ✅ SHIPPED | P2 | phase-x | t |\n"
                "<!-- END GENERATED INDEX -->\n"
            )
            with open(index_path, "w", encoding="utf-8") as f:
                f.write(text)
            return text

        # T1 规范链接 ⇒ 无违规
        v = check_link_paths(index_path, write_index("improvements/foo.md"))
        if v:
            failures.append(f"T1 失败: 规范链接被报违规 {v}")
        else:
            print("✓ T1 规范链接 `improvements/foo.md` ⇒ 无违规")

        # T2 旧形态链接（断链）⇒ 必须报
        v = check_link_paths(index_path, write_index("foo.md"))
        if not v:
            failures.append("T2 失败: 旧形态链接 `foo.md` 未被报（断链放行）")
        else:
            print("✓ T2 旧形态链接 `foo.md` ⇒ 报断链")

        # T3 指向不存在的文件 ⇒ 必须报
        v = check_link_paths(index_path, write_index("improvements/nope.md"))
        if not v:
            failures.append("T3 失败: 指向不存在文件的链接未被报")
        else:
            print("✓ T3 指向不存在文件的链接 ⇒ 报断链")

        # T4 突变体对照：判据 4 失效 ⇒ T2/T3 变绿
        original = globals()["check_link_paths"]
        try:
            globals()["check_link_paths"] = lambda *_a, **_k: []
            v_mut = check_link_paths(index_path, write_index("foo.md"))
        finally:
            globals()["check_link_paths"] = original
        if v_mut:
            failures.append(f"T4 失败: 突变体（判据 4 失效）仍报违规 ⇒ T2/T3 无判别力（{v_mut}）")
        else:
            print("✓ T4 突变体对照: 判据 4 失效 ⇒ T2/T3 变绿（有判别力）")

        # ── 判据 5（Status 同词）：T5 一致 ⇒ 绿；T6 分叉 ⇒ 红；T7 无法解析 ⇒ 红；T8 突变体
        def write_status_index(manual_cell: str, proposal_status: str) -> None:
            with open(os.path.join(impl_dir, "foo.md"), "w", encoding="utf-8") as f:
                f.write(f"# foo\n\n## Status: {proposal_status}\n")
            text = (
                "# Improvement Suggestions\n\n"
                "## 当前路线图工作流\n\n"
                f"| [foo](improvements/foo.md) | 0 | P2 | {manual_cell} | t |\n\n"
                "<!-- BEGIN GENERATED INDEX -->\n"
                "<!-- END GENERATED INDEX -->\n"
            )
            with open(index_path, "w", encoding="utf-8") as f:
                f.write(text)

        write_status_index("✅ SHIPPED", "✅ SHIPPED（2026-12-09）")
        v = check_manual_status(index_path, impl_dir, {"foo"})
        if v:
            failures.append(f"T5 失败: 手写表与提案 Status 同词却被报违规 {v}")
        else:
            print("✓ T5 手写表 `✅ SHIPPED` = 提案 `## Status: ✅ SHIPPED（…）` ⇒ 无违规")

        write_status_index("🔴 open", "✅ SHIPPED（2026-12-09）")
        v = check_manual_status(index_path, impl_dir, {"foo"})
        if not v:
            failures.append("T6 失败: 手写表 `🔴 open` vs 提案 `SHIPPED` 的分叉未被报")
        else:
            print("✓ T6 手写表 `🔴 open` vs 提案 `SHIPPED` ⇒ 报分叉")

        write_status_index("(note)", "✅ SHIPPED")
        v = check_manual_status(index_path, impl_dir, {"foo"})
        if not v:
            failures.append("T7 失败: 手写表 Status 单元无法解析时未被报")
        else:
            print("✓ T7 手写表 Status 单元 `(note)` 无法解析 ⇒ 报违规")

        original5 = globals()["check_manual_status"]
        try:
            globals()["check_manual_status"] = lambda *_a, **_k: []
            v_mut5 = check_manual_status(index_path, impl_dir, {"foo"})
        finally:
            globals()["check_manual_status"] = original5
        if v_mut5:
            failures.append(f"T8 失败: 突变体（判据 5 失效）仍报违规 ⇒ T6/T7 无判别力（{v_mut5}）")
        else:
            print("✓ T8 突变体对照: 判据 5 失效 ⇒ T6/T7 变绿（有判别力）")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    if failures:
        for msg in failures:
            print(f"✗ {msg}", file=sys.stderr)
        print(f"FAIL: {len(failures)} 项", file=sys.stderr)
        return 1
    print("OK: 提案台账守卫判别力自检通过（7 用例 + 2 组突变体对照）")
    return 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="打印手写表与标记提案清单后 exit 0")
    ap.add_argument("--self-test", action="store_true",
                    help="运行判别力自检（3 用例 + 1 组突变体对照）")
    args = ap.parse_args(argv)

    if args.self_test:
        return _self_test()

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

    # ④ 链接路径必须能解析到真实文件（覆盖手写表 + 生成段两处）
    violations += check_link_paths(INDEX, open(INDEX, encoding="utf-8").read())

    # ⑤ 手写表 Status 单元必须与提案 `## Status:` 同词（同一份词表）
    violations += check_manual_status(INDEX, IMPL_DIR, proposals)

    scale = f"手写表 {len(rows)} 行 / 提案 {len(proposals)} 份 / 带标记 {len(marked)} 份"
    if violations:
        for v in violations:
            print(f"VIOLATION: {v}", file=sys.stderr)
        print(f"{scale} · 违规 {len(violations)} 项")
        return 1

    print(f"{scale} · 违规 0 项")
    print("OK: 手写表无悬空链接、无重复、Status 与提案同词；带标记的提案均已登记")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
