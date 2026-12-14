#!/usr/bin/env python3
"""新建提案的**单一入口**（提案 `improvement-creation-ledger-wiring`）。

## 解决的问题

新建一份提案要动**三处**，漏任一处立刻让守卫变红：

| 落点 | 谁写 | 漏了会怎样 |
|---|---|---|
| 提案文件的 `## Status:` | **手工**（此前无工具） | `gen-improvement-index.py --check` **exit 2** |
| 生成段（`BEGIN/END GENERATED INDEX` 之间） | `gen-improvement-index.py` | 同上 / 漂移 exit 1 |
| 手写路线图表 | **手工** | 此前**零守卫**（本会话实测过「提案已 CANCELLED、手写表仍 OPEN」） |

本脚本把三步收成一条命令，并写入 `<!-- ledger-required -->` 标记 ⇒ 将来若有人删掉
手写表里的这一行，`tools/check_improvement_ledger.py` 会红。

## 用法

    python3 tools/new-improvement.py <name> \\
        --priority "🟠 P2" --phase governance --topic "一句话主题"

    # 预览而不写盘
    python3 tools/new-improvement.py <name> ... --dry-run

## 边界（不做的）

- **不**判断该提案是否值得做（那是 planner 的判断）。
- **不**改 `## Status:`（创建即 `🔴 OPEN`，状态流转仍由人工/流程负责）。
- **不**碰 `openspec/changes/`（提案 → change 的立项是 rdd-planner/rdd-builder 的活）。

退出码：0 = 成功；1 = 拒绝（已存在 / 参数非法）；2 = 环境问题（目录缺失等）。
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMPL_DIR = os.path.join(ROOT, ".rddf", "improvements")
INDEX = os.path.join(ROOT, ".rddf", "improvement-suggestions.md")
GEN = os.path.join(ROOT, "tools", "gen-improvement-index.py")
LEDGER = os.path.join(ROOT, "tools", "check_improvement_ledger.py")
BEGIN = "<!-- BEGIN GENERATED INDEX -->"
MANUAL_HEADING = "## 当前路线图工作流"

REQUIRED_MARK = "<!-- ledger-required -->"

# 骨架：`## Status` 必须是恰好 1 行且 emoji 与词绑定（tools/rddf_status.py 的词表）
TEMPLATE = """# {name}

**优先级**: {priority}
**阶段**: {phase} | **分类**: {phase} | **类型**: {kind}
**主题**: {topic}
**Baseline items**: （无）

{mark}

## Status: 🔴 OPEN

## Why

<!-- 要解决什么问题？为什么现在做？（写实测/可复现的事实，不写推测） -->

## What Changes

<!-- 打算改什么？边界在哪（明确不做什么）？ -->

## Acceptance Criteria

- [ ] （可机判的判据 1）
- [ ] （可机判的判据 2）
- [ ] （可机判的判据 3）

## Capabilities

<!-- 做完之后，哪些事从「做不到 / 靠人记」变成「可以 / 有守卫」？ -->

## Impact

- **改动面**：
- **风险**：
- **估时**：
- **依赖**：
"""


def fail(msg: str, code: int = 1) -> int:
    print(f"ERROR: {msg}", file=sys.stderr)
    return code


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("name", help="提案名（文件名，不含 .md；建议 kebab-case）")
    ap.add_argument("--priority", default="🟠 P2", help="如 '🔴 P0' / '🟠 P2'")
    ap.add_argument("--phase", default="governance", help="阶段/分类（同一字段）")
    ap.add_argument("--kind", default="tooling-debt", help="类型")
    ap.add_argument("--topic", required=True, help="一句话主题（手写表的「主题」列）")
    ap.add_argument("--dry-run", action="store_true", help="只打印，不写盘")
    args = ap.parse_args(argv)

    name = args.name.strip()
    if not re.fullmatch(r"[a-z0-9][a-z0-9._-]*", name):
        return fail(f"提案名 `{name}` 不合法（只允许小写字母/数字/._-，且不以符号开头）")
    if len(args.topic) > 120:
        return fail("--topic 超过 120 字符（手写表列宽有限）")
    for d in (IMPL_DIR,):
        if not os.path.isdir(d):
            return fail(f"{d} 不存在 —— 不是本仓根？", 2)
    for f in (INDEX, GEN, LEDGER):
        if not os.path.exists(f):
            return fail(f"{f} 不存在", 2)

    path = os.path.join(IMPL_DIR, name + ".md")
    if os.path.exists(path):
        return fail(
            f".rddf/improvements/{name}.md 已存在 ⇒ 拒绝覆盖（本入口只负责**新建**；"
            f"改写既有提案请直接编辑，状态流转走流程）"
        )

    content = TEMPLATE.format(
        name=name, priority=args.priority, phase=args.phase,
        kind=args.kind, topic=args.topic, mark=REQUIRED_MARK,
    )
    # 链接相对**索引文件所在目录**（.rddf/）⇒ 必须带 `improvements/` 前缀。
    # ⚠️ 旧写法 `[name](name.md)` 解析到 `.rddf/<name>.md`（不存在）⇒ 断链。
    # ⚠️ Status 词必须与提案正文同词且**大写**：手写表的 Status 单元由
    #    `tools/rddf_status.py::parse_status_token` 解析，其 `_TOKEN_RE` 要求
    #    `[A-Z][A-Z-]*` ⇒ 小写 `open` 会当场判违规（2026-12-14 实测：按文档规定的
    #    唯一创建入口跑会失败）。词表是单一真源，这里不另立。
    row = (f"| [{name}](improvements/{name}.md) | {args.phase} | {args.priority} "
           f"| 🔴 OPEN | {args.topic} |")

    if args.dry_run:
        print(f"--- 将创建 {path} ---\n{content}")
        print(f"--- 将追加手写表行 ---\n{row}")
        return 0

    # ① 提案文件
    with open(path, "w", encoding="utf-8") as f:
        f.write(content)

    # ② 手写表（插在生成段标记之前、手写表最后一行之后）
    lines = open(INDEX, encoding="utf-8").read().splitlines()
    try:
        a = next(i for i, l in enumerate(lines) if l.startswith(MANUAL_HEADING))
        b = next(i for i, l in enumerate(lines) if BEGIN in l)
    except StopIteration:
        os.remove(path)
        return fail(f"{INDEX} 的结构不符合预期（缺 `{MANUAL_HEADING}` 或 `{BEGIN}`）", 2)
    last_row = max((i for i in range(a, b) if lines[i].startswith("| [")), default=None)
    if last_row is None:
        os.remove(path)
        return fail(f"{INDEX} 的手写表里没有可定位的数据行（表头格式变了？）", 2)
    lines.insert(last_row + 1, row)
    with open(INDEX, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    # ③ 生成段（脚本是唯一写入口）
    r = subprocess.run([sys.executable, GEN], cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        return fail(f"gen-improvement-index.py 失败（rc={r.returncode}）：{r.stderr.strip()}", 2)

    # ④ 自检：两个守卫都必须绿，否则说明本入口没把三步做齐
    checks = [
        (GEN, ["--check"], "生成段与提案不一致"),
        (LEDGER, [], "手写表台账不合规"),
    ]
    for script, extra, what in checks:
        rc = subprocess.run([sys.executable, script, *extra], cwd=ROOT,
                            capture_output=True, text=True)
        if rc.returncode != 0:
            return fail(
                f"{what} —— {os.path.basename(script)} rc={rc.returncode}："
                f"{rc.stderr.strip()[:400]}",
                2,
            )

    print(f"✓ 已创建 .rddf/improvements/{name}.md（含 {REQUIRED_MARK}）")
    print(f"✓ 已追加手写表行：{row}")
    print(f"✓ 生成段已刷新 + 两个守卫均通过（gen-improvement-index --check / check_improvement_ledger）")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
