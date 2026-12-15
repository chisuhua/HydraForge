#!/usr/bin/env bash
# scripts/acceptance/check-mode-equivalence.sh
# 文件头注释
# 功能描述：**跨输出模式等价守卫** —— objective §6.2 P2 门禁
#          「`--print` 与 `--mode json` 能跑同一任务并产出**等价结果**」的可机判版本。
# 设计依据：`docs/architecture/2026-11-27-coding-agent-objective.md:208`（P2 门禁）
#          + `.rddf/improvements/coding-agent-interfaces.md`（主 AC：三种模式结果等价）
# 用法：bash scripts/acceptance/check-mode-equivalence.sh [<demo-binary>]
#       默认 demo = build-test/examples/pdk_chat_demo/pdk_chat_demo
# 返回：exit 0 = 全绿；exit 1 = 有失败
#
# 判据（4 条，前 3 条 = 等价，第 4 条 = 判别力）：
#   E1 文本等价：`--print` 的 stdout == `--mode json` 的 `result.text`
#   E2 事件序列等价：两模式的**事件日志**（stderr，同一份 EventHandler）主题序列相等
#   E3 工具序列等价：`tool.execution.start` 的**工具名**序列相等（fixture 含一次 `fs/read` 调用）
#   E4 判别力（负控制）：换一个**不同的** fixture ⇒ E1 必须不相等（禁止「恒绿断言」）
#
# 为什么用 `HYDRAFORGE_DEMO_MOCK_RESPONSE` fixture：
#   默认 `--mock` 的空响应 ⇒ 文本与工具序列都为空 ⇒ 任何实现都能「通过」⇒ 恒绿。
#   fixture 让「文本可区分」+「有工具调用」⇒ 三条等价判据才有区分度。
#
# 为什么需要自建 cwd（config.json）：
#   等价要跑到 **harness turn loop** 路径（`agent.enable_turn_loop: true`）——
#   否则走 legacy `loop/run` 路径（无 harness 事件、无工具治理）⇒ 比的是另一条路径。
#   且 config 的 `agent.tools` 必须限定为**确实注册了**的工具（fixture 调 fs/read）。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BIN="${1:-${ROOT}/build-test/examples/pdk_chat_demo/pdk_chat_demo}"
BIN_DIR="$(cd "$(dirname "${BIN}")" && pwd)"
BASE_CONFIG="${BIN_DIR}/config.json"

RED='\033[0;31m'
GREEN='\033[0;32m'
NC='\033[0m'

ERRORS=0
pass() { echo -e "${GREEN}[PASS]${NC} $*"; }
fail() { echo -e "${RED}[FAIL]${NC} $*"; ERRORS=$((ERRORS + 1)); }

if [ ! -x "${BIN}" ]; then
  echo "demo binary not found: ${BIN}" >&2
  exit 1
fi
if [ ! -f "${BASE_CONFIG}" ]; then
  echo "base config.json not found: ${BASE_CONFIG}" >&2
  exit 1
fi

WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT
HOME_DIR="${WORK}/home"
mkdir -p "${HOME_DIR}"

PROMPT="read config"
FX_TOOL='[{"text":"","tool_calls":[{"id":"c1","name":"fs/read","arguments":"{\"path\":\"config.json\"}"}]},{"text":"EQUIV_TEXT_GAMMA"}]'
FX_TEXT_1='{"text":"EQUIV_TEXT_ALPHA"}'
FX_TEXT_2='{"text":"EQUIV_TEXT_BETA"}'

# run_mode <out-prefix> <fixture-json> <demo args...>
run_mode() {
  local prefix="$1" fixture="$2"; shift 2
  local lcwd="${WORK}/run"
  mkdir -p "${lcwd}"
  python3 - "${BASE_CONFIG}" "${lcwd}/config.json" <<'PY'
import json, sys
cfg = json.load(open(sys.argv[1], encoding="utf-8"))
cfg.setdefault("agent", {})
cfg["agent"]["enable_turn_loop"] = True
cfg["agent"]["tools"] = ["fs/read"]
json.dump(cfg, open(sys.argv[2], "w", encoding="utf-8"), ensure_ascii=False, indent=2)
PY
  ( cd "${lcwd}" && \
    printf '%s\n' "${PROMPT}" | \
    env HOME="${HOME_DIR}" HYDRAFORGE_DEMO_MOCK_RESPONSE="${fixture}" \
      "${BIN}" --mock "$@" > "${prefix}.out" 2> "${prefix}.err" ) || return $?
}

echo "=========================================="
echo "  check-mode-equivalence — print vs json"
echo "=========================================="

# ── 等价（工具调用 fixture）──
run_mode "${WORK}/p_tool" "${FX_TOOL}" --print
run_mode "${WORK}/j_tool" "${FX_TOOL}" --mode json

set +e
python3 - "${WORK}/p_tool.out" "${WORK}/p_tool.err" "${WORK}/j_tool.out" "${WORK}/j_tool.err" <<'PY'
import json, re, sys

p_out, p_err, j_out, j_err = sys.argv[1:5]

def read(p):
    try:
        return open(p, encoding="utf-8", errors="replace").read()
    except OSError:
        return ""

EVENT_RE = re.compile(r"^\[[0-9]{2}:[0-9]{2}:[0-9]{2}\]\s+([A-Za-z0-9_.]+):\s*(.*)$")

def topics(err):
    out = []
    for line in err.splitlines():
        m = EVENT_RE.match(line)
        if m:
            out.append(m.group(1))
    return out

def tool_seq_from_log(err):
    seq = []
    for line in err.splitlines():
        m = EVENT_RE.match(line)
        if m and m.group(1) == "tool.execution.start":
            seq.append(m.group(2).strip())
    return seq

def json_events(out):
    evs = []
    for line in out.splitlines():
        line = line.strip()
        if not line.startswith("{"):
            continue
        try:
            evs.append(json.loads(line))
        except json.JSONDecodeError:
            continue
    return evs

def json_tool_seq(evs):
    return [e.get("tool", "") for e in evs if e.get("type") == "tool_execution_start"]

def json_result_text(evs):
    texts = [e.get("text", "") for e in evs if e.get("type") == "result"]
    return texts[-1] if texts else ""

print_txt = read(p_out).strip()
jev = json_events(read(j_out))
jtxt = json_result_text(jev).strip()
print_topics = topics(read(p_err))
json_topics = topics(read(j_err))
print_tools = tool_seq_from_log(read(p_err))
json_tools = json_tool_seq(jev)

ok = True
if print_txt == jtxt and print_txt:
    print("  [E1 文本等价] PASS")
else:
    ok = False
    print(f"  [E1 文本等价] FAIL   print={print_txt[:120]!r} json={jtxt[:120]!r}")
if print_topics == json_topics and print_topics:
    print("  [E2 事件序列等价] PASS")
else:
    ok = False
    print(f"  [E2 事件序列等价] FAIL   print={print_topics} json={json_topics}")
if print_tools == json_tools and print_tools:
    print(f"  [E3 工具序列等价] PASS   tools={print_tools}")
else:
    ok = False
    print(f"  [E3 工具序列等价] FAIL   print={print_tools} json={json_tools}")
sys.exit(0 if ok else 1)
PY
PY_RC=$?

# ── E4 判别力（负控制）：换不同 fixture ⇒ 文本必须**不等** ──
run_mode "${WORK}/p_neg" "${FX_TEXT_1}" --print
run_mode "${WORK}/j_neg" "${FX_TEXT_2}" --mode json
python3 - "${WORK}/p_neg.out" "${WORK}/j_neg.out" <<'PY'
import json, sys
p = open(sys.argv[1], encoding="utf-8").read().strip()
evs = []
for line in open(sys.argv[2], encoding="utf-8").read().splitlines():
    line = line.strip()
    if line.startswith("{"):
        try:
            evs.append(json.loads(line))
        except json.JSONDecodeError:
            pass
texts = [e.get("text", "") for e in evs if e.get("type") == "result"]
j = texts[-1].strip() if texts else ""
sys.exit(0 if p != j and p and j else 1)
PY
NEG_RC=$?
set -e

if [ "${PY_RC}" -ne 0 ]; then
  fail "E1/E2/E3 等价判据失败"
else
  pass "E1/E2/E3 等价判据全过"
fi
if [ "${NEG_RC}" -eq 0 ]; then
  pass "E4 判别力（负控制）—— 不同 fixture ⇒ 文本不等"
else
  fail "E4 判别力（负控制）—— 换不同 fixture 后文本仍相等 ⇒ 比对失效 / fixture 未生效"
fi

echo ""
echo "=== 结果: ${ERRORS} 错误 ==="
if [ "${ERRORS}" -gt 0 ]; then
  exit 1
fi
exit 0
