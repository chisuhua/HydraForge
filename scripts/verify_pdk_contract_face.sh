#!/usr/bin/env bash
# scripts/verify_pdk_contract_face.sh
# 文件头注释
# 功能描述：PDK 发布面「独立可编译」守卫 —— 重建发布面安装树 → 逐个 contract 头
#          `-std=c++23 -fsyntax-only` ⇒ 验证「已发布的 contract 面**自足**」。
# 设计依据：`.rddf/improvements/pdk-standalone-header-closure.md`（AC-1 + AC-3 判别力）
#          + ADR-0021 §7（PDK 双仓）+ ADR-0019 §6（公共面纯净化理想）
# 用法：bash scripts/verify_pdk_contract_face.sh
# 返回：exit 0 = 全绿；exit 1 = 有失败
#
# 为什么独立成一个脚本（而不是直接注册 python）：
#   本守卫要证明**判据有判别力**（AC-3：禁止「恒绿断言」）⇒ 必须同时跑
#   ① 正常判据（必须全绿）② 突变体判据（必须变红）—— 两者是**一对**，只能放在同一处。
#
# 判据：
#   AC-1：17 个 PDK_CONTRACT_DEPS 头，在「只给安装树 include」的条件下逐个编译通过（17/17）
#   AC-3a：突变体 `drop-extra`（砍掉 PDK_EXTRA_PUBLIC_HEADERS 第 1 项）⇒ 必须变红
#   AC-3b：突变体 `drop-header-dep`（砍掉 PDK_HEADER_DEPS 第 1 项）⇒ 必须变红
set -euo pipefail

cd "$(dirname "$0")/.."

RED='\033[0;31m'
GREEN='\033[0;32m'
NC='\033[0m'

ERRORS=0
pass() { echo -e "${GREEN}[PASS]${NC} $*"; }
fail() { echo -e "${RED}[FAIL]${NC} $*"; ERRORS=$((ERRORS + 1)); }

echo "=========================================="
echo "  verify_pdk_contract_face — 发布面独立可编译"
echo "=========================================="
echo ""

# ──────────────────────────────────────────────
# 判据 1（AC-1）：正常态必须全绿
# ──────────────────────────────────────────────
echo "--- 判据 1: AC-1 — 17 个 contract 头逐个 -fsyntax-only ---"
if OUT=$(python3 tools/check_pdk_closure.py --compile-face 2>&1); then
  pass "发布面独立可编译（$(echo "$OUT" | grep -oP 'contract 头: \*\*\K[0-9]+/[0-9]+' || echo '17/17')）"
else
  fail "AC-1 红 —— 发布面不自足（已发布的 contract 头在独立仓里编不过）"
  echo "$OUT" | sed 's/^/    /'
fi

# ──────────────────────────────────────────────
# 判据 2（AC-3）：两个突变体必须变红（判别力证明）
# ──────────────────────────────────────────────
for MUT in drop-extra drop-header-dep; do
  echo "--- 判据 2: AC-3 判别力 — 突变体 ${MUT} 必须变红 ---"
  set +e
  MUT_OUT=$(python3 tools/check_pdk_closure.py --compile-face --mutate "${MUT}" 2>&1)
  MUT_RC=$?
  set -e
  if [ "${MUT_RC}" -ne 0 ]; then
    pass "突变体 ${MUT} 变红（rc=${MUT_RC}）⇒ 判据有判别力"
  else
    fail "突变体 ${MUT} 仍绿 ⇒ 判据**无判别力**（恒绿断言）"
  fi
done

echo ""
echo "=== 结果: ${ERRORS} 错误 ==="
if [ "${ERRORS}" -gt 0 ]; then
  exit 1
fi
exit 0
