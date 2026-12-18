#!/usr/bin/env python3
"""AGENTS.md 迁移**逐字性**守卫（来源：ADR-0093 治理第 2/3 期 + §Verification 未勾项）。

## 为什么需要

治理把判据正文（609 行）与操作手册（365 行）从根 `AGENTS.md` 迁到了
`docs/architecture/engineering-patterns.md` 与 `docs/guides/testing.md`。
迁移时逐次做了「Python list 完全相等」比对，但**脚本没留下** —— 于是
「内容没丢」这件事只能 trust commit message，第三方无法复现。

ADR-0093 的 D3 明确允许将来回迁（§D7 回滚路径），届时若没有可复现判据，
「搬回来的是不是当年那份」只能靠人眼 ⇒ 本脚本补上这个判据。

## 判据

对每个迁移：
1. `git show <rev>:AGENTS.md` 取**迁移前**的源文件；
2. 按写死的段边界正则提取被迁走的那段；
3. 从**当前**目标文件提取「迁入段」；
4. **list 完全相等**（不是相似度、不是行数相同）。

## 退化行为（重要，避免假红）

浅克隆 / 已 squash 的仓库可能没有这些历史 commit。此时脚本
**exit 0 + 明确 SKIP 文案**，不判失败 —— 因为「历史不可得」不是内容错了。
⚠️ 但 SKIP 会打印出来，不用静默的 exit 0 掩盖（本仓已发生过
「grep -c 把二进制不存在也计成 0 warning」那类假绿）。

用法：
    python3 tools/verify_agents_migration.py
    python3 tools/verify_agents_migration.py --verbose

退出码：0 = 全部一致（或历史不可得而 SKIP）；1 = 有迁移**不逐字**。
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def git_show(rev: str, path: str) -> list[str] | None:
    """取历史版本文件；不可得（无该 commit / 浅克隆）返回 None。"""
    try:
        r = subprocess.run(
            ["git", "show", f"{rev}:{path}"],
            cwd=ROOT, capture_output=True, text=True, timeout=30,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    if r.returncode != 0:
        return None
    return r.stdout.splitlines()


def trim(lines: list[str]) -> list[str]:
    """去掉首尾空行与尾部 `---` 分隔符（迁移时人为插入的拼接痕迹）。"""
    while lines and not lines[-1].strip():
        lines.pop()
    while lines and lines[-1].strip() == "---":
        lines.pop()
    while lines and not lines[-1].strip():
        lines.pop()
    while lines and not lines[0].strip():
        lines.pop(0)
    return lines


def slice_by(lines: list[str], start: str, end: str | None) -> list[str]:
    """按正则切段：[start 行之后, end 行之前)；end=None 表示到文件末。"""
    a = next((i for i, l in enumerate(lines) if re.match(start, l)), None)
    if a is None:
        raise LookupError(f"找不到起点正则 {start!r}")
    if end is None:
        return trim(lines[a + 1:])
    b = next((i for i, l in enumerate(lines[a + 1:], a + 1) if re.match(end, l)), None)
    if b is None:
        raise LookupError(f"找不到终点正则 {end!r}")
    return trim(lines[a + 1 : b])


# ── 迁移清单（写死；新增迁移在此登记）────────────────────────────────────────
MIGRATIONS = [
    {
        "name": "第 2 期：ENGINEERING PATTERNS 判据正文",
        "rev": "fa713c39^",          # 迁移 commit = fa713c39
        "src": "AGENTS.md",
        "src_start": r"^## ENGINEERING PATTERNS",   # 历史标题带后缀（(real-llm-core-coverage + …)）⇒ 不加 $
        "src_end": r"^## BUILD SYSTEM$",
        "dst": "docs/architecture/engineering-patterns.md",
        # 迁入段 = 「## 正文（…迁入…）」之后、`#### 16.`（本仓新增的模式 #16）之前
        "dst_start": r"^## 正文（2026-12-13",
        "dst_end": r"^#### 16\.",
    },
    {
        "name": "第 3 期：操作手册",
        "rev": "dee51e33^",          # 迁移 commit = dee51e33
        "src": "AGENTS.md",
        "src_start": r"^## REAL LLM TESTING",
        "src_end": r"^## NOTES$",
        "dst": "docs/guides/testing.md",
        # 迁入段 = 正文标题之后到 EOF（与 src 同锚：都不含标题行 —— 用 `---` 会多出标题 2 行）
        "dst_start": r"^## REAL LLM TESTING",
        "dst_end": None,
        # 显式 intentional edits（逐行精确替换；其余仍必须逐字相等）。
        # 每处必须命中恰好 1 行 —— 命中 0 或多行都判失败（防止清单静默失效）。
        "intentional_edits": [
            {
                "from": "python3 tools/check_spec_baseline.py            # 预期: 豁免 N 项 / 未豁免缺口 0 项",
                "to": "rddf openspec baseline --quiet                  # 预期: 豁免 N 项 / 未豁免缺口 0 项",
                "reason": "spec baseline guard 已上游化到 rdd-workflow（2026-12-15）；本地脚本已删除",
            },
            {
                "from": r"| `HYDRAFORGE_REAL_LLM_PROVIDER=<deepseek\|minimax\|qwen>` | 显式选中该 provider；**缺对应 key 即解析失败，不回退** | 想跑哪家就显式指定（多家 key 同时存在时唯一可靠手段） |",
                "to": r"| `HYDRAFORGE_REAL_LLM_PROVIDER=<deepseek\|minimax\|minimax-cn\|opencode-go\|qwen>` | 显式选中该 provider；**缺对应 key 即解析失败，不回退**（minimax-cn 走 minimaxi OpenAI 兼容端点，模型 `MiniMax-M3.1-Flash`；opencode-go 需 `OPENCODE_GO_KEY`，网关 `https://opencode.ai` + `/inference/go/openai/v1/chat/completions`，自动带 `x-opencode-session` + `User-Agent`，不进隐式链） | 想跑哪家就显式指定（多家 key 同时存在时唯一可靠手段） |",
                "reason": "2026-12-18 对齐 ~/.config/opencode providers（minimax-cn / opencode-go 显式选择值）",
            },
            {
                "from": r'| `MINIMAX_API_KEY` 已设置（非空） | `provider == "minimax"` | 正常跑测试 |',
                "to": r'| `MINIMAX_API_KEY` 已设置（非空） | `provider == "minimax"`（`minimax-cn` 同配置：`https://api.minimaxi.com` + `/v1/chat/completions`，模型 `MiniMax-M3.1-Flash`；对齐 `~/.config/opencode/opencode.jsonc` 的 `minimax-cn-openai`） | 正常跑测试 |',
                "reason": "2026-12-18 minimax 端点从 placeholder（api.minimax.chat / minimax-text-01）更正为真实 OpenAI 兼容端点",
            },
            {
                "from": r"**前置条件**: `DEEPSEEK_API_KEY` 已设置且账户余额 > 0（或 `MINIMAX_API_KEY`，但 MiniMax URL placeholder 仍阻塞真打, 详见 METHODOLOGY.md §8.4）",
                "to": r"**前置条件**: `DEEPSEEK_API_KEY` 已设置且账户余额 > 0（或 `MINIMAX_API_KEY` —— `minimax-cn` OpenAI 兼容端点 `https://api.minimaxi.com/v1/chat/completions`、模型 `MiniMax-M3.1-Flash`；或 `HYDRAFORGE_REAL_LLM_PROVIDER=opencode-go` + `OPENCODE_GO_KEY`）",
                "reason": "2026-12-18 minimax-cn 端点落地后 placeholder 不再阻塞；补 opencode-go 选项",
            },
        ],
    },
]


def apply_intentional_edits(
    lines: list[str], edits: list[dict[str, str]], name: str
) -> list[str]:
    """Apply declared intentional edits to the historical copy.

    Each edit must match **exactly one** line; a stale or ambiguous entry is an
    error (never a silent no-op). The remainder still has to match verbatim.
    """
    out = list(lines)
    for edit in edits:
        matches = [i for i, line in enumerate(out) if line == edit["from"]]
        if len(matches) != 1:
            raise ValueError(
                f"{name}: intentional edit 静默失效（命中 {len(matches)} 行）: "
                f"{edit['from'][:80]!r}"
            )
        out[matches[0]] = edit["to"]
    return out


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--verbose", action="store_true", help="打印每段行数")
    args = ap.parse_args(argv)

    failures: list[str] = []
    skipped: list[str] = []

    for m in MIGRATIONS:
        old = git_show(m["rev"], m["src"])
        if old is None:
            skipped.append(
                f"{m['name']}: 历史 commit `{m['rev']}` 不可得"
                f"（浅克隆 / squash？）⇒ **SKIP 不判失败**"
            )
            continue

        dst_path = ROOT / m["dst"]
        if not dst_path.is_file():
            failures.append(f"{m['name']}: 目标文件 {m['dst']} 不存在")
            continue

        try:
            orig = slice_by(old, m["src_start"], m["src_end"])
            orig = apply_intentional_edits(
                orig, m.get("intentional_edits", []), m["name"]
            )
            mig = slice_by(
                dst_path.read_text(encoding="utf-8").splitlines(),
                m["dst_start"], m["dst_end"],
            )
        except LookupError as e:
            failures.append(f"{m['name']}: 段边界提取失败 —— {e}")
            continue
        except ValueError as e:
            failures.append(str(e))
            continue

        if args.verbose:
            print(f"  {m['name']}: 原文 {len(orig)} 行 / 迁入 {len(mig)} 行")

        if orig != mig:
            # 只报首个差异点 + 长度差，不涂屏
            idx = next(
                (i for i, (x, y) in enumerate(zip(orig, mig)) if x != y), None
            )
            detail = (
                f"首个差异在行 {idx + 1}：orig={orig[idx][:80]!r} / "
                f"mig={mig[idx][:80]!r}"
                if idx is not None else "前缀相同，长度不同"
            )
            failures.append(
                f"{m['name']}: **不逐字**（{len(orig)} vs {len(mig)} 行）—— {detail}"
            )

    if failures:
        for f in failures:
            print(f"VIOLATION: {f}", file=sys.stderr)
        print("提示：迁移是「逐字搬运」，不是「改写」。若确实要有意修改迁入段，"
              "须同时更新 ADR-0093 §Verification 与本脚本的迁移清单。", file=sys.stderr)
        return 1

    for s in skipped:
        print(f"SKIP: {s}")
    if not skipped:
        print(f"OK: {len(MIGRATIONS)} 个迁移的迁入段与历史原文 **list 完全相等**")
    else:
        print(f"OK: 未发现不一致（{len(skipped)}/{len(MIGRATIONS)} 个迁移因历史不可得而跳过）")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
