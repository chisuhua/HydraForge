#!/usr/bin/env bash
# scripts/check-parse-valid-probe.sh — parse_valid 判定器的**自检**（有判别力，不是恒红/恒绿）
#
# 为什么需要：Evidence Gate 的 `parse_valid` 由 `tests/support/parse_valid_probe.cpp` 用项目自己的
# MarkdownParser 判定。若判定器本身坏掉（例如格式正则变了），测量会得到「全 false」而**看起来像
# 模型能力差** —— 这是本 change 最危险的假结论来源。⇒ 必须有一个独立的、已知答案的自检。
#
# 判据（4 条，二值）：
#   ① 合法完整图 ⇒ parse_valid=true
#   ② 空文本     ⇒ false
#   ③ 纯文本垃圾 ⇒ false
#   ④ 缺 END 标记（结构被截断）⇒ false
#
# 用法：bash scripts/check-parse-valid-probe.sh [--probe <path>]
# 退出码：0 = 4/4 符合期望；1 = 有偏差；2 = 用法/环境错误（找不到 probe）。

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 2

PROBE="${EVAL_PROBE_BIN:-}"
for c in "$PROBE" build-test/tests/parse_valid_probe build/tests/parse_valid_probe; do
  [ -n "$c" ] && [ -x "$c" ] && PROBE="$c" && break
done
if [ -z "$PROBE" ] || [ ! -x "$PROBE" ]; then
  echo "SKIP: parse_valid_probe 未构建（cmake --build build-test --target parse_valid_probe）"
  exit 2
fi

python3 - "$PROBE" <<'PY'
import json, subprocess, sys

probe = sys.argv[1]
GOOD = "\n".join([
    "# AgenticDSL `/main`", "",
    "```yaml",
    "# --- BEGIN AgenticDSL ---",
    "graph_type: subgraph",
    "nodes:",
    "  - id: a",
    "    type: assign",
    "    assign: {x: 1}",
    "    next: [\"/main/end\"]",
    "# --- END AgenticDSL ---",
    "```",
])
cases = [
    ("good_graph", GOOD, True),
    ("empty_text", "", False),
    ("garbage", "这不是 DSL，只是普通文本。", False),
    ("truncated_no_end_marker", GOOD.replace("# --- END AgenticDSL ---", ""), False),
]
payload = "".join(json.dumps({"id": cid, "text": text}, ensure_ascii=False) + "\n"
                  for cid, text, _ in cases)
out = subprocess.run([probe], input=payload, capture_output=True, text=True, timeout=120)
if out.returncode != 0:
    print(f"  ✗ probe 退出码 {out.returncode}: {out.stderr[:200]}")
    sys.exit(1)
got = {}
for line in out.stdout.splitlines():
    if line.strip():
        d = json.loads(line)
        got[d["id"]] = d["parse_valid"]

bad = 0
for cid, _, expect in cases:
    actual = got.get(cid)
    ok = (actual == expect)
    print(f"  {'✓' if ok else '✗'} {cid}: expect={expect} actual={actual}")
    if not ok:
        bad += 1
print()
if bad:
    print(f"✗ {bad}/{len(cases)} 与期望不符 —— 判定器可能已失效（测量结果不可信）")
    sys.exit(1)
print(f"✓ {len(cases)}/{len(cases)} 符合期望（判定器有判别力）")
PY
