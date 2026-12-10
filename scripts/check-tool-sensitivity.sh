#!/usr/bin/env bash
# scripts/check-tool-sensitivity.sh — 「能产流（真流式生产者）但未声明敏感性」的守卫
#
# 决策来源：openspec/changes/2026-12-10-stream-sensitive-tool-classification
#           （design D5-1；父决策 ADR-0072 v1.1 amendment §D4）
# 触发：ctest housekeeping_tool_sensitivity
#
# 判据（1 条）：
#   每一个 **contextual 工具注册**（`register_tool_function_contextual(...)` 的生产调用点）的
#   `ToolMetadata` 块内 MUST 出现 `sensitive_output`（显式 true 或 false 都要写出来）。
#
# ⚠️ **本守卫的覆盖边界（不要越界宣称）**：
#   · 它只覆盖 **contextual（真流式生产者）** 的注册点。
#   · **不覆盖** V1 切片回放路径 —— 任何工具经 `stream: true` 节点都会把结果切片写出
#     （生效 spec `openspec/specs/adr-0072-stream-runtime` 明文）。那条外发面由
#     `adr-0072-d1-stream-redaction` 的闸口负责，不在本守卫范围。
#   · 「未声明 ⇒ 按敏感处理」的 fail-safe 由 `classify_tool_sensitivity()` 实现，与本守卫互补：
#     本守卫保证「作者必须表态」，函数保证「不表态时的默认姿态是敏感」。
#
# 用法：
#   bash scripts/check-tool-sensitivity.sh              # 检查，违规 exit 1
#   bash scripts/check-tool-sensitivity.sh --self-test   # 突变体自检（会改源文件，结束后还原）
#
# 退出码：0 = 全绿；1 = 有违规 / 自检未通过；2 = 环境或用法错误。

set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 2

# ── 排除清单（不写会恒红：这些行不是「生产注册」） ───────────────────────────
#   · 定义：src/common/tools/registry.cpp（ToolRegistry::register_tool_function_contextual 的实现）
#   · 转发：src/common/tools/secure_tool_registry.cpp（委托给上面那个）
#   · 接口：include/**（虚函数声明）
#   · 测试：tests/**（fixture 里的假注册）
EXCLUDE_RE='^(src/common/tools/registry\.cpp|src/common/tools/secure_tool_registry\.cpp|include/|tests/|examples/)'

errors=0
checks=0

run_checks() {
  errors=0
  checks=0
  echo "工具输出敏感性守卫（contextual 注册点必须显式声明）"

  # 用 python 做括号配对定位 metadata 块（grep 窗口法会漏/误伤）
  python3 - "$EXCLUDE_RE" <<'PY'
import os, re, sys

exclude_re = re.compile(sys.argv[1])
ROOTS = ("src", "pdk")
HITS = []

def iter_sources():
    for root in ROOTS:
        for dirpath, _dirnames, filenames in os.walk(root):
            for fn in filenames:
                if fn.endswith((".cpp", ".cc", ".cxx")):
                    p = os.path.join(dirpath, fn)
                    if exclude_re.match(p):
                        continue
                    yield p

CALL = "register_tool_function_contextual"

def find_block_bounds(text, start):
    """从调用点起，找到第一个 `ToolMetadata{` 的匹配 `}` —— 返回 (open_idx, close_idx)。"""
    i = text.find("ToolMetadata", start)
    if i < 0:
        return None
    # 允许 `::agenticdsl::ToolMetadata{`
    brace = text.find("{", i)
    if brace < 0:
        return None
    depth = 0
    for j in range(brace, len(text)):
        c = text[j]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return (brace, j)
    return None

for path in iter_sources():
    text = open(path, encoding="utf-8", errors="replace").read()
    for m in re.finditer(re.escape(CALL) + r"\s*\(", text):
        line = text.count("\n", 0, m.start()) + 1
        bounds = find_block_bounds(text, m.end())
        if bounds is None:
            HITS.append((path, line, "找不到 ToolMetadata 块（无法判定）"))
            continue
        block = text[bounds[0]:bounds[1] + 1]
        if "sensitive_output" not in block:
            HITS.append((path, line, "metadata 块内未出现 sensitive_output"))

if HITS:
    print(f"  ✗ 判据 ① 有 {len(HITS)} 个 contextual 注册点未声明敏感性：")
    for path, line, why in HITS:
        print(f"      {path}:{line} — {why}")
    sys.exit(1)
print("  ✓ 判据 ① 每个 contextual 注册点的 metadata 块内都显式声明了 sensitive_output")
sys.exit(0)
PY
  local rc=$?
  checks=$((checks + 1))
  if [ "$rc" -ne 0 ]; then
    errors=$((errors + 1))
  fi

  echo
  if [ "$errors" -gt 0 ]; then
    echo "判据 $checks 条 / 违规 $errors 项"
    return 1
  fi
  echo "判据 $checks 条 / 违规 0 项"
  return 0
}

self_test() {
  local target="pdk/shell_tools/src/pdk_entry.cpp"
  local backup
  backup="$(mktemp "${TMPDIR:-/tmp/opencode}/tool-sensitivity.XXXXXX")"
  cp -p "$target" "$backup"
  trap 'cp -p "'"$backup"'" "'"$target"' 2>/dev/null; rm -f "'"$backup"'"' EXIT

  local mutants=0 red=0 control_green=0

  # 空变异对照：未改动时必须绿（否则「恒红」也能满足门槛）
  echo "── 对照（no-op 变异）：必须保持绿 ──"
  if run_checks >/dev/null 2>&1; then
    echo "  ✓ 未变异时保持绿（自检非恒红）"
    control_green=1
  else
    echo "  ✗ 未变异却判红 —— 基线本身不绿"
  fi

  # 突变体 1：删掉 shell/exec 的显式声明
  echo "── 突变体 1：删掉 shell/exec 的 sensitive_output 行 ──"
  cp -p "$backup" "$target"
  perl -0pi -e 's/\n *\/\/ 输出敏感性（change 2026-12-10-stream-sensitive-tool-classification）：\n *(?:\/\/.*\n *)*, \.sensitive_output = true\n//' "$target"
  if run_checks >/dev/null 2>&1; then
    echo "  ✗ 未变红 —— 判据失效"
  else
    echo "  ✓ 变红（判据 ① 命中）"
    red=$((red + 1))
  fi
  mutants=$((mutants + 1))

  # 突变体 2：声明写到 metadata 块**外**（测「块内」判据的实际强度）
  echo "── 突变体 2：把声明挪到 metadata 块外（lambda 之后） ──"
  cp -p "$backup" "$target"
  perl -0pi -e 's/\n *, \.sensitive_output = true\n/\n/' "$target"
  printf '\n// __MUTANT__: 下面这行在 metadata 块外，不应满足判据\nstatic constexpr bool g_mutant_sensitive_output = true;\n' >> "$target"
  if run_checks >/dev/null 2>&1; then
    echo "  ✗ 未变红 —— 「块内」判据不生效（只做全文 grep 会造成假绿）"
  else
    echo "  ✓ 变红（证明判据是「块内」而非全文 grep）"
    red=$((red + 1))
  fi
  mutants=$((mutants + 1))

  cp -p "$backup" "$target"
  trap - EXIT
  rm -f "$backup"

  echo
  echo "突变体 $mutants 个 / 实测变红 $red 个 / 空变异对照绿 $control_green"
  if [ "$red" -eq "$mutants" ] && [ "$control_green" -eq 1 ]; then
    echo "✓ 全部突变体均变红，且空变异对照保持绿（判据非空断言 + 自检非恒红）"
    return 0
  fi
  echo "✗ 突变体自检未通过"
  return 1
}

case "${1:-}" in
  --self-test) self_test; exit $? ;;
  "") : ;;
  *) echo "用法: $0 [--self-test]" >&2; exit 2 ;;
esac

run_checks
