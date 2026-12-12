#!/usr/bin/env bash
# scripts/check-stream-end-call-sites.sh
# 功能描述：ADR-0072 D5 的**文本层**守卫 —— `on_stream_end` 的调用点集合必须与矩阵一致。
#
# 为什么需要它：D5 的调用义务是「四个点各一次」，但它们分散在 3 个文件里
# （R1 registry / R2·R3·R5 node_executor，经 `flush_redactor_carry` helper）。
# 语义层测试（`tests/test_stream_end_call_sites.cpp`）能抓行为，但抓不住
# 「有人在别处又加一处直接调用」或「helper 被绕过」——那会变成**双调/漏调**而测试可能仍绿。
#
# 判据（全部机判 + 空变异对照天然为绿）：
#   ① `IStreamRedactor::on_stream_end` 声明仍在；
#   ② `flush_redactor_carry` 定义仍在（node_executor 的匿名 namespace）；
#   ③ `registry.cpp` 对 `on_stream_end(` 的直接调用**恰好 1 次**（R1）；
#   ④ `node_executor.cpp` 对 `on_stream_end(` 的直接调用**恰好 1 次**（helper 内）；
#   ⑤ `flush_redactor_carry(stream_redactor_` 的调用**恰好 5 次**（R2 · R3 失败 · R3 空白 · R3 成功 · R5）；
#   ⑥ 除上述两文件外，`src/` 内**不得**出现对 `on_stream_end(` 的直接调用（防新增绕过点）。
#
# 用法：bash scripts/check-stream-end-call-sites.sh
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT" || exit 2

fail=0
pass=0
ok()   { echo "  OK   $1"; pass=$((pass+1)); }
bad()  { echo "  FAIL $1"; fail=$((fail+1)); }

echo "[stream-end] 判据 ①：接口声明"
if grep -q "virtual bool on_stream_end" include/agenticdsl/contract/i_stream_redactor.h; then
  ok "on_stream_end 声明存在"
else
  bad "on_stream_end 声明缺失"
fi

echo "[stream-end] 判据 ②：helper 定义"
if grep -q "void flush_redactor_carry(" src/modules/executor/node_executor.cpp; then
  ok "flush_redactor_carry 定义存在"
else
  bad "flush_redactor_carry 定义缺失"
fi

echo "[stream-end] 判据 ③：R1 直接调用恰好 1 次（registry.cpp）"
n_reg=$(grep -c -- "->on_stream_end(" src/common/tools/registry.cpp || true)
if [ "$n_reg" -eq 1 ]; then
  ok "registry.cpp 中 ->on_stream_end( 出现 1 次"
else
  bad "registry.cpp 中 ->on_stream_end( 出现 ${n_reg} 次（期望 1）"
fi

echo "[stream-end] 判据 ④：helper 内直接调用恰好 1 次（node_executor.cpp）"
n_exec=$(grep -c -- "->on_stream_end(" src/modules/executor/node_executor.cpp || true)
if [ "$n_exec" -eq 1 ]; then
  ok "node_executor.cpp 中 ->on_stream_end( 出现 1 次"
else
  bad "node_executor.cpp 中 ->on_stream_end( 出现 ${n_exec} 次（期望 1，且只应在 helper 内）"
fi

echo "[stream-end] 判据 ⑤：helper 调用恰好 5 次（R2/R3×3/R5）"
n_call=$(grep -c "flush_redactor_carry(stream_redactor_" src/modules/executor/node_executor.cpp || true)
if [ "$n_call" -eq 5 ]; then
  ok "flush_redactor_carry 调用 5 次"
else
  bad "flush_redactor_carry 调用 ${n_call} 次（期望 5：R2 / R3 失败 / R3 空白 / R3 成功 / R5）"
fi

echo "[stream-end] 判据 ⑥：其余 src/ 的 .cpp 无直接调用（防绕过 helper）"
extra=$(grep -rln -- "->on_stream_end(" src/ --include='*.cpp' 2>/dev/null \
        | grep -v "src/common/tools/registry.cpp" \
        | grep -v "src/modules/executor/node_executor.cpp" \
        | grep -v "src/common/utils/stream_redactor.cpp" || true)
if [ -z "$extra" ]; then
  ok "无额外直接调用点"
else
  bad "出现额外直接调用点：$(echo "$extra" | tr '\n' ' ')"
fi

echo
echo "判据 6 条 / 通过 ${pass} / 违规 ${fail}"
if [ "$fail" -ne 0 ]; then
  echo "⇒ FAIL"
  exit 1
fi
echo "⇒ OK"
exit 0
