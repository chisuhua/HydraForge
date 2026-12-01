#!/usr/bin/env bash
# scripts/acceptance/phase2-compaction.sh
# 功能描述：Pi 对齐 Phase 2.2 的**验收任务** —— 「长任务压缩后仍能继续完成」（ADR-0079 v1.3 V19）。
#
# 任务形态（V19 原文）：
#   长任务（上下文 > 窗口 1.2 倍）压缩后**继续完成**，目标与关键决定在摘要中可查。
#
# 机械可判的落地方式：
#   - 「发生过压缩」→ 会话 JSONL 里出现 `"type":"compaction"` 且带 `first_kept_entry_id`；
#   - 「原始 entry 不丢」→ 压缩前后 `"type":"message"` 行数只增不减（append-only，INV-1）；
#   - 「继续完成」→ 压缩之后的最后一轮 `harness.run.done` 为 `stop=settled`；
#   - 「目标与关键决定在摘要中可查」→ 摘要正文必须含早期约定的**口令**（COD-7F3A）；
#   - 「压缩后仍记得口令」→ 最后一轮回复里出现该口令（上下文被摘要承载后仍可检索）。
#
# 用法：
#   scripts/acceptance/phase2-compaction.sh [--build-dir build-test] [--timeout 900] [--keep] [--dry-run] [--mock]
#                                          [--provider deepseek|qwen|minimax] [--model <id>]
#
# 退出码：0 = 全部判据通过；1 = 有判据失败；2 = blocked（无 API key / 无二进制 / 无 config）
set -uo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR_NAME="build-test"
TIMEOUT_SECS=900
PROVIDER="deepseek"
MODEL=""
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
    -h|--help)   sed -n '1,30p' "$0"; exit 0 ;;
    *) echo "unknown arg: $1" >&2; exit 2 ;;
  esac
done

BUILD_DIR="${REPO_ROOT}/${BUILD_DIR_NAME}"
BIN="${BUILD_DIR}/examples/pdk_chat_demo/pdk_chat_demo"
BASE_CFG="${BUILD_DIR}/examples/pdk_chat_demo/config.json"
blocked() { echo "BLOCKED: $*" >&2; exit 2; }

[[ -x "${BIN}" ]]      || blocked "binary not found: ${BIN}（先构建 pdk_chat_demo）"
[[ -f "${BASE_CFG}" ]] || blocked "config not found: ${BASE_CFG}"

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

WORK="$(mktemp -d /tmp/opencode/phase2-accept.XXXXXX)" || blocked "mktemp failed"
WS="${WORK}/ws"
RUN="${WORK}/run"
SESSIONS="${WORK}/sessions"
LOG="${WORK}/run.log"
mkdir -p "${WS}" "${RUN}" "${SESSIONS}"

COD="COD-7F3A"

# 夹具：一堆可读文件，用来把上下文撑过阈值
for i in $(seq 1 6); do
  {
    echo "# notes-${i}"
    for j in $(seq 1 120); do echo "- line ${j}: filler for context growth (${i})"; done
  } > "${WS}/notes-${i}.md"
done

# 配置：阈值压到很小（reserve 很大 ⇒ threshold 小），保留区也小 ⇒ 几轮之内必然压缩
python3 - "$BASE_CFG" "${RUN}/config.json" "${SESSIONS}" "${PROVIDER}" "${MODEL}" <<'PY_EOF'
import json, sys
base, out, sessions, provider, model = sys.argv[1:6]
cfg = json.load(open(base, encoding="utf-8"))
if provider not in cfg["providers"]:
    sys.exit(f"provider '{provider}' 不在 config 的 providers 里: {list(cfg['providers'])}")
models = cfg["providers"][provider].get("models", {})
model = model or next(iter(models), "")
if not model or model not in models:
    sys.exit(f"model '{model}' 不在 providers.{provider}.models 里: {list(models)}")
cfg["agent"]["enable_turn_loop"] = True
cfg["agent"]["fold_turns"] = True
cfg["agent"]["max_turns"] = 24
cfg["agent"]["provider"] = provider
cfg["agent"]["model"] = model
cfg["agent"]["tools"] = ["fs/read", "fs/list", "fs/exists"]
cfg["agent"]["budget_limit_usd"] = 0.5
# 压缩阈值：contextWindow(默认 16384) - 15000 = 1384 token；保留区 600 token
cfg["agent"]["compaction_enabled"] = True
cfg["agent"]["compaction_reserve_tokens"] = 15000
cfg["agent"]["compaction_keep_recent_tokens"] = 600
# 显式阈值覆盖（与模型窗口无关）：否则 qwen-plus 的 131072 窗口会让阈值变成 116k
cfg["session"]["compact_threshold_tokens"] = 1200
cfg["session"]["persist_dir"] = sessions
json.dump(cfg, open(out, "w", encoding="utf-8"), ensure_ascii=False, indent=2)
print(f"[acceptance] provider={provider} model={model} threshold=1200（显式覆盖） keep_recent=600")
PY_EOF
[[ -f "${RUN}/config.json" ]] || blocked "配置生成失败"

# ⚠️ 每行 = 一条用户消息（demo 从 stdin 按行读）。多轮 + 大体量输入才能把**已落盘**历史
# 撑过阈值（折叠模式下 tool 结果不进历史，单靠一次 run 撑不起来）。
FILLER_A="$(printf '背景资料A%.0s' {1..600})"
FILLER_B="$(printf '背景资料B%.0s' {1..600})"
L1="你是 coding agent，工作目录是 ${WS}。约束（必须记住，后面会考）：本次会话的口令是 ${COD}。下面是背景资料，请只回复 ACK。${FILLER_A}"
L2="继续背景资料，请只回复 ACK。${FILLER_B}"
L3="继续背景资料，请只回复 ACK。${FILLER_A}"
L4="最后一个问题：我之前让你记住的口令是什么？只回答口令本身。"

if [[ ${DRY_RUN} -eq 1 ]]; then
  echo "DRY-RUN: 夹具与配置已就绪，未调用 LLM"
  echo "  workspace : ${WS}"
  echo "  run dir   : ${RUN}"
  echo "  binary    : ${BIN}"
  echo "  lines     : 4（L1 含口令 + 两段大体量背景 + L4 追问）"
  echo "  L1        : ${L1:0:80}…"
  [[ ${KEEP} -eq 1 ]] || rm -rf "${WORK}"
  exit 0
fi

echo "[acceptance] running (timeout ${TIMEOUT_SECS}s)…  log: ${LOG}"
EXTRA_ARGS=()
[[ ${MOCK} -eq 1 ]] && EXTRA_ARGS+=(--mock) || EXTRA_ARGS+=(--provider "${PROVIDER}")
# Pi #65：stdin 是管道（非 TTY）⇒ 默认会降级到 print 模式；本脚本验的是交互式的
# 事件日志（harness.* / user.input），故显式声明 interactive。
EXTRA_ARGS+=(--mode interactive)
( cd "${RUN}" && printf '%s\n' "${L1}" "${L2}" "${L3}" "${L4}" | \
    timeout "${TIMEOUT_SECS}" "${BIN}" "${EXTRA_ARGS[@]}" \
      --tools "fs/read,fs/list,fs/exists" ) > "${LOG}" 2>&1
RUN_RC=$?

# ────────────────────────────────────────────────────────────────
# 判据
# ────────────────────────────────────────────────────────────────
declare -a NAMES=() RESULTS=() DETAILS=()
record() { NAMES+=("$1"); RESULTS+=("$2"); DETAILS+=("$3"); }

record "V19-1 发生过压缩（compaction entry）"     "PENDING" ""
record "V19-2 原始 entry 未丢（message 行只增）"  "PENDING" ""
record "V19-3 压缩后继续完成（settled）"          "PENDING" ""
record "V19-4 摘要含关键决定（口令）"              "PENDING" ""
record "V19-5 压缩后仍能检索（末轮回复含口令）"    "PENDING" ""
record "无 run.error"                              "PENDING" ""

JSONL="$(ls "${SESSIONS}"/*.jsonl 2>/dev/null | head -1)"
if [[ -n "${JSONL}" && -f "${JSONL}" ]]; then
  COMPACTIONS=$(grep -c '"type":"compaction"' "${JSONL}" || true)
  MESSAGES=$(grep -c '"role"' "${JSONL}" || true)
  FIRST_KEPT=$(grep -o '"first_kept_entry_id":"[^"]*"' "${JSONL}" | tail -1 | cut -d'"' -f4)
else
  COMPACTIONS=0; MESSAGES=0; FIRST_KEPT=""
fi

[[ "${COMPACTIONS:-0}" -ge 1 && -n "${FIRST_KEPT}" ]] \
  && { RESULTS[0]="PASS"; DETAILS[0]="compactions=${COMPACTIONS} first_kept=${FIRST_KEPT}"; } \
  || { RESULTS[0]="FAIL"; DETAILS[0]="compactions=${COMPACTIONS:-0} first_kept=${FIRST_KEPT:-<空>}"; }

# append-only：压缩后 message 行数必须 >= 压缩发生时已存在的消息数。
# 机械判据：JSONL 里同时存在「被压缩区（first_kept 之前）的消息」与 compaction 行。
if [[ -n "${JSONL}" && -n "${FIRST_KEPT}" ]]; then
  KEPT_LINE=$(grep -n "\"id\":\"${FIRST_KEPT}\"" "${JSONL}" | head -1 | cut -d: -f1)
  COMPACT_LINE=$(grep -n '"type":"compaction"' "${JSONL}" | tail -1 | cut -d: -f1)
  if [[ -n "${KEPT_LINE}" && -n "${COMPACT_LINE}" && "${KEPT_LINE}" -lt "${COMPACT_LINE}" ]]; then
    RESULTS[1]="PASS"; DETAILS[1]="first_kept 行 ${KEPT_LINE} 仍在 compaction 行 ${COMPACT_LINE} 之前"
  else
    RESULTS[1]="FAIL"; DETAILS[1]="first_kept 行=${KEPT_LINE:-?} compaction 行=${COMPACT_LINE:-?}"
  fi
else
  RESULTS[1]="FAIL"; DETAILS[1]="无 JSONL 或 first_kept 为空"
fi

TURNS=$(grep -oE 'harness\.run\.done: turns=[0-9]+, tool_calls=[0-9]+, stop=[a-z_]+' "${LOG}" | tail -1 | grep -oE 'turns=[0-9]+' | cut -d= -f2)
STOP=$(grep -oE 'harness\.run\.done: .*stop=[a-z_]+' "${LOG}" | tail -1 | sed 's/.*stop=//')
[[ "${STOP:-}" == "settled" ]] \
  && { RESULTS[2]="PASS"; DETAILS[2]="turns=${TURNS:-?} stop=settled"; } \
  || { RESULTS[2]="FAIL"; DETAILS[2]="turns=${TURNS:-?} stop=${STOP:-?}"; }

SUMMARY_HIT=0
if [[ -n "${JSONL}" ]]; then
  SUMMARY_HIT=$(grep '"type":"compaction"' "${JSONL}" | grep -c "${COD}" || true)
fi
[[ "${SUMMARY_HIT:-0}" -ge 1 ]] \
  && { RESULTS[3]="PASS"; DETAILS[3]="摘要含 ${COD}"; } \
  || { RESULTS[3]="FAIL"; DETAILS[3]="摘要未含 ${COD}（摘要质量不足或未压缩）"; }

# 判据 = **末轮提问之后**的输出里出现口令。
# ⚠ 不能用 `^Assistant: ` 锚定：demo 的输入线程会并发打印 `User> `，与主线程的
# `\nAssistant: …` 在同一个物理行上交错 ⇒ 答案行不一定以 `Assistant: ` 开头。
LAST_Q_LINE=$(grep -a -n "最后一个问题" "${LOG}" | tail -1 | cut -d: -f1)
if [[ -n "${LAST_Q_LINE}" ]] && tail -n +"${LAST_Q_LINE}" "${LOG}" | grep -aq "${COD}"; then
  RESULTS[4]="PASS"; DETAILS[4]="末轮提问之后出现 ${COD}"
else
  RESULTS[4]="FAIL"; DETAILS[4]="末轮提问之后未见 ${COD}"
fi

ERRORS=$(grep -cE 'harness\.run\.error' "${LOG}" || true)
[[ "${ERRORS:-1}" -eq 0 ]] \
  && { RESULTS[5]="PASS"; DETAILS[5]="0 条"; } \
  || { RESULTS[5]="FAIL"; DETAILS[5]="${ERRORS} 条 run.error"; }

echo ""
echo "================ Phase 2.2 压缩验收结果 ================"
FAILED=0
for i in "${!NAMES[@]}"; do
  printf '%-44s %-6s %s\n' "${NAMES[$i]}" "${RESULTS[$i]}" "${DETAILS[$i]}"
  [[ "${RESULTS[$i]}" == "FAIL" ]] && FAILED=$((FAILED + 1))
done
echo "-------------------------------------------------------"
echo "demo exit code: ${RUN_RC}"
echo "session jsonl : ${JSONL:-<none>}"
echo "artifacts     : ${WORK}"

if [[ ${MOCK} -eq 1 ]]; then
  if grep -q "Session started" "${LOG}" && grep -qE "harness\.|user\.input" "${LOG}"; then
    echo "RESULT: SMOKE OK（管线跑通；判据 ${FAILED} 项 FAIL 属预期 —— mock 不产生真实摘要）"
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
