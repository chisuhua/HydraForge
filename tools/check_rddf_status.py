#!/usr/bin/env python3
"""rddf 提案状态行的机械守卫（change `2026-12-09-rddf-status-vocabulary`）。

判据（design D4，只报三类明确错误，不扩大到正文）：

1. `.rddf/improvements/<name>.md` 必须**恰好**一行 `## Status:`；
2. 该行的 token 必须 ∈ 8 类白名单（`tools/rddf_status.py::VOCAB`）；
3. emoji 必须与词绑定（`tools/rddf_status.py::EMOJI`）。

为什么需要：状态由文档自述、无机械校验 ⇒ 本仓已发生多次状态漂移
（`✅ CLOSED` 与 `⛔ CLOSED` 同词异符、`PARTIAL-SHIPPED` 与 `PARTIAL` 边界靠人记）。

用法：
    python3 tools/check_rddf_status.py            # 违规 exit 1
    python3 tools/check_rddf_status.py --list     # 打印各类计数后 exit 0

输出契约：无论通过与否都打印「N 份 / 违规 M 项」—— 规模必须可见。
"""

from __future__ import annotations

import collections
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from rddf_status import EMOJI, VOCAB, parse_status  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
IMPL_DIR = ROOT / ".rddf" / "improvements"


def main(argv: list[str]) -> int:
    if not IMPL_DIR.is_dir():
        print(f"ERROR: {IMPL_DIR} 不存在 —— 不是本仓根？", file=sys.stderr)
        return 2

    files = sorted(IMPL_DIR.glob("*.md"))
    violations: list[tuple[str, str]] = []
    counts: collections.Counter[str] = collections.Counter()

    for path in files:
        parsed = parse_status(path.read_text(encoding="utf-8", errors="replace"))
        if parsed is None:
            violations.append((path.stem, "`## Status:` 行数 != 1（必须恰好 1 行）"))
            continue
        word, emoji, raw = parsed
        if not word:
            violations.append((path.stem, f"状态行缺英文 token：{raw[:60]!r}"))
            continue
        if word not in VOCAB:
            violations.append((
                path.stem,
                f"token {word!r} 不在 8 类白名单（{ '/'.join(VOCAB) }）"
                f" ⇒ 原因写进括号，MUST NOT 造新 token",
            ))
            continue
        if emoji != EMOJI[word]:
            violations.append((
                path.stem,
                f"emoji {emoji!r} 与词 {word!r} 不匹配（应为 {EMOJI[word]!r}）",
            ))
            continue
        counts[word] += 1

    if "--list" in argv:
        summary = " · ".join(f"{w} {counts[w]}" for w in VOCAB if counts[w])
        print(f"共 {len(files)} 份 — {summary}")
        return 0

    if violations:
        print(f"❌ 状态行违规 {len(violations)} 项：")
        for name, why in violations:
            print(f"   - {name}: {why}")
        print()

    summary = " · ".join(f"{w} {counts[w]}" for w in VOCAB if counts[w])
    print(f"{len(files)} 份 / 违规 {len(violations)} 项" + (f" — {summary}" if summary else ""))
    if violations:
        print("✗ rddf status FAILED")
        return 1
    print("✓ rddf status OK")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
