#!/usr/bin/env bash
# 守卫：CPPHTTPLIB_OPENSSL_SUPPORT 必须由全局编译定义提供，禁止任何 TU 内 #define。
#
# 原因（2026-11-28 实测）：cpp-httplib 是 header-only，该宏改变 Client/SSLClient 的
# 类布局与 inline 函数体。只在一个 TU 定义 ⇒ 链接器对同名 inline 符号只保留一份 ⇒
# ODR 违例（现象：测试 TU include httplib.h + 链接 cloud_adapter 时 ClientImpl 析构 SIGSEGV）。
set -euo pipefail
cd "$(dirname "$0")/.."

# 1) 源码/测试/示例里不得出现 `#define CPPHTTPLIB_OPENSSL_SUPPORT`
hits=$(grep -rn --include='*.h' --include='*.hpp' --include='*.cc' --include='*.cpp' \
        -E '^[[:space:]]*#define[[:space:]]+CPPHTTPLIB_OPENSSL_SUPPORT' \
        src include pdk tests examples 2>/dev/null || true)
if [[ -n "$hits" ]]; then
  echo "FAIL: 发现 TU 内 #define CPPHTTPLIB_OPENSSL_SUPPORT（必须改为全局编译定义）:"
  echo "$hits"
  exit 1
fi

# 2) CMake 必须全局定义它
if ! grep -q 'add_compile_definitions(CPPHTTPLIB_OPENSSL_SUPPORT)' CMakeLists.txt; then
  echo "FAIL: CMakeLists.txt 缺少 add_compile_definitions(CPPHTTPLIB_OPENSSL_SUPPORT)"
  exit 1
fi

echo "OK: httplib SSL 宏只有一个全局定义来源，且没有 TU 内 #define"
