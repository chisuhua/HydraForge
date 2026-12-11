#!/usr/bin/env bash
# scripts/check-stream-contract-consistency.sh — 流式相关**口径一致性**守卫
#
# 决策来源：openspec/changes/2026-12-11-stream-contract-consistency-sync
#
# 为什么需要：ADR-0072 v1.1 amendment（2026-12-09 签批）之后，三个 change 落地（脱敏闸口 /
# payload 归一 / `dsl_call` 真流式）+ 一个决策（DSL 无事件路径 = 非缺陷）⇒ 文档里多处口径**过时**。
# 过时口径留着，后人会把**已解决的**当**待办**重议 —— 这正是本路线反复出现的问题。
#
# 判据（6 条）：
#   ① `session_id` 的**唯一位置 = `meta`**（ADR-0068 附录 A 三行 / dsl.md / 生效 spec adr-d1-scope）
#   ② 过时短语「两个位置 / 两位置」只允许出现在带**订正标记**的行上
#   ③ `dsl_call` 的流式口径 = **真流式**（且写明「依赖 LLM 工具能力 / 否则一次性」）
#   ④ 「DSL 无事件路径」= **设计决定（非缺陷）**，不是待补缺口
#   ⑤ 闸口**已落地** ⇒ 不得把「当前零保证 / 当前零 redaction」写成**现状**
#   ⑥ Evidence Gate 的真实结论 = 38%（FAIL）已被 ADR-0074 登记
#
# 用法：bash scripts/check-stream-contract-consistency.sh [--self-test]
# 退出码：0 = 全绿；1 = 有漂移 / 自检未通过；2 = 环境或用法错误。
#
# ⚠️ 命名注意：与 `scripts/check_tool_sensitivity.sh`（**工具敏感性**守卫，B2 那个）是**两回事**。
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 2

AMEND="docs/adr/adr-0072-amendment-d1-scope.md"
ADR0068="docs/adr/adr-0068-event-emission-contract.md"
ADR0074="docs/adr/adr-0074-prompt-evidence-gate.md"
DSL="docs/specs/dsl.md"
SPEC_D1="openspec/specs/adr-d1-scope/spec.md"
SPEC_RT="openspec/specs/adr-0072-stream-runtime/spec.md"

errors=0
checks=0
ok()  { checks=$((checks + 1)); printf '  OK %s\n' "$1"; }
bad() { checks=$((checks + 1)); errors=$((errors + 1)); printf '  NG %s\n' "$1"; }

# 「过时短语只允许出现在带订正标记的行上」——
# 标记词：已订正 / 已消除 / 已归一 / 已裁决 / 已闭 / 历史 / ~~（删除线）
marked_only() {
  # $1 = 文件, $2 = 过时短语（grep -F 模式）
  local f="$1" pat="$2" line
  while IFS= read -r line; do
    case "$line" in
      *已订正*|*已消除*|*已归一*|*已裁决*|*已闭*|*历史*|*消除*|*已于*|*MUST\ NOT*|*"~~"*) : ;;
      *) printf '%s\n' "$line"; return 1 ;;
    esac
  done < <(grep -nF "$pat" "$f" 2>/dev/null || true)
  return 0
}

run_checks() {
  errors=0
  checks=0
  echo "流式口径一致性守卫（6 条）"

  # ① session_id 唯一位置 = meta
  local miss=""
  grep -q "唯一位置" "$ADR0068" || miss="${miss}ADR-0068 缺「唯一位置」；"
  grep -q "唯一位置" "$DSL" || miss="${miss}dsl.md 缺「唯一位置」；"
  grep -q "唯一位置" "$SPEC_D1" || miss="${miss}生效 spec adr-d1-scope 缺「唯一位置」；"
  if [ -z "$miss" ]; then
    ok "① session_id 的唯一位置 = meta（ADR-0068 / dsl.md / 生效 spec 三处一致）"
  else
    bad "① session_id 位置口径不一致：${miss}"
  fi

  # ② 过时短语只允许出现在带订正标记的行上
  local viol=""
  for f in "$AMEND" "$ADR0068" "$DSL" "$SPEC_D1"; do
    for pat in "两个位置 + 缺省语义差异" "payload 两位置"; do
      if ! marked_only "$f" "$pat"; then
        viol="${viol}${f}:«${pat}»; "
      fi
    done
  done
  if [ -z "$viol" ]; then
    ok "② 过时的「两位置」表述只出现在带订正标记的行上"
  else
    bad "② 过时表述仍在当现状写：${viol}"
  fi

  # ③ dsl_call 真流式（且写明能力依赖）
  miss=""
  grep -q "真流式" "$AMEND" || miss="${miss}amendment 缺「真流式」；"
  grep -q "真流式" "$DSL" || miss="${miss}dsl.md 缺「真流式」；"
  grep -q "真流式" "$SPEC_RT" || miss="${miss}生效 spec adr-0072-stream-runtime 缺「真流式」；"
  grep -q "delivery_mode" "$DSL" || miss="${miss}dsl.md 缺「delivery_mode」判据；"
  if [ -z "$miss" ]; then
    ok "③ dsl_call 的流式口径 = 真流式 + 能力依赖（amendment / dsl.md / 主 spec 三处一致）"
  else
    bad "③ dsl_call 流式口径不一致：${miss}"
  fi

  # ④ DSL 无事件路径 = 设计决定（非缺陷）
  miss=""
  grep -q "不补发射" "$AMEND" || miss="${miss}amendment 缺「不补发射」；"
  # ⚠️ 数**矩阵行**（`| DSL ...`）里的「非缺陷」标注数（≥3 = 三行「否」都标了）。
  #    只判「文件里出现过非缺陷」太弱 ⇒ 删掉矩阵里的标注仍会绿（假阴性）。
  local n_am n_dsl
  n_am="$(grep -c '| DSL .*非缺陷' "$AMEND" 2>/dev/null || echo 0)"
  n_dsl="$(grep -c '| DSL .*非缺陷' "$DSL" 2>/dev/null || echo 0)"
  [ "$n_am" -ge 3 ] || miss="${miss}amendment 矩阵的「否」三行未标「非缺陷」（实得 ${n_am}）；"
  [ "$n_dsl" -ge 3 ] || miss="${miss}dsl.md 矩阵的「否」三行未标「非缺陷」（实得 ${n_dsl}）；"
  if [ -z "$miss" ]; then
    ok "④ 「DSL 无事件路径」已登记为设计决定（非缺陷）"
  else
    bad "④ 「DSL 无事件路径」仍被读成待补缺口：${miss}"
  fi

  # ⑤ 闸口已落地 ⇒ 不得把「当前零保证 / 当前零 redaction」写成现状
  viol=""
  for f in "$AMEND" "$DSL" "$SPEC_D1"; do
    for pat in "当前零保证" "当前流式路径不执行任何 redaction"; do
      if ! marked_only "$f" "$pat"; then
        viol="${viol}${f}:«${pat}»; "
      fi
    done
  done
  if [ -z "$viol" ]; then
    ok "⑤ 闸口已落地 ⇒ 旧「零保证」表述只出现在带订正标记的行上"
  else
    bad "⑤ 旧「零保证」表述仍被写成现状：${viol}"
  fi

  # ⑥ Evidence Gate 真实结论已登记
  if grep -q "0.383" "$ADR0074" && grep -q "FAIL" "$ADR0074"; then
    ok "⑥ ADR-0074 已登记真实测量结论（parse_valid 38% ⇒ FAIL）"
  else
    bad "⑥ ADR-0074 未登记真实测量结论（0.383 / FAIL）"
  fi

  echo
  if [ "$errors" -gt 0 ]; then
    echo "判据 $checks 条 / 漂移 $errors 项"
    return 1
  fi
  echo "判据 $checks 条 / 漂移 0 项"
  return 0
}

self_test() {
  local target="$AMEND"
  local backup
  backup="$(mktemp -d "${TMPDIR:-/tmp/opencode}/contract-consistency.XXXXXX")"
  cp -p "$target" "$backup/amend"
  restore() { cp -p "$backup/amend" "$target" 2>/dev/null || true; rm -rf "$backup"; }
  trap restore EXIT

  local mutants=0 red=0 control_green=0

  echo "-- 对照（no-op 变异）：必须保持绿 --"
  if run_checks >/dev/null 2>&1; then
    echo "  OK 未变异时保持绿"
    control_green=1
  else
    echo "  NG 未变异却判红"
  fi

  # 突变体 1：把 D4 标题的订正标记删掉 ⇒ 判据 ⑤ 红
  echo "-- 突变体 1：删掉 D4 标题的「已订正」标记 ⇒ 判据 ⑤ 命中 --"
  cp -p "$backup/amend" "$target"
  python3 - "$target" <<'PYMUT'
import sys, pathlib
p = pathlib.Path(sys.argv[1]); s = p.read_text(encoding='utf-8')
old = "| F6 | 流式脱敏 | ~~**当前零保证**~~"
new = "| F6 | 流式脱敏 | **当前零保证**"
assert old in s, "mutant1 anchor missing"
p.write_text(s.replace(old, new, 1), encoding='utf-8')
PYMUT
  if run_checks >/dev/null 2>&1; then
    echo "  NG 未变红 -- 判据 ⑤ 失效"
  else
    echo "  OK 变红（判据 ⑤ 命中）"
    red=$((red + 1))
  fi
  mutants=$((mutants + 1))

  # 突变体 2：把「非缺陷」标注删掉 ⇒ 判据 ④ 红
  echo "-- 突变体 2：删掉 D3 决策里的「非缺陷」标注 ⇒ 判据 ④ 命中 --"
  cp -p "$backup/amend" "$target"
  python3 - "$target" <<'PYMUT'
import sys, pathlib
p = pathlib.Path(sys.argv[1]); s = p.read_text(encoding='utf-8')
# 删掉 D3 矩阵三行的「非缺陷」标注（dsl.md 保留）⇒ 判据 ④ 的**矩阵行计数**必须能抓到
before = s.count("（设计决定，**非缺陷**）")
assert before >= 1, "mutant2 anchor missing"
s = s.replace("（设计决定，**非缺陷**）", "（设计决定）")
p.write_text(s, encoding='utf-8')
PYMUT
  if run_checks >/dev/null 2>&1; then
    echo "  NG 未变红 -- 判据 ④ 失效"
  else
    echo "  OK 变红（判据 ④ 命中）"
    red=$((red + 1))
  fi
  mutants=$((mutants + 1))

  restore
  trap - EXIT

  echo
  echo "突变体 $mutants 个 / 实测变红 $red 个 / 空变异对照绿 $control_green"
  if [ "$red" -eq "$mutants" ] && [ "$control_green" -eq 1 ]; then
    echo "OK 全部突变体均变红，且空变异对照保持绿"
    return 0
  fi
  echo "NG 突变体自检未通过"
  return 1
}

case "${1:-}" in
  --self-test) self_test; exit $? ;;
  "") : ;;
  *) echo "用法: $0 [--self-test]" >&2; exit 2 ;;
esac

run_checks
