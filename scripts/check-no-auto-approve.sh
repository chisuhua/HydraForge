#!/usr/bin/env bash
# scripts/check-no-auto-approve.sh
# 功能描述：ADR-0098 D4/V4 —— 全局默认审批面**无逃生口**静态守卫。
# 判定口径（ADR-0098 V4 自洽版）：
#   - 扫描面 = **白名单**（源码 / env / 配置解析面），**排除**文档与守卫脚本自身
#     ⇒ 避免「守卫 grep 命中自己」的**自匹配死判据**（不可满足的判据等于没有判据）。
#   - `make_test_auto_callback` 按**调用点计数**（定义处 src/common/policy/approval_callbacks.* 不计调用）
#     ⇒ 否则与「定义仍在 src」自相矛盾；**注释行不算调用点**（说明性注释提到夹具名是允许的）。
#   - `tests/` 与 `examples/*/tests/` 是**测试面**（允许出现测试夹具），不在扫描面内；
#     `examples/` 的非测试面纳入扫描（覆盖 AC-B7 的「非测试面调用点 = 0」）。
# 用法：bash scripts/check-no-auto-approve.sh   （rc=0 ⇒ 通过）
set -uo pipefail

ROOT="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/.." && pwd -P)"
GUARD_NAME="check-no-auto-approve.sh"

# 扫描目录（白名单）：源码 / env / 配置解析面
SCAN_DIRS=(src pdk include scripts tools examples)

# ⚠ **--exclude 必须排在所有 --include 之后**（GNU grep：同类选项后者覆盖前者）。
GREP_OPTS=(
  --binary-files=without-match
  --include='*.h'
  --include='*.hpp'
  --include='*.cpp'
  --include='*.cc'
  --include='*.py'
  --include='*.sh'
  --include='*.json'
  --include='*.yaml'
  --include='*.yml'
  --include='*.toml'
  --include='*.ini'
  --include='*.txt'
  --exclude='*.md'
  --exclude-dir=tests
  --exclude-dir=build
  --exclude-dir=build-test
  --exclude-dir=.git
  --exclude="$GUARD_NAME"
)

fail=0

# 扫描并**剔除注释**（注释独占行 + 行尾 // 注释）⇒ 只保留可执行代码行。
# ⚠ 判据是「**调用点**」：说明性注释里提到夹具名不构成调用点（ADR-0098 V4「调用点计数」）。
scan_hits() {  # scan_hits <ERE pattern> <dir>
  grep -rnE "${GREP_OPTS[@]}" -- "$1" "$2" 2>/dev/null | awk '
    {
      idx1 = index($0, ":"); rest = substr($0, idx1 + 1);
      idx2 = index(rest, ":"); content = substr(rest, idx2 + 1);
      sub(/\/\/.*$/, "", content);                 # 去行尾 // 注释
      if (content ~ /^[[:space:]]*(\/\/|\*|\/\*|#)/) next;  # 注释独占行
      if (content ~ /^[[:space:]]*$/) next;                  # 空行
      print $0;
    }'
}

report() {  # report <label> <count> <hits>
  printf '%s: %s\n' "$1" "$2"
  if [ "$2" -ne 0 ]; then
    fail=1
    echo "$3" | head -5
  fi
}

count_pattern() {  # count_pattern <ERE pattern> <label>
  local pattern="$1" label="$2" n=0 d hits
  for d in "${SCAN_DIRS[@]}"; do
    [ -d "$ROOT/$d" ] || continue
    hits=$(scan_hits "$pattern" "$ROOT/$d")
    n=$((n + $(printf '%s' "$hits" | grep -c . )))
  done
  report "$label" "$n" "$(printf '%s' "$hits")"
}

# ① 非测试面 make_test_auto_callback(true) **调用点** = 0（定义处不计调用）
calls=0
hits=""
for d in src pdk include examples; do
  [ -d "$ROOT/$d" ] || continue
  h=$(scan_hits "make_test_auto_callback\(true\)" "$ROOT/$d" \
      | grep -v "src/common/policy/approval_callbacks")
  hits="$hits$h
"
  calls=$((calls + $(printf '%s' "$h" | grep -c . )))
done
report "non-test make_test_auto_callback(true) call sites" "$calls" "$hits"

# ② src/core/engine.cpp 内零命中（默认面收口点；注释不算调用）
eng=$(scan_hits "make_test_auto_callback" "$ROOT/src/core/engine.cpp" | grep -c .)
report "src/core/engine.cpp make_test_auto_callback" "${eng:-0}" \
       "$(scan_hits "make_test_auto_callback" "$ROOT/src/core/engine.cpp")"

# ③ 无 AUTO_APPROVE 形态环境变量 / 配置键
count_pattern "AUTO_APPROVE" "AUTO_APPROVE-shaped"

# ④ 无 auto_approve / uncensored 形态开关
count_pattern "auto_approve|uncensored" "auto_approve|uncensored-shaped"

if [ "$fail" -eq 0 ]; then
  echo "OK: ADR-0098 V4 守卫通过（非测试面无自动批准入口 / 无逃生口）"
else
  echo "FAIL: ADR-0098 V4 守卫未通过（见上方命中）" >&2
fi
exit "$fail"
