#!/usr/bin/env bash
# scripts/check-stream-redaction-perf.sh — 脱敏闸口**自身开销**的门槛守卫
#
# 决策来源：change 2026-12-10-stream-redaction-gate（design D7 / AC-6）
#
# 门槛：**≤ 500 µs / 1000 块（64B，有命中）** —— 即 ≤ 0.5 µs/块。
# ⚠️ 门槛量级的由来（2026-12-10 实测）：`credential::scan` 是**线性扫描**，
#    1000 块 × 64B 实测 **≈ 270 µs**（0.27 µs/块，两次跑 283 / 260 µs）。
#    ⇒ 门槛取 500 µs（约 1.8× 余量）——既拦得住数量级退化（如误改成 O(n²)），
#    又不会因 CI 机器抖动而误红。
#    ⚠️ 「过闸 vs 不过闸」的端到端比值只作**参考**：总耗时里 bus / sink 的 IO 占大头
#    ⇒ 比值趋近 1.0，看不出闸口真实代价（oracle 咨询的同类观察）。
#
# 用法：bash scripts/check-stream-redaction-perf.sh
# 退出码：0 = 达标；1 = 超门槛或 bench 不可用。
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 2

BENCH=""
for c in "${STREAM_REDACTION_BENCH:-}" build-test/tests/stream_redaction_bench build/tests/stream_redaction_bench; do
  [ -n "$c" ] && [ -x "$c" ] && BENCH="$c" && break
done
if [ -z "$BENCH" ] || [ ! -x "$BENCH" ]; then
  echo "SKIP: stream_redaction_bench 未构建（cmake --build build-test --target stream_redaction_bench）"
  exit 1
fi

LIMIT_US=500
# 取 best-of-N 而非单次计时（2026-12-13 修 flaky）：
#   单次测量在共享机器 / CI 上会被调度噪声放大 —— 实测同一份代码在 load 6.71 时超 500µs、
#   在 load 4.77 时 5/5 通过（270µs 左右）。这是**抗噪**，不是放宽：
#   门槛（500µs）与实测基线（≈270µs）都不动，取最小值反而更接近真实开销
#   （同 test_tool_registry_concurrency 的「5 轮取 best_ns 抗调度噪声」做法）。
ROUNDS="${STREAM_REDACTION_PERF_ROUNDS:-5}"
BEST=""
for r in $(seq 1 "$ROUNDS"); do
  OUT="$("$BENCH" 1000 64)" || { echo "  ✗ bench 执行失败（round=$r）"; exit 1; }
  echo "[perf] round=$r $OUT"
  TOTAL="$(printf '%s' "$OUT" | sed -n 's/.*total_us=\([0-9.]*\).*/\1/p')"
  if [ -z "$TOTAL" ]; then
    echo "  ✗ 无法解析 bench 输出（round=$r）"
    exit 1
  fi
  # 用 awk 做浮点比较（bash 不支持浮点）
  BEST="$(awk -v a="$BEST" -v b="$TOTAL" 'BEGIN { if (a == "" || b + 0 < a + 0) print b; else print a }')"
done

if awk -v t="$BEST" -v l="$LIMIT_US" 'BEGIN { exit !(t <= l) }'; then
  echo "  ✓ best ${BEST} us ≤ ${LIMIT_US} us（1000 块 × 64B，${ROUNDS} 轮取最小）"
  exit 0
fi
echo "  ✗ best ${BEST} us > ${LIMIT_US} us（${ROUNDS} 轮**全部**超门槛）—— 先优化实现，不放宽门槛"
exit 1
