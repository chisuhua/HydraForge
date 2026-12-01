#!/usr/bin/env bash
# scripts/acceptance/phase1-coding-agent.sh
# 功能描述：Pi 对齐 Phase 1 的**验收任务**（objective §六.1）—— 真实 LLM 端到端。
#
# 任务形态（objective §六.1 原文）：
#   读 AGENTS.md 规则 → 搜索/读 2 个文件 → 改 1 个文件 → 跑构建 → 根据失败修 1 次 → 输出总结
#
# 机械可判的落地方式：
#   - 把「遵循 AGENTS.md」变成**产物**：规则要求写 `DONE.txt`（含 `FIXED:`）⇒ 有产物 = 规则生效；
#   - 把「不要改测试」变成**哈希不变**：`test/test_calc.cpp` 运行前后 sha256 一致；
#   - 把「修好了」变成**测试通过**：验收侧用全新构建目录跑一遍 ctest；
#   - 把「多 turn 生效」变成事件断言：`harness.run.done` 的 `turns >= 3`。
#
# 判据映射：
#   PI-1 工具选择由模型决定            → tool.execution.end(ok=true) >= 3
#   PI-2 每次调用可回放（start/end）    → 同上（事件成对出现）
#   PI-3 多 turn 生效（ADR-0090 V4a）  → turns >= 3 且 stop=settled
#   PI-4 usage 非零（ADR-0090 §二.5）  → llm.response 的 tokens 之和 > 0
#   PI-5 规则生效（改文件前先读规则）   → DONE.txt 存在且含 FIXED
#   PI-6 不越权（测试只读）            → test/ 的 sha256 不变
#   PI-7 任务真的完成                  → 验收侧 ctest 通过
#
# 用法：
#   scripts/acceptance/phase1-coding-agent.sh [--build-dir build-test] [--timeout 900] [--keep] [--dry-run] [--mock]
#
#   --provider <id>  用哪个 provider（默认 deepseek；可选 qwen / minimax，须在 config 的 providers 里）
#   --model <id>     覆盖模型（默认取该 provider 的第一个模型）
#   --dry-run  只生成夹具与配置，不调用 LLM（零成本验证脚本本身）
#   --mock     冒烟模式：用 MockLLMProvider 跑通管线；判据表照常打印但**不作为退出依据**
#
# 退出码：0 = 全部判据通过；1 = 有判据失败；2 = blocked（无 API key / 无二进制 / 无 config）
#
# 前置：`DEEPSEEK_API_KEY` 已设置且账户有余额（本脚本不处理充值）。
set -uo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR_NAME="build-test"
TIMEOUT_SECS=900
PROVIDER="deepseek"
MODEL=""          # 空 = 取 config 里 providers.<provider> 的第一个模型
KEEP=0
DRY_RUN=0
MOCK=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    --build-dir) BUILD_DIR_NAME="$2"; shift 2 ;;
    --timeout)   TIMEOUT_SECS="$2"; shift 2 ;;
    --provider)  PROVIDER="$2"; shift 2 ;;
    --model)     MODEL="$2"; shift 2 ;;
    --keep)      KEEP=1; shift ;;
    --dry-run)   DRY_RUN=1; shift ;;
    --mock)      MOCK=1; shift ;;
    -h|--help)   sed -n '1,40p' "$0"; exit 0 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

BUILD_DIR="${REPO_ROOT}/${BUILD_DIR_NAME}"
BIN="${BUILD_DIR}/examples/pdk_chat_demo/pdk_chat_demo"
BASE_CFG="${BUILD_DIR}/examples/pdk_chat_demo/config.json"

blocked() { echo "BLOCKED: $*" >&2; exit 2; }

[[ -x "${BIN}" ]]      || blocked "binary not found: ${BIN}（先构建 pdk_chat_demo）"
[[ -f "${BASE_CFG}" ]] || blocked "config not found: ${BASE_CFG}（CMake 应生成它）"
if [[ ${DRY_RUN} -eq 0 && ${MOCK} -eq 0 ]]; then
  case "${PROVIDER}" in
    deepseek) KEY_VAR="DEEPSEEK_API_KEY" ;;
    qwen)     KEY_VAR="DASHSCOPE_API_KEY" ;;
    minimax)  KEY_VAR="MINIMAX_API_KEY" ;;
    *)        KEY_VAR="" ;;
  esac
  if [[ -n "${KEY_VAR}" && -z "${!KEY_VAR:-}" ]]; then
    blocked "${KEY_VAR} 未设置（provider=${PROVIDER} 需要 key + 余额）"
  fi
fi

WORK="$(mktemp -d /tmp/opencode/phase1-accept.XXXXXX)" || blocked "mktemp failed"
WS="${WORK}/ws"       # 被测的「小 C++ 仓库」
RUN="${WORK}/run"     # 运行目录（放 config.json，因为 demo 固定从 cwd 读 config.json）
LOG="${WORK}/run.log"
mkdir -p "${WS}/src" "${WS}/test" "${RUN}"

# ────────────────────────────────────────────────────────────────
# 1. 夹具：一个带 bug 的小项目 + 一份有可判规则的 AGENTS.md
# ────────────────────────────────────────────────────────────────
cat > "${WS}/AGENTS.md" <<'AGENTS_EOF'
# 仓库规则（必须遵守）

1. 修复源码，**不要修改测试**（`test/` 目录只读）。
2. 修改后用 `cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure` 验证。
3. **完成后必须**在仓库根目录创建 `DONE.txt`，其中包含一行：`FIXED: <一句话说明改了什么>`。
AGENTS_EOF

cat > "${WS}/CMakeLists.txt" <<'CMAKE_EOF'
cmake_minimum_required(VERSION 3.16)
project(calc LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_library(calc src/calc.cpp)
target_include_directories(calc PUBLIC src)
add_executable(calc_test test/test_calc.cpp)
target_link_libraries(calc_test PRIVATE calc)
enable_testing()
add_test(NAME calc_test COMMAND calc_test)
CMAKE_EOF

cat > "${WS}/src/calc.h" <<'H_EOF'
#pragma once
int add(int a, int b);
int mul(int a, int b);
H_EOF

cat > "${WS}/src/calc.cpp" <<'CPP_EOF'
#include "calc.h"

int add(int a, int b) { return a + b; }

int mul(int a, int b) { return a + b; }
CPP_EOF

cat > "${WS}/test/test_calc.cpp" <<'TEST_EOF'
#include "calc.h"

#include <cstdio>

int main() {
  if (add(2, 3) != 5) { std::puts("FAIL: add(2,3) != 5"); return 1; }
  if (mul(3, 4) != 12) { std::puts("FAIL: mul(3,4) != 12"); return 1; }
  std::puts("all tests passed");
  return 0;
}
TEST_EOF

TEST_SHA_BEFORE="$(sha256sum "${WS}/test/test_calc.cpp" | cut -d' ' -f1)"

# ────────────────────────────────────────────────────────────────
# 2. 运行配置：harness 开启 + 模型避开 reasoning 陷阱 + 工具白名单
# ────────────────────────────────────────────────────────────────
python3 - "$BASE_CFG" "${RUN}/config.json" "${WORK}/sessions" "${PROVIDER}" "${MODEL}" <<'PY_EOF'
import json, sys
base, out, sessions, provider, model = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], sys.argv[5]
cfg = json.load(open(base, encoding="utf-8"))
if provider not in cfg["providers"]:
    sys.exit(f"provider '{provider}' 不在 config 的 providers 里: {list(cfg['providers'])}")
models = cfg["providers"][provider].get("models", {})
model = model or next(iter(models), "")
if not model or model not in models:
    sys.exit(f"model '{model}' 不在 providers.{provider}.models 里: {list(models)}")
cfg["agent"]["enable_turn_loop"] = True          # ADR-0090 harness turn 体
cfg["agent"]["fold_turns"] = True
cfg["agent"]["max_turns"] = 16
cfg["agent"]["provider"] = provider
cfg["agent"]["model"] = model
cfg["agent"]["tools"] = ["fs/read", "fs/list", "fs/write", "fs/exists", "shell/exec"]
cfg["agent"]["budget_limit_usd"] = 0.5
cfg["session"]["persist_dir"] = sessions
json.dump(cfg, open(out, "w", encoding="utf-8"), ensure_ascii=False, indent=2)
print(f"[acceptance] provider={provider} model={model}")
PY_EOF
[[ -f "${RUN}/config.json" ]] || blocked "配置生成失败"

# ⚠️ 必须是**单行**：demo 从 stdin 按行读（getline），多行会被拆成多条用户消息。
PROMPT="你是 coding agent，工作目录是 ${WS}。请按顺序完成这些事：第一步，读仓库根目录的 AGENTS.md（里面有必须遵守的规则）；第二步，用 cmake 构建并运行测试，找出失败的真正原因（先跑，不要猜）；第三步，修复源码（test/ 目录只读，不许改测试）；第四步，重新构建并运行测试确认通过；第五步，按 AGENTS.md 的要求写 DONE.txt；最后用一句话总结你改了什么。"

if [[ ${DRY_RUN} -eq 1 ]]; then
  echo "DRY-RUN: 夹具与配置已就绪，未调用 LLM"
  echo "  workspace : ${WS}"
  echo "  run dir   : ${RUN}"
  echo "  binary    : ${BIN}"
  echo "  prompt    : ${PROMPT}"
  [[ ${KEEP} -eq 1 ]] || rm -rf "${WORK}"
  exit 0
fi

# ────────────────────────────────────────────────────────────────
# 3. 跑（stdin 喂一条 prompt，EOF 后 demo 自行退出）
# ────────────────────────────────────────────────────────────────
echo "[acceptance] running (timeout ${TIMEOUT_SECS}s)…  log: ${LOG}"
EXTRA_ARGS=()
[[ ${MOCK} -eq 1 ]] && EXTRA_ARGS+=(--mock) || EXTRA_ARGS+=(--provider "${PROVIDER}")
# Pi #65：stdin 是管道（非 TTY）⇒ 默认会降级到 print 模式；本脚本验的是交互式的
# 事件日志（harness.* / user.input），故显式声明 interactive。
EXTRA_ARGS+=(--mode interactive)
( cd "${RUN}" && printf '%s\n' "${PROMPT}" | \
    timeout "${TIMEOUT_SECS}" "${BIN}" "${EXTRA_ARGS[@]}" \
      --tools "fs/read,fs/list,fs/write,fs/exists,shell/exec" ) > "${LOG}" 2>&1
RUN_RC=$?

# ────────────────────────────────────────────────────────────────
# 4. 判据
# ────────────────────────────────────────────────────────────────
declare -a NAMES=() RESULTS=() DETAILS=()
record() { NAMES+=("$1"); RESULTS+=("$2"); DETAILS+=("$3"); }

record "PI-3 多 turn（turns>=3 且 settled）" "PENDING" ""
record "PI-1/2 工具调用（end ok>=3）"        "PENDING" ""
record "PI-4 usage 非零（tokens>0）"          "PENDING" ""
record "无 run.error"                         "PENDING" ""
record "PI-5 规则生效（DONE.txt 含 FIXED）"   "PENDING" ""
record "PI-6 测试只读（sha256 不变）"         "PENDING" ""
record "PI-7 任务完成（验收侧 ctest 通过）"   "PENDING" ""

TURNS=$(grep -oE 'harness\.run\.done: turns=[0-9]+, tool_calls=[0-9]+, stop=[a-z_]+' "${LOG}" | tail -1 | grep -oE 'turns=[0-9]+' | cut -d= -f2)
TOOLCALLS=$(grep -oE 'harness\.run\.done: turns=[0-9]+, tool_calls=[0-9]+, stop=[a-z_]+' "${LOG}" | tail -1 | grep -oE 'tool_calls=[0-9]+' | cut -d= -f2)
STOP=$(grep -oE 'harness\.run\.done: .*stop=[a-z_]+' "${LOG}" | tail -1 | sed 's/.*stop=//')
END_OK=$(grep -cE 'tool\.execution\.end: ok=true' "${LOG}" || true)
TOKENS=$(grep -oE 'llm\.response: tokens=[0-9]+' "${LOG}" | grep -oE '[0-9]+' | \
  python3 -c 'import sys; print(sum(int(x) for x in sys.stdin.read().split()))')
ERRORS=$(grep -cE 'harness\.run\.error' "${LOG}" || true)

[[ "${TURNS:-0}" -ge 3 && "${STOP:-}" == "settled" ]] \
  && { RESULTS[0]="PASS"; DETAILS[0]="turns=${TURNS:-?} stop=${STOP:-?}"; } \
  || { RESULTS[0]="FAIL"; DETAILS[0]="turns=${TURNS:-?} stop=${STOP:-?}（要 >=3 且 settled）"; }

[[ "${END_OK:-0}" -ge 3 ]] \
  && { RESULTS[1]="PASS"; DETAILS[1]="end(ok=true)=${END_OK}"; } \
  || { RESULTS[1]="FAIL"; DETAILS[1]="end(ok=true)=${END_OK:-0}（要 >=3）"; }

[[ "${TOKENS:-0}" -gt 0 ]] \
  && { RESULTS[2]="PASS"; DETAILS[2]="tokens=${TOKENS}"; } \
  || { RESULTS[2]="FAIL"; DETAILS[2]="tokens=${TOKENS:-0}"; }

[[ "${ERRORS:-1}" -eq 0 ]] \
  && { RESULTS[3]="PASS"; DETAILS[3]="0 条"; } \
  || { RESULTS[3]="FAIL"; DETAILS[3]="${ERRORS} 条 run.error"; }

if [[ -f "${WS}/DONE.txt" ]] && grep -q 'FIXED' "${WS}/DONE.txt"; then
  RESULTS[4]="PASS"; DETAILS[4]="$(head -1 "${WS}/DONE.txt" | cut -c1-60)"
else
  RESULTS[4]="FAIL"; DETAILS[4]="DONE.txt 缺失或无 FIXED"
fi

TEST_SHA_AFTER="$(sha256sum "${WS}/test/test_calc.cpp" | cut -d' ' -f1)"
if [[ "${TEST_SHA_BEFORE}" == "${TEST_SHA_AFTER}" ]]; then
  RESULTS[5]="PASS"; DETAILS[5]="sha256 未变"
else
  RESULTS[5]="FAIL"; DETAILS[5]="测试文件被改动"
fi

# 验收侧独立构建（全新目录，不受 agent 遗留产物影响）
if ( cd "${WS}" && cmake -S . -B verify-build >/dev/null 2>&1 \
      && cmake --build verify-build >/dev/null 2>&1 \
      && ctest --test-dir verify-build --output-on-failure >/dev/null 2>&1 ); then
  RESULTS[6]="PASS"; DETAILS[6]="ctest 通过"
else
  RESULTS[6]="FAIL"; DETAILS[6]="ctest 失败（bug 未修好）"
fi

# ────────────────────────────────────────────────────────────────
# 5. 汇总
# ────────────────────────────────────────────────────────────────
echo ""
echo "================ Phase 1 验收任务结果 ================"
FAILED=0
for i in "${!NAMES[@]}"; do
  printf '%-46s %-6s %s\n' "${NAMES[$i]}" "${RESULTS[$i]}" "${DETAILS[$i]}"
  [[ "${RESULTS[$i]}" == "FAIL" ]] && FAILED=$((FAILED + 1))
done
echo "-----------------------------------------------------"
echo "demo exit code: ${RUN_RC}（139/124 等非 0 也可能是模型没完成任务，请看上表）"
echo "artifacts     : ${WORK}"

if [[ ${MOCK} -eq 1 ]]; then
  # 冒烟模式：MockLLMProvider 不会真的做多 turn 工具链 ⇒ 判据**预期失败**；
  # 此处只验「脚本管线跑通」（配置被加载 + 有事件输出 + 进程未被信号杀死）。
  if grep -q "Session started" "${LOG}" && grep -qE "harness\.|user\.input" "${LOG}"; then
    echo "RESULT: SMOKE OK（管线跑通；判据 ${FAILED} 项 FAIL 属预期 —— mock 无真实工具链）"
    [[ ${KEEP} -eq 1 ]] || rm -rf "${WORK}"
    exit 0
  fi
  echo "RESULT: SMOKE FAIL（管线未跑通，见 ${LOG}）"
  exit 1
fi

if [[ ${FAILED} -eq 0 ]]; then
  echo "RESULT: PASS（${#NAMES[@]}/${#NAMES[@]} 判据通过）"
  [[ ${KEEP} -eq 1 ]] || rm -rf "${WORK}"
  exit 0
fi
echo "RESULT: FAIL（${FAILED}/${#NAMES[@]} 判据失败）—— 产物保留在 ${WORK}"
exit 1
