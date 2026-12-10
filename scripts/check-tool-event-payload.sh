#!/usr/bin/env bash
# scripts/check-tool-event-payload.sh — `tool.execution.*` 的 `session_id` **唯一位置 = meta** 的守卫
#
# 决策来源：openspec/changes/2026-12-10-tool-event-payload-unification（工作项 ①）
#           父决策 ADR-0068 §决策 4（`session_id ∈ meta`）
# 触发：ctest housekeeping_tool_event_payload
#
# 判据（3 条）：
#   ① agent 回路的发射 helper 不得把 session_id 写进 args
#   ② Coordinator 的发射 helper 不得把 session_id 写进 args
#   ③ OTel exporter 的 `tool.execution.*` 分支内 MUST 只读 meta（**不得**保留 args 回退）；
#      其他事件族读 args 是正确的（判据按族限定，不能一刀切）
#
# 用法：
#   bash scripts/check-tool-event-payload.sh              # 检查，违规 exit 1
#   bash scripts/check-tool-event-payload.sh --self-test  # 突变体自检（会改源文件，结束后还原）
#
# 退出码：0 = 全绿；1 = 有违规 / 自检未通过；2 = 环境或用法错误。

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 2

AGENT_EMIT="include/agenticdsl/tools/tool_call_executor.h"
COORD_EMIT="src/common/tools/tool_coordinator.cpp"
OTEL="src/common/observability/otel_exporter.cpp"
HELPER="scripts/_check_tool_event_payload_impl.py"

errors=0
checks=0

ok()  { checks=$((checks + 1)); printf '  OK %s\n' "$1"; }
bad() { checks=$((checks + 1)); errors=$((errors + 1)); printf '  NG %s\n' "$1"; }

run_checks() {
  errors=0
  checks=0
  echo "tool.execution 事件 payload 形状守卫（session_id 唯一位置 = meta）"

  # ① agent 回路：args 侧不得有 session_id
  if grep -q 'args\["session_id"\]' "$AGENT_EMIT" 2>/dev/null; then
    bad "① agent 回路仍把 session_id 写进 args（应只在 meta）"
    grep -n 'args\["session_id"\]' "$AGENT_EMIT" | sed 's/^/      /'
  else
    ok "① agent 回路的 args 侧无 session_id"
  fi

  # ② Coordinator：args 侧不得有 session_id
  if grep -q 'args\["session_id"\]' "$COORD_EMIT" 2>/dev/null; then
    bad "② Coordinator 仍把 session_id 写进 args（应只在 meta）"
    grep -n 'args\["session_id"\]' "$COORD_EMIT" | sed 's/^/      /'
  else
    ok "② Coordinator 的 args 侧无 session_id"
  fi

  # ③ exporter 的族分流（语义检查交给 python helper）
  local report
  report="$(python3 "$HELPER" "$OTEL" 2>/dev/null || echo UNKNOWN)"
  case "$report" in
    OK) ok "③ exporter 按族分流：tool.execution.* 只读 meta，其他族读 args" ;;
    NO_SPLIT) bad "③ exporter 未按事件族分流（缺 is_tool_execution 判定）" ;;
    NO_BLOCK) bad "③ exporter 的 is_tool_execution 分支无法解析" ;;
    ARGS_IN_TOOL_BLOCK) bad "③ exporter 的 tool.execution.* 分支内仍读 args（不得保留 args 回退）" ;;
    NO_META_READ) bad "③ exporter 的 tool.execution.* 分支未从 meta 读 session_id" ;;
    NO_OTHER_FAMILY_READ) bad "③ exporter 未读其他事件族的 args session_id（llm.response 等族会丢 session_id）" ;;
    *) bad "③ exporter 检查失败（$report）" ;;
  esac

  echo
  if [ "$errors" -gt 0 ]; then
    echo "判据 $checks 条 / 违规 $errors 项"
    return 1
  fi
  echo "判据 $checks 条 / 违规 0 项"
  return 0
}

self_test() {
  local backup
  backup="$(mktemp -d "${TMPDIR:-/tmp/opencode}/tool-event-payload.XXXXXX")"
  cp -p "$AGENT_EMIT" "$backup/agent"
  cp -p "$OTEL" "$backup/otel"
  restore_files() {
    cp -p "$backup/agent" "$AGENT_EMIT" 2>/dev/null || true
    cp -p "$backup/otel" "$OTEL" 2>/dev/null || true
    rm -rf "$backup"
  }
  trap restore_files EXIT

  local mutants=0 red=0 control_green=0

  echo "-- 对照（no-op 变异）：必须保持绿 --"
  if run_checks >/dev/null 2>&1; then
    echo "  OK 未变异时保持绿（自检非恒红）"
    control_green=1
  else
    echo "  NG 未变异却判红 —— 基线本身不绿"
  fi

  echo "-- 突变体 1：agent 回路把 session_id 放回 args --"
  cp -p "$backup/agent" "$AGENT_EMIT"
  python3 "$HELPER" --mutate-agent "$AGENT_EMIT"
  if run_checks >/dev/null 2>&1; then
    echo "  NG 未变红 -- 判据失效"
  else
    echo "  OK 变红（判据 ① 命中）"
    red=$((red + 1))
  fi
  mutants=$((mutants + 1))

  echo "-- 突变体 2：exporter 在 tool.execution.* 分支内保留 args 回退 --"
  cp -p "$backup/otel" "$OTEL"
  python3 "$HELPER" --mutate-otel "$OTEL"
  if run_checks >/dev/null 2>&1; then
    echo "  NG 未变红 -- 判据失效"
  else
    echo "  OK 变红（判据 ③ 命中）"
    red=$((red + 1))
  fi
  mutants=$((mutants + 1))

  restore_files
  trap - EXIT

  echo
  echo "突变体 $mutants 个 / 实测变红 $red 个 / 空变异对照绿 $control_green"
  if [ "$red" -eq "$mutants" ] && [ "$control_green" -eq 1 ]; then
    echo "OK 全部突变体均变红，且空变异对照保持绿（判据非空断言 + 自检非恒红）"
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
