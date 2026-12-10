#!/usr/bin/env bash
# scripts/check-adr0072-d1-scope.sh — ADR-0072 §D1 scope 收敛的**文本层**守卫
#
# 决策来源：docs/adr/adr-0072-amendment-d1-scope.md（D1–D7）
# 触发：ctest housekeeping_adr0072_d1_scope（tests/CMakeLists.txt）
#
# ⚠️ **分层职责（不要越界宣称）**：
#   · 本脚本 = **文本层**：判据可机判，但只覆盖「文本形态」（词法 + 标记）。
#   · **语义层**在 tests/test_tool_result_value_semantics.cpp（编译期可拷贝 + 拷贝独立性 +
#     JSON round-trip + **成员类型白名单**）。两层各有职责、缺一不可：
#     – `std::unique_ptr` 成员 ⇒ 语义层（拷贝构造被删除 ⇒ 编译失败）红，文本层也红；
#     – `std::shared_ptr` 成员 ⇒ 语义层的**枚举式**白名单**不覆盖新增成员**
#       （C++ 无反射 ⇒ 白名单必须逐个枚举）⇒ 只能靠文本层判据 ① 兜住**任意**新增成员。
#   ⇒ 「两层各有职责」在这两格上分别是：语义层守「已枚举成员的**类型**」，
#     文本层守「头文件里**任何位置**出现智能指针」。
#
# 判据（11 条）：
#   ① src/core/types/tool_result.h 不得出现 shared_ptr / unique_ptr / IStreamHandle
#   ② 生产/契约代码（src/ include/ pdk/）不得出现 ToolStreamHandle（防半成品命名复活）
#   ③ itool_hook_registry.h 的 apply_post_hooks 四行签名逐字未变（值语义不动）
#   ④ ADR-0072 §D1 含「不采用」且其 amendment 指针指向的文件存在
#   ⑤ ADR-0060 中每一处 stream_handle 提及，其**前 ≤ 30 字**内必须带否定词
#      （不得 / 不采用 / 禁止 / 不可）—— 整行任意位置的否定词**不能**替这处提及代持
#   ⑥ 旧事件名 tool.execution.stream.chunk 每次出现，**同行或紧邻的下一行**必须带取代标记
#      （不是「字面量为零」——ADR-0072 有一处有意的历史说明）
#   ⑦ ADR-0072 §影响范围 的旧 stream_handle 路径标注必须带订正标记
#   ⑧ ADR-0068 的 **start / end / update 三行** payload 栏必须同时含 session_id +「两个位置」
#      +「省略 / 空串」缺省语义 + **「偏离 §决策 4」与「非被接受 / 已知偏差」标记**
#   ⑨ docs/specs/dsl.md 必须写明「当前流式路径不执行任何 redaction」
#      （防把「目标契约」写成「当前保证」）
#   ⑩ docs/ 不得出现「裸序号（①…④）+ 状态断言」的跨文档指代（B1：一律按名）
#   ⑪ docs/ 不得出现「只定契约边界 / 契约边界已定」（B2：D7 明令禁止）
#
# 用法：
#   bash scripts/check-adr0072-d1-scope.sh                  # 判据检查，违规 exit 1
#   bash scripts/check-adr0072-d1-scope.sh --self-test       # 文本突变体 + 空变异对照
#   bash scripts/check-adr0072-d1-scope.sh --self-test-compile  # 编译级突变体（需 build-test/）
#
# 退出码：0 = 全绿；1 = 有违规 / 自检未通过；2 = 环境或用法错误。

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
BUILD_DIR="${BUILD_DIR:-build-test}"

errors=0
checks_run=0

ok()  { checks_run=$((checks_run+1)); printf '  ✓ %s\n' "$1"; }
bad() { checks_run=$((checks_run+1)); errors=$((errors+1)); printf '  ✗ %s\n' "$1"; }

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

# ── ② 生产/契约代码无 ToolStreamHandle ─────────────────────────────────────
check_no_toolstreamhandle() {
  local hits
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
  local amend_name
  amend_name="$(basename "$AMENDMENT")"
  if ! grep -q '不采用' "$ADR0072" 2>/dev/null; then
    bad "④ ADR-0072 未出现「不采用」字样（D1 scope 收敛的标记缺失）"
    return
  fi
  if [ ! -f "$AMENDMENT" ]; then
    bad "④ amendment 文件缺失：$AMENDMENT"
    return
  fi
  if grep -qF "$amend_name" "$ADR0072" 2>/dev/null; then
    ok "④ ADR-0072 含「不采用」且 amendment 指针有效（$amend_name）"
  else
    bad "④ ADR-0072 未指向 amendment（$amend_name）—— 指针悬空"
  fi
}

# ── ⑤ ADR-0060 每处 stream_handle 提及「前 ≤ 30 字」内必须有否定词 ────────
check_adr0060_negations() {
  local violations="" line content prefix win
  while IFS= read -r line; do
    content="${line#*:}"
    prefix="${content%%stream_handle*}"
    win="${prefix: -30}"
    case "$win" in
      *不得*|*不采用*|*禁止*|*不可*) : ;;
      *) violations="${violations}${line}
" ;;
    esac
  done < <(grep -n 'stream_handle' "$ADR0060" 2>/dev/null || true)
  if [ -z "$violations" ]; then
    ok "⑤ ADR-0060 的每处 stream_handle 提及前 <=30 字内都有否定词"
  else
    bad "⑤ ADR-0060 存在未就近加否定词的 stream_handle 提及（相反指令复活）:"
    printf '%s' "$violations" | sed 's/^/      /'
  fi
}

# ── ⑥ 旧事件名每次出现必须带取代标记（同行或紧邻下一行）───────────────────
check_superseded_markers() {
  local violations="" line n cur next1
  while IFS= read -r line; do
    n="${line%%:*}"
    cur="${line#*:}"
    next1="$(sed -n "$(( n + 1 ))p" "$ADR0072" 2>/dev/null || true)"
    case "${cur}${next1}" in
      *已被取代*|*取代*|*superseded*|*Superseded*) : ;;
      *) violations="${violations}${line}
" ;;
    esac
  done < <(grep -n 'tool\.execution\.stream\.chunk' "$ADR0072" 2>/dev/null || true)
  if [ -z "$violations" ]; then
    ok "⑥ 旧事件名每次出现都带取代标记（同行或紧邻续行）"
  else
    bad "⑥ 旧事件名出现处缺少取代标记:"
    printf '%s' "$violations" | sed 's/^/      /'
  fi
}

# ── ⑦ §影响范围 的旧路径标注必须带订正标记 ─────────────────────────────────
check_scope_path_marker() {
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

# ── ⑧ ADR-0068 的 start / end / update 三行 payload 栏登记完整性 ────────────
# 收紧（critic 复审 S）：B4 要求 **start / end 也登记**，且决策要点是「偏离 §决策 4 /
# 非被接受的 schema」这个**标记**本身 —— 只查 update 一行、且不查标记 ⇒ 删掉标记半句仍绿。
check_payload_column() {
  local ev row payload_col miss="" rows_checked=0 appx_start
  # ⚠️ 只在「附录 A：Canonical Topic Registry」章节内查 —— 同名事件在 §决策 / 其它表里也有**引用行**
  #    （`:44` / `:92` 是别的表的行），`head -1` 会取错行 ⇒ 判据假红。
  appx_start="$(grep -n '^## 附录 A' "$ADR0068" 2>/dev/null | head -1 | cut -d: -f1 || true)"
  [ -z "$appx_start" ] && appx_start=1
  for ev in start end update; do
    row="$(awk -v s="$appx_start" 'NR>s && /^\| `tool\.execution\.'"$ev"'`/{print NR": "$0; exit}' "$ADR0068" 2>/dev/null || true)"
    if [ -z "$row" ]; then
      miss="${miss}缺 ${ev} 行；"
      continue
    fi
    rows_checked=$((rows_checked+1))
    # payload 栏 = 第 5 列（表头：| 主题 | Owner | 触发 | Payload 必填字段 | 状态 |）
    payload_col="$(printf '%s\n' "$row" | awk -F'|' '{print $5}')"
    case "$payload_col" in
      *session_id*) : ;;
      *) miss="${miss}${ev} 缺 session_id；" ;;
    esac
    case "$payload_col" in
      *两个位置*|*两位置*) : ;;
      *) miss="${miss}${ev} 未注明「两个位置」；" ;;
    esac
    case "$payload_col" in
      *省略*|*空串*) : ;;
      *) miss="${miss}${ev} 未注明「省略 / 空串」缺省语义；" ;;
    esac
    # 归一后的形态（2026-12-10，工作项 ①）：「两位置 + 已知偏差」形态**已消除** ⇒
    # 判据从「必须标偏离」改为「必须标**已归一**」+「唯一位置 = meta」+「空则省略键」。
    # ⚠️ 这是**语义升级后的判据**，不是放宽：反向形态（回到两位置）会让本判据变红。
    case "$payload_col" in
      *已归一*) : ;;
      *) miss="${miss}${ev} 未标「已归一」（防回退到两位置形态）；" ;;
    esac
    case "$payload_col" in
      *唯一位置*meta*|*meta*唯一位置*) : ;;
      *) miss="${miss}${ev} 未写「唯一位置 = meta」；" ;;
    esac
    case "$payload_col" in
      *省略*) : ;;
      *) miss="${miss}${ev} 未写「空则省略键」缺省语义；" ;;
    esac
  done
  if [ -z "$miss" ]; then
    ok "⑧ ADR-0068 的 start/end/update 三行 payload 栏登记完整（session_id + 已归一 + 唯一位置=meta + 空则省略键）"
  else
    bad "⑧ ADR-0068 的 payload 栏登记不完整（已查 ${rows_checked} 行）：${miss}"
  fi
}

# ── ⑩ 不得用裸序号跨文档指代 D1 的项（B1 的闭合必须可机判）─────────────────
# 反例（复审实测抓到的 3 处）：`（④ 未决 + Evidence Gate 未做）`。裸序号 + 状态断言
# 在任何一套排序下都可能指错项 ⇒ 一律按名。
check_no_bare_ordinal_claims() {
  local hits
  # 只查**裸**序号（前面没有「规范序」限定）—— 「规范序 ③ 未决」在本 amendment 内有唯一定义，属有效指代；
  # 跨文档的裸序号才是 B1 要禁的形态。
  hits="$(grep -rnE '(^|[^序])[①②③④][[:space:]]*(未决|只定契约边界|不采用|已被取代)' docs/ 2>/dev/null || true)"
  if [ -z "$hits" ]; then
    ok "⑩ docs/ 无「裸序号 + 状态断言」的跨文档指代"
  else
    bad "⑩ docs/ 出现裸序号状态断言（B1：改用名称）:"
    printf '%s\n' "$hits" | sed 's/^/      /'
  fi
}

# ── ⑪ 不得再出现「只定契约边界」（B2：D7 明令不得写「③ 的契约已定」）──────────
check_no_contract_boundary_claim() {
  local hits
  # 排除**禁令语境**（如 D7 自己那句「不得在任何文档写『契约已定』」）—— 否则判据把自己判红。
  hits="$(grep -rn '只定契约边界\|契约边界已定\|契约已定' docs/adr docs/specs docs/active-status.md 2>/dev/null \
    | grep -v '不得\|禁止\|MUST NOT' || true)"
  if [ -z "$hits" ]; then
    ok "⑪ docs/ 无「post-hook 契约边界已定」类断言"
  else
    bad "⑪ docs/ 出现「契约边界已定」类断言（D7 明令禁止）:"
    printf '%s\n' "$hits" | sed 's/^/      /'
  fi
}

# ── ⑨ dsl.md 必须写实现状（不得把目标契约写成当前保证）────────────────────
check_current_state_wording() {
  if grep -q '当前流式路径不执行任何 redaction' "$DSL_SPEC" 2>/dev/null; then
    ok "⑨ dsl.md 写明「当前流式路径不执行任何 redaction」"
  else
    bad "⑨ dsl.md 未写明当前流式路径零 redaction（可能把目标契约当现状）"
  fi
}

# ── ⑫ 「DSL 无事件路径」必须是**设计决定**，不是待修缺口 ─────────────────────────
# 决策来源：change 2026-12-11-dsl-no-event-path-decision（提案工作项 ②）。
# 为什么要有这条：D3 矩阵里的 ❌ 极易被后人读成「待补的覆盖面缺口」⇒ 反复重议。
# ⇒ 机器钉住「该路径应发事件吗 = 否（设计决定，非缺陷）」+ 理由 + dsl.md 同步。
check_no_event_path_decision() {
  local miss=""
  grep -q '该路径应发事件吗' "$AMENDMENT" 2>/dev/null || miss="${miss}amendment 矩阵缺「该路径应发事件吗」列；"
  # ⚠️ 必须数**矩阵行**（`| DSL ...`）里的标注数，而不是全文出现次数 ——
  #    全文还含 §附 残留表里的「（非缺陷）」⇒ 全文计数会掩盖「矩阵三行被删标注」这个回归。
  local n_am n_dsl
  n_am="$(grep -c '^| DSL .*非缺陷' "$AMENDMENT" 2>/dev/null || echo 0)"
  # ⚠️ dsl.md 的矩阵行**有缩进** ⇒ 不能锚定行首（锚定会恒得 0）
  n_dsl="$(grep -c '| DSL .*非缺陷' "$DSL_SPEC" 2>/dev/null || echo 0)"
  [ "$n_am" -ge 3 ] || miss="${miss}amendment 矩阵的「否」三行未标「非缺陷」（实得 ${n_am}）；"
  [ "$n_dsl" -ge 3 ] || miss="${miss}dsl.md 矩阵的「否」三行未标「非缺陷」（实得 ${n_dsl}）；"
  grep -q '单点发射' "$AMENDMENT" 2>/dev/null || miss="${miss}amendment 缺决策理由（单点发射）；"
  if [ -z "$miss" ]; then
    ok "⑫ 「DSL 无事件路径」已登记为设计决定（非缺陷）+ 理由 + dsl.md 同步"
  else
    bad "⑫ 「DSL 无事件路径」的决策登记不完整：${miss}"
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
  check_no_bare_ordinal_claims
  check_no_contract_boundary_claim
  check_no_event_path_decision
}

# ── 突变体自检 ─────────────────────────────────────────────────────────────
BACKUP=""
restore() {
  if [ -n "$BACKUP" ] && [ -d "$BACKUP" ]; then
    cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR" 2>/dev/null || true
    cp -p "$BACKUP/adr0072.md" "$ADR0072" 2>/dev/null || true
    cp -p "$BACKUP/adr0060.md" "$ADR0060" 2>/dev/null || true
    cp -p "$BACKUP/adr0068.md" "$ADR0068" 2>/dev/null || true
    rm -rf "$BACKUP"
    BACKUP=""
  fi
}
trap restore EXIT

self_test_text() {
  BACKUP="$(mktemp -d "${TMPDIR:-/tmp/opencode}/adr0072-selftest.XXXXXX")"
  cp -p "$TOOL_RESULT_HDR" "$BACKUP/tool_result.h"
  cp -p "$ADR0072" "$BACKUP/adr0072.md"
  cp -p "$ADR0060" "$BACKUP/adr0060.md"
  cp -p "$ADR0068" "$BACKUP/adr0068.md"
  cp -p "$AMENDMENT" "$BACKUP/amendment.md"

  local mutants=0 expected_red=0 control_green=0

  # 空变异对照：未变异时必须保持绿（否则「自检恒红」也能满足门槛 ⇒ 自检失去判别力）
  errors=0
  run_checks >/dev/null 2>&1
  echo "── 对照（no-op 变异）：必须保持绿 ──"
  if [ "$errors" -eq 0 ]; then
    echo "  ✓ 未变异时保持绿（自检非恒红）"
    control_green=1
  else
    echo "  ✗ 未变异却判红 —— 基线本身不绿，先修基线"
  fi

  echo "── 突变体 1：tool_result.h 注入 std::unique_ptr 成员 ──"
  errors=0
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"
  perl -0pi -e 's/(#include <nlohmann\/json.hpp>)/#include <memory>\n$1/' "$TOOL_RESULT_HDR"
  perl -0pi -e 's/(struct ToolResult \{)/$1\n  std::unique_ptr<int> __mutant_ptr;/' "$TOOL_RESULT_HDR"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（文本层判据 ① 命中）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"

  echo "── 突变体 2：tool_result.h 注入 std::shared_ptr 成员 ──"
  errors=0
  perl -0pi -e 's/(#include <nlohmann\/json.hpp>)/#include <memory>\n$1/' "$TOOL_RESULT_HDR"
  perl -0pi -e 's/(struct ToolResult \{)/$1\n  std::shared_ptr<int> __mutant_shared;/' "$TOOL_RESULT_HDR"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（文本层判据 ① 命中；⚠️ 语义层的枚举式白名单不覆盖新增成员 ⇒ 这一格靠文本层兜底）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"

  echo "── 突变体 3：ADR-0060 恢复肯定句 ──"
  errors=0
  perl -0pi -e 's/\*\*不得\*\*在 `call_tool` 返回值上再加 `stream_handle` 一类字段/可以在 `call_tool` 返回值上加 `stream_handle` 字段/' "$ADR0060"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（判据 ⑤ 命中）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0060.md" "$ADR0060"

  echo "── 突变体 4：ADR-0072 旧事件名去掉取代标记 ──"
  errors=0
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

  echo "-- 突变体 6：ADR-0068 payload 栏把「唯一位置 = meta」改回「两个位置」形态 --"
  errors=0
  cp -p "$BACKUP/adr0068.md" "$ADR0068"
  # 攻击的是**归一后**的形态：把「唯一位置 = `meta`」换成「两个位置」⇒
  # 判据 ⑧ 的「唯一位置 = meta」子判据必须红
  # （若判据还在查「偏离标记」，这里会假绿 ⇒ 突变体失去判别力）。
  perl -0pi -e 's/\*\*唯一位置 = `meta`\*\*/**两个位置**：agent 回路放 `args`，Coordinator 放 `meta`/g' "$ADR0068"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  OK 变红（判据 ⑧ 命中：唯一位置被改回两位置）"; expected_red=$((expected_red+1)); else echo "  NG 未变红 -- 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0068.md" "$ADR0068"

  echo "── 突变体 7：ADR-0072 注入「裸序号 + 状态断言」（③ 未决）⇒ 判据 ⑩ 命中 ──"
  errors=0
  cp -p "$BACKUP/adr0072.md" "$ADR0072"
  printf '\n（③ 未决）\n' >> "$ADR0072"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（判据 ⑩ 命中）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0072.md" "$ADR0072"

  echo "── 突变体 8：ADR-0072 注入「契约边界已定」（D7 明令禁止）⇒ 判据 ⑪ 命中 ──"
  errors=0
  cp -p "$BACKUP/adr0072.md" "$ADR0072"
  printf '\npost-hook 的契约边界已定。\n' >> "$ADR0072"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  ✓ 变红（判据 ⑪ 命中）"; expected_red=$((expected_red+1)); else echo "  ✗ 未变红 —— 判据失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0072.md" "$ADR0072"

  echo "-- 突变体 9：删掉 ADR-0068 的「已归一」标记 ⇒ 判据 ⑧ 的归一标记子判据命中 --"
  errors=0
  cp -p "$BACKUP/adr0068.md" "$ADR0068"
  # 攻击**归一后**的形态：删掉「已归一」⇒ 判据 ⑧ 必须红（防回退到两位置形态）。
  perl -0pi -e 's/\*\*2026-12-10 已归一\*\*//g' "$ADR0068"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  OK 变红（判据 ⑧ 命中：归一标记被删）"; expected_red=$((expected_red+1)); else echo "  NG 未变红 -- 判据 ⑧ 没覆盖到归一标记"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/adr0068.md" "$ADR0068"

  echo "-- 突变体 10：删掉 D3 决策里的「非缺陷」标注 ⇒ 判据 ⑫ 命中 --"
  errors=0
  cp -p "$BACKUP/amendment.md" "$AMENDMENT"
  perl -0pi -e 's/\*\*非缺陷\*\*/（设计决定）/g' "$AMENDMENT"
  run_checks >/dev/null 2>&1
  if [ "$errors" -gt 0 ]; then echo "  OK 变红（判据 ⑫ 命中：非缺陷标注被删）"; expected_red=$((expected_red+1)); else echo "  NG 未变红 -- 判据 ⑫ 失效"; fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/amendment.md" "$AMENDMENT"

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

self_test_compile() {
  # 编译级突变体：证明**语义层**（tests/test_tool_result_value_semantics.cpp）也有判别力。
  # 需已构建过 build-test/；缺失则跳过并如实说明。
  if [ ! -d "$BUILD_DIR" ]; then
    echo "SKIP: 未找到构建目录 $BUILD_DIR（先 cmake -S . -B $BUILD_DIR -DAGENTICDSL_BUILD_TESTS=ON）"
    return 0
  fi
  BACKUP="$(mktemp -d "${TMPDIR:-/tmp/opencode}/adr0072-compile.XXXXXX")"
  cp -p "$TOOL_RESULT_HDR" "$BACKUP/tool_result.h"

  local mutants=0 expected_red=0

  echo "── 编译级突变体 1：注入 std::unique_ptr 成员 ⇒ 拷贝构造被删除 ⇒ 构建失败 ──"
  perl -0pi -e 's/(#include <nlohmann\/json.hpp>)/#include <memory>\n$1/' "$TOOL_RESULT_HDR"
  perl -0pi -e 's/(struct ToolResult \{)/$1\n  std::unique_ptr<int> __mutant_ptr;/' "$TOOL_RESULT_HDR"
  if cmake --build "$BUILD_DIR" --target test_tool_result_value_semantics -- -k >/tmp/opencode/adr0072_mutant_build.log 2>&1; then
    echo "  ✗ 构建仍成功 —— 语义层无判别力"
  elif grep -q "use of deleted function" /tmp/opencode/adr0072_mutant_build.log; then
    echo "  ✓ 构建失败且原因是「拷贝构造被删除」（失败原因无歧义）"
    expected_red=$((expected_red+1))
  else
    echo "  ✗ 构建失败但原因不是拷贝构造被删除（见 /tmp/opencode/adr0072_mutant_build.log）"
  fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"

  # ⚠️ 必须用 \`-k\`：改成员类型会**先**弄坏别的 TU（event_builder.h 等）⇒ 默认「首个错误即停」
  #    会让本 TU 的白名单断言根本没被编译到 ⇒ 断言「无判别力」是假阴性。
  echo "── 编译级突变体 2：把已枚举成员 metadata 改成智能指针 ⇒ 白名单 static_assert 触发 ──"
  perl -0pi -e 's/std::optional<nlohmann::json> metadata;/std::shared_ptr<nlohmann::json> metadata;/' "$TOOL_RESULT_HDR"
  # ⚠️ **不能**靠 `cmake --build` 验这一条：改成员类型会先弄坏库本体（tool_result.cpp 等），
  #    而测试 TU **依赖该库** ⇒ make 根本不会去编它 ⇒ 白名单断言「无法被观察到」是**假阴性**。
  # ⇒ 改为**直接语法编译**含断言的那个 TU（-fsyntax-only，不需要链接、不需要库）。
  if [ ! -f "$BUILD_DIR/tests/CMakeFiles/test_tool_result_value_semantics.dir/flags.make" ]; then
    echo "  SKIP: 找不到 $BUILD_DIR 下的编译 flags（先构建一次 test_tool_result_value_semantics）"
    restore; trap - EXIT; return 0
  fi
  local inc flags
  inc="$(sed -n 's/^CXX_INCLUDES = //p' "$BUILD_DIR/tests/CMakeFiles/test_tool_result_value_semantics.dir/flags.make")"
  flags="$(sed -n 's/^CXX_FLAGS = //p' "$BUILD_DIR/tests/CMakeFiles/test_tool_result_value_semantics.dir/flags.make")"
  if g++ $flags $inc -fsyntax-only tests/test_tool_result_value_semantics.cpp \
      >/tmp/opencode/adr0072_mutant_build2.log 2>&1; then
    echo "  ✗ 语法编译仍成功 —— 成员类型白名单无判别力"
  elif grep -q "不得是智能指针" /tmp/opencode/adr0072_mutant_build2.log; then
    echo "  ✓ 语法编译失败且命中白名单 static_assert（「不得是智能指针」）"
    expected_red=$((expected_red+1))
  else
    echo "  ✗ 语法编译失败但未命中白名单断言（见 /tmp/opencode/adr0072_mutant_build2.log）"
  fi
  mutants=$((mutants+1))
  cp -p "$BACKUP/tool_result.h" "$TOOL_RESULT_HDR"

  restore
  trap - EXIT
  # ⚠️ 必须 touch 后再重建：自检期间头文件被突变过 ⇒ 若残留一个「按突变版编出来的」二进制，
  #    还原头之后该二进制与头**ABI 不一致** ⇒ 后续跑测试会 SIGSEGV（实测踩过）。
  touch "$TOOL_RESULT_HDR"
  cmake --build "$BUILD_DIR" --target test_tool_result_value_semantics >/dev/null 2>&1

  echo
  echo "编译级突变体 $mutants 个 / 实测变红 $expected_red 个"
  if [ "$expected_red" -eq "$mutants" ]; then
    echo "✓ 语义层对两类突变体均有判别力"
    return 0
  fi
  echo "✗ 编译级自检未通过"
  return 1
}

case "${1:-}" in
  --self-test)       self_test_text; exit $? ;;
  --self-test-compile) self_test_compile; exit $? ;;
  "") : ;;
  *) echo "用法: $0 [--self-test|--self-test-compile]" >&2; exit 2 ;;
esac

echo "ADR-0072 §D1 scope 收敛守卫（文本层）"
run_checks
echo
if [ "$errors" -gt 0 ]; then
  echo "判据 $checks_run 条 / 违规 $errors 项"
  exit 1
fi
echo "判据 $checks_run 条 / 违规 0 项"
exit 0
