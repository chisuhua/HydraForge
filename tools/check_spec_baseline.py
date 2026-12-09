#!/usr/bin/env python3
"""
spec baseline guard — 「归档 change 的 spec delta MUST 提升为生效 spec」的机械校验。

背景（change `2026-12-09-spec-baseline-promotion`）：
    `openspec/changes/archive/<change>/specs/<capability>/spec.md` 是**变更描述**（delta），
    `openspec/specs/<capability>/spec.md` 才是**生效契约**。
    归档若走手工 `git mv` 而非 `openspec archive`，提升就不会发生
    ⇒ 新 change 写 `## MODIFIED Requirements` 时基线不存在、评审论据可成伪前提。

本脚本检查：archive 里出现过的每个 capability，是否在 `openspec/specs/` 下有生效 spec。
历史缺口按 `tools/spec_baseline_allowlist.txt` 显式豁免（只减不增）。

退出码：
    0  未豁免缺口 = 0
    1  存在未豁免缺口
    2  仓库结构异常（openspec/ 缺失等）

输出契约（change spec「豁免规模可见」）：
    无论通过与否，**必须**打印「豁免 N 项 / 未豁免缺口 M 项」——
    否则豁免清单会变成无人复查的永久垃圾桶。

用法：
    python3 tools/check_spec_baseline.py
    python3 tools/check_spec_baseline.py --quiet     # 只在失败时输出详情
"""

from __future__ import annotations

import argparse
import collections
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
ARCHIVE = ROOT / "openspec" / "changes" / "archive"
SPECS = ROOT / "openspec" / "specs"
ALLOWLIST = ROOT / "tools" / "spec_baseline_allowlist.txt"

# delta 专属顶层节 —— 出现在生效 spec 里即为「未提升 / 手抄」
DELTA_HEADER = re.compile(
    r"^## (?:ADDED|MODIFIED|REMOVED|RENAMED) Requirements\s*$", re.MULTILINE
)
PURPOSE_HEADER = re.compile(r"^## Purpose\s*$", re.MULTILINE)
REQ_HEADER = re.compile(r"^## Requirements\s*$", re.MULTILINE)


def load_allowlist() -> dict[str, str]:
    """capability -> 原因（首个非注释列的第三列）；文件缺失 ⇒ 空（全量报错）。"""
    if not ALLOWLIST.is_file():
        return {}
    out: dict[str, str] = {}
    for raw in ALLOWLIST.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("\t")]
        cap = parts[0]
        if cap:
            out[cap] = parts[2] if len(parts) > 2 else ""
    return out


def scan_archive() -> dict[str, list[str]]:
    """capability -> [归档 change 名...]（同一个 capability 可能被多个 change 改过）。"""
    caps: dict[str, list[str]] = collections.defaultdict(list)
    if not ARCHIVE.is_dir():
        return caps
    for change in sorted(ARCHIVE.iterdir()):
        specs_dir = change / "specs"
        if not change.is_dir() or not specs_dir.is_dir():
            continue
        for spec in sorted(specs_dir.glob("*/spec.md")):
            caps[spec.parent.name].append(change.name)
    return caps


def spec_problems(cap: str) -> list[str]:
    """生效 spec 的结构问题（空 = 合规）。"""
    path = SPECS / cap / "spec.md"
    if not path.is_file():
        return [f"{cap}: 缺少 openspec/specs/{cap}/spec.md"]
    text = path.read_text(encoding="utf-8", errors="replace")
    problems: list[str] = []
    if DELTA_HEADER.search(text):
        problems.append(
            f"{cap}: 生效 spec 含 delta 专属节（## ADDED/MODIFIED/REMOVED/RENAMED Requirements）"
            f" ⇒ 手抄了 delta，必须改走 openspec archive 重新合并"
        )
    if not PURPOSE_HEADER.search(text):
        problems.append(f"{cap}: 生效 spec 缺 `## Purpose`")
    if not REQ_HEADER.search(text):
        problems.append(f"{cap}: 生效 spec 缺 `## Requirements`")
    return problems


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="校验归档 spec delta 是否已提升为生效 spec")
    ap.add_argument("--quiet", action="store_true", help="只在失败时输出详情")
    args = ap.parse_args(argv)

    if not SPECS.is_dir():
        print(f"ERROR: {SPECS} 不存在 —— 不是 openspec 仓库根？", file=sys.stderr)
        return 2

    caps = scan_archive()
    allow = load_allowlist()
    existing = {p.name for p in SPECS.iterdir() if p.is_dir()}

    missing = sorted(c for c in caps if c not in existing)
    unexempted = [c for c in missing if c not in allow]
    # 陈旧豁免：清单里有、但实际已不是缺口（多半是回填后忘删）
    stale = sorted(c for c in allow if c not in missing)

    # 结构问题（即使已存在，也要检查是不是手抄的 delta）
    structural: list[str] = []
    for cap in sorted(c for c in caps if c in existing):
        structural.extend(spec_problems(cap))

    # 「可能已陈旧」提示：同一 capability 被多个 change 改过 ⇒ 生效 spec 只反映首次提升
    multi = {c: n for c, n in ((c, len(v)) for c, v in caps.items()) if n > 1}

    ok = not unexempted and not structural

    if not ok or not args.quiet:
        print("=" * 68)
        print("spec baseline guard")
        print("=" * 68)
        print(f"archive 里的 capability : {len(caps)}")
        print(f"openspec/specs/ 已有目录 : {len(existing)}")
        print(f"缺口（无生效 spec）      : {len(missing)}")
        print()

    if unexempted:
        print(f"❌ 未豁免缺口 {len(unexempted)} 项 —— 新增能力 MUST 走 `openspec archive`"
              f"（它会自动提升 spec）；确属历史遗留请登记进 {ALLOWLIST.relative_to(ROOT)}：")
        for cap in unexempted:
            print(f"   - {cap}   ← 来自 {caps[cap][0]}")
        print()

    if structural:
        print(f"❌ 生效 spec 结构问题 {len(structural)} 项：")
        for p in structural:
            print(f"   - {p}")
        print()

    if stale:
        print(f"ℹ️ 陈旧豁免 {len(stale)} 项（已不是缺口，建议从豁免清单删除）：")
        for cap in stale[:10]:
            print(f"   - {cap}")
        if len(stale) > 10:
            print(f"   … 另有 {len(stale) - 10} 项")
        print()

    if multi:
        print(f"ℹ️ 提示 {len(multi)} 项 capability 被多个 change 改过"
              f" ⇒ 生效 spec 可能只反映首次提升（内容新鲜度需人工裁决，本守卫不判）：")
        for cap, n in sorted(multi.items(), key=lambda x: -x[1])[:8]:
            print(f"   - {cap}: {n} 个 delta")
        if len(multi) > 8:
            print(f"   … 另有 {len(multi) - 8} 项")
        print()

    # 输出契约：豁免规模必须可见（即使全绿）
    print(f"豁免 {len(allow)} 项 / 未豁免缺口 {len(unexempted)} 项 / 结构问题 {len(structural)} 项")
    if ok:
        print("✓ spec baseline OK")
        return 0
    print("✗ spec baseline FAILED")
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
