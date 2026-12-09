#!/usr/bin/env bash
# scripts/check-adr0072-d1-scope.sh — ADR-0072 §D1 scope 收敛的**文本层**守卫
#
# 决策来源：docs/adr/adr-0072-amendment-d1-scope.md（D1–D6）
# 触发：ctest housekeeping_adr0072_d1_scope（tests/CMakeLists.txt）
#
# ⚠️ **分层职责（不要越界宣称）**：
#   · 本脚本 = **文本层**：判据可机判，但只覆盖「文本形态」（词法 + 标记）。
#   · **语义层**在 tests/test_tool_result_value_semantics.cpp（编译期可拷贝 + 拷贝独立性 +
#     JSON round-trip）。两层各有职责、缺一不可：
#     – `std::unique_ptr` 成员 ⇒ 语义层（编译失败）红，文本层也红；
#     – `std::shared_ptr` 成员 ⇒ 语义层**不红**（它可拷贝）⇒ 只能靠文本层判据 ①。
#   ⇒ 「文本层单独不够」这一点由 --self-test 的突变体实测证明。
#
# 判据（9 条）：
#   ① src/core/types/tool_result.h 不得出现 shared_ptr / unique_ptr / IStreamHandle
#   ② 全仓不得出现 ToolStreamHandle（防半成品命名复活）
#   ③ itool_hook_registry.h 的 apply_post_hooks 四行签名逐字未变（值语义不动）
#   ④ ADR-0072 §D1 含「不采用」且其 amendment 指针指向的文件存在
#   ⑤ ADR-0060 中每一处 stream_handle 提及必须带否定词（不得/不采用/禁止）
#      ⚠️ 判据是「带否定词」不是「字面量不存在」——否定句自然含该词
#   ⑥ 旧事件名 tool.execution.stream.chunk 每次出现必须带取代标记
#      ⚠️ 判据是「带标记」不是「字面量为零」——ADR-0072 有一处有意的历史说明
#   ⑦ ADR-0072 §影响范围 的旧 stream_handle 路径标注必须带订正标记
#   ⑧ ADR-0068 的 tool.execution.update 行必须把 session_id 写进 payload 栏
#   ⑨ docs/specs/dsl.md 必须写明「当前流式路径不执行任何 redaction」
#      （防把「目标契约」写成「当前保证」）
#
# 用法：
#   bash scripts/check-adr0072-d1-scope.sh            # 判据检查，违规 exit 1
#   bash scripts/check-adr0072-d1-scope.sh --self-test # 注入 ≥5 种突变体，逐个必须变红后还原
#
# 退出码：0 = 全绿；1 = 有违规；2 = 环境/用法错误。

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 2

AMENDMENT="docs/adr/adr-0072-amendment-d1-scope.md"
ADR0072="docs/adr/adr-0072-dsl-node-extensions.md"
ADR0060="docs/adr/adr-0060-agent-composition.md"
ADR0068="docs/adr/adr-0068-event-emission-contract.md"
DSL_SPEC="docs/specs/dsl.md"
HOOK_HDR="include/agenticdsl/contract/itool_hook_registry.h"
TOOL_RESULT_HDR="src/core/types/tool_result.h"

errors=0
checks_run=0

ok()   { checks_run=$((checks_run+1)); printf '  ✓ %s\n' "$1"; }
bad()  { checks_run=$((checks_run+1)); errors=$((errors+1)); printf '  ✗ %s\n' "$1"; }

# ── ① tool_result.h 不得承载指针式所有权成员 ───────────────────────────────
check_no_pointer_members() {
  local hits
  hits="$(grep -nE 'shared_ptr|unique_ptr|IStreamHandle' "$TOOL_RESULT_HDR" 2>/dev/null || true)"
  if [ -z "$hits" ]; then
    ok "① tool_result.h 无指针式所有权成员"
  else
    bad "① tool_result.h 出现指针式所有权成员（终态值信封被破坏）:"
    printf '%s\n' "$hits" | sed 's/^/      /'
  fi
}

# ── ② 全仓无 ToolStreamHandle ──────────────────────────────────────────────
check_no_toolstreamhandle() {
  local hits
  # 只扫生产/契约代码：半成品类只可能落在那里；测试侧的同名 mock 不构成「复活」。
  # ⚠️ 刻意**不**扫 tests/ —— 否则连「本守卫自己的说明文字」都会把它判红。
  hits="$(grep -rn 'ToolStreamHandle' src/ include/ pdk/ 2>/dev/null || true)"
  if [ -z "$hits" ]; then
    ok "② 生产/契约代码无 ToolStreamHandle 命名"
  else
    bad "② 生产/契约代码出现 ToolStreamHandle（半成品命名复活）:"
    printf '%s\n' "$hits" | sed 's/^/      /'
  fi
}

# ── ③ apply_post_hooks 签名逐字未变 ────────────────────────────────────────
check_post_hook_signature() {
  local expected
  expected="  virtual ToolResult apply_post_hooks(
      const ToolMetadata& meta,
      const ToolCallContext& ctx,
      ToolResult result,
      std::vector<std::string>& warnings) const = 0;"
  if grep -qF "$expected" "$HOOK_HDR" 2>/dev/null; then
    ok "③ apply_post_hooks 签名逐字未变（ToolResult 值语义未被改动）"
  else
    bad "③ apply_post_hooks 签名已变（D1 前提：ToolResult 按值传递）"
  fi
}

# ── ④ ADR-0072 §D1 含「不采用」+ amendment 锚点有效 ───────────────────────
check_d1_not_adopted() {
  if ! grep -q '不采用' "$ADR0072" 2>/dev/null; then
    bad "④ ADR-0072 未出现「不采用」字样（D1 scope 收敛的标记缺失）"
    return
  fi
  if [ ! -f "$AMENDMENT" ]; then
    bad "④ amendment 文件缺失：$AMENDMENT"
    return
  fi
  local amend_name
  amend_name="$(basename "$AMENDMENT")"
  if grep -qF "$amend_name" "$ADR0072" 2>/dev/null; then
    ok "④ ADR-0072 含「不采用」且 amendment 指针有效（$amend_name）"
  else
    bad "④ ADR-0072 未指向 amendment（$amend_name）—— 指针悬空"
  fi
}

# ── ⑤ ADR-0060 每处 stream_handle 提及必须带否定词 ─────────────────────────
check_adr0060_negations() {
  local violations=""
  local line
  while IFS= read -r line; do
    case "$line" in
      *不得*|*不采用*|*禁止*) : ;;
      *) violations="${violations}${line}"$'\n' ;;
    esac
  done < <(grep -n 'stream_handle' "$ADR0060" 2>/dev/null || true)
  if [ -z "$violations" ]; then
    ok "⑤ ADR-0060 的每处 stream_handle 提及都带否定词"
  else
    bad "⑤ ADR-0060 存在未加否定词的 stream_handle 提及（相反指令复活）:"
    printf '%s' "$violations" | sed 's/^/      /'
  fi
}

# ── ⑥ 旧事件名每次出现必须带取代标记（标记可在本行或后两行） ───────────────
check_superseded_markers() {
  local violations="" line next1 next2
  while IFS= read -r line; do
    next1="$(sed -n "$(( ${line%%:*} + 1 ))p" "$ADR0072" 2>/dev/null || true)"
    next2="$(sed -n "$(( ${line%%:*} + 2 ))p" "$ADR0072" 2>/dev/null || true)"
    case "${line}${next1}${next2}" in
      *已被取代*|*取代*|*superseded*|*Superseded*) : ;;
      *) violations="${violations}${line}"$'\n' ;;
    esac
  done < <(grep -n 'tool\.execution\.stream\.chunk' "$ADR0072" 2>/dev/null || true)
  if [ -z "$violations" ]; then
    ok "⑥ 旧事件名每次出现都带取代标记"
  else
    bad "⑥ 旧事件名出现处缺少取代标记:"
    printf '%s' "$violations" | sed 's/^/      /'
  fi
}

# ── ⑦ §影响范围 的旧路径标注必须带订正标记 ─────────────────────────────────
check_scope_path_marker() {
  # 只扫「## 影响范围」章节（§D1 的 as-designed 原文由 §D1 的指针覆盖，不在此判）
  local sec_line end_line line next1
  sec_line="$(grep -n '^## 影响范围' "$ADR0072" 2>/dev/null | head -1 | cut -d: -f1 || true)"
  if [ -z "$sec_line" ]; then
    bad "⑦ 未找到「## 影响范围」章节"
    return
  fi
  end_line="$(awk -v s="$sec_line" 'NR>s && /^## /{print NR; exit}' "$ADR0072")"
  [ -z "$end_line" ] && end_line=$(wc -l < "$ADR0072")
  line="$(awk -v s="$sec_line" -v e="$end_line" 'NR>s && NR<e && /common\/llm\/stream_handle/{print NR; exit}' "$ADR0072")"
  if [ -z "$line" ]; then
    ok "⑦ §影响范围 已无旧 stream_handle 路径标注"
    return
  fi
  next1="$(sed -n "$(( line + 1 ))p" "$ADR0072" 2>/dev/null || true)"
  case "$(sed -n "${line}p" "$ADR0072" 2>/dev/null || true)${next1}" in
    *实际*|*不存在*|*订正*) ok "⑦ §影响范围 的旧路径标注带订正标记" ;;
    *) bad "⑦ §影响范围 的旧路径标注缺少订正标记（line $line）" ;;
  esac
}

# ── ⑧ ADR-0068 的 update 行必须把 session_id 写进 payload 栏 ───────────────
check_payload_column() {
  local row
  row="$(grep -n '^| `tool\.execution\.update`' "$ADR0068" 2>/dev/null | head -1 || true)"
  if [ -z "$row" ]; then
    bad "⑧ ADR-0068 未找到 tool.execution.update 行"
    return
  fi
  # payload 栏 = 第 4 列（表头：| 主题 | 发射方 | 触发 | payload | 状态/投影 |）
  local payload_col
  payload_col="$(printf '%s\n' "$row" | awk -F'|' '{print $5}')"
  case "$payload_col" in
    *session_id*) ok "⑧ ADR-0068 的 update 行 payload 栏含 session_id" ;;
    *) bad "⑧ ADR-0068 的 update 行 payload 栏缺 session_id（两位置 + 缺省差异未登记）" ;;
  esac
}

# ── ⑨ dsl.md 必须写实现状（不得把目标契约写成当前保证） ────────────────────
check_current_state_wording() {
  if grep -q '当前流式路径不执行任何 redaction' "$DSL_SPEC" 2>/dev/null; then
    ok "⑨ dsl.md 写明「当前流式路径不执行任何 redaction」"
  else
    bad "⑨ dsl.md 未写明当前流式路径零 redaction（可能把目标契约当现状）"
  fi
}

run_checks() {
  check_no_pointer_members
  check_no_toolstreamhandle
  check_post_hook_signature
  check_d1_not_adopted
  check_adr0060_negations
  check_superseded_markers
  check_scope_path_marker
  check_payload_column
  check_current_state_wording
}

# ── 突变体自检：每个变异必须让判据变红，且事后还原 ────────────────────────
BACKUP=""
restore() {
  if [ -n "$BACKUP" ] && [ -d "$BACKUP" ]; then
    cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR" 2>/dev/null || true
    cp -p "$BACKUP/adr0072.md" "$ADR0072" 2>/dev/null || true
    cp -p "$BACKUP/adr0060.md" "$ADR0060" 2>/dev/null || true
    rm -rf "$BACKUP"
    BACKUP=""
  fi
}
trap restore EXIT

self_test() {
  BACKUP="$(mktemp -d "${TMPDIR:-/tmp/opencode}/adr0072-selftest.XXXXXX")"
  cp -p "$TOOL_RESULT_HDR" "$BACKUP/tool_result.h"
  cp -p "$ADR0072" "$BACKUP/adr0072.md"
  cp -p "$ADR0060" "$BACKUP/adr0060.md"

  local mutants=0
  local expected_red=0
  local control_green=0

  # ── 空变异对照（no-op）：必须**保持绿** ──
  #    否则「自检恒报变红」也满足 ≥4 ⇒ 自检本身失去判别力。
  run_checks >/dev/null 2>&1
  if [ "$errors" -eq 0 ]; then
    echo "── 对照（no-op 变异）：必须保持绿 ──"
    echo "  ✓ 未变异时保持绿（自检非恒红）"
    control_green=1
  else
    echo "── 对照（no-op 变异）：必须保持绿 ──"
    echo "  ✗ 未变异却判红 —— 基线本身不绿，先修基线"
  fi

  echo "── 突变体 1：tool_result.h 注入 std::unique_ptr 成员 ──"
  errors=0
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"
  perl -0pi -e 's/(struct ToolResult \{)/$1\n  std::unique_ptr<int> __mutant_ptr;/' "$TOOL_RESULT_HDR"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（文本层判据 ① 命中）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"

  echo "── 突变体 2：tool_result.h 注入 std::shared_ptr 成员 ──"
  errors=0
  perl -0pi -e 's/(struct ToolResult \{)/$1\n  std::shared_ptr<int> __mutant_shared;/' "$TOOL_RESULT_HDR"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（文本层判据 ① 命中；语义层不红 ⇒ 两层互补）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"

  echo "── 突变体 3：ADR-0060 恢复肯定句 ──"
  errors=0
  perl -0pi -e 's/如果未来需要 yield 式 API，\*\*不得\*\*在 `call_tool` 返回值上再加 `stream_handle` 一类字段 ——/如果未来需要 yield 式 API，可以在 `call_tool` 返回值上加 `stream_handle` 字段 ——/' "$ADR0060"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（判据 ⑤ 命中）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0060.md" "$ADR0060"

  echo "── 突变体 4：ADR-0072 旧事件名去掉取代标记 ──"
  errors=0
  perl -0pi -e 's/—— ⚠️ \*\*2026-12-09 订正\*\*：上段原文写的是//' "$ADR0072" 2>/dev/null || true
  perl -0pi -e 's/该事件名\*\*已被取代\*\*（从未实现），//' "$ADR0072"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（判据 ⑥ 命中）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0072.md" "$ADR0072"

  echo "── 突变体 5：删除 ADR-0072 的 amendment 指针 ──"
  errors=0
  sed -i 's|adr-0072-amendment-d1-scope\.md|adr-0072-amendment-GONE.md|g' "$ADR0072"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（判据 ④ 命中：指针悬空）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0072.md" "$ADR0072"

  restore
  trap - EXIT

  echo
  echo "突变体 $mutants 个 / 实测变红 $expected_red 个 / 空变异对照绿 $control_green"
  if [ "$expected_red" -ge 4 ] && [ "$expected_red" -eq "$mutants" ] && [ "$control_green" -eq 1 ]; then
    echo "✓ 全部突变体均变红，且空变异对照保持绿（判据非空断言 + 自检非恒红）"
    return 0
  fi
  echo "✗ 突变体自检未通过"
  return 1
}

if [ "${1:-}" = "--self-test" ]; then
  self_test
  exit $?
fi

echo "ADR-0072 §D1 scope 收敛守卫（文本层）"
run_checks
echo
if [ "$errors" -gt 0 ]; then
  echo "判据 $checks_run 条 / 违规 $errors 项"
  exit 1
fi
echo "判据 $checks_run 条 / 违规 0 项"
exit 0
