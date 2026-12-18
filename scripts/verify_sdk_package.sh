#!/usr/bin/env bash
# scripts/verify_sdk_package.sh
# 功能描述: 校验 HydraForge SDK 包（D1）真的能被下游消费 —— 两个档位
#          --surface : 快速档（≈5s）只验**安装面**（Config / 归档清单 / 头 / ODR 契约）
#          --consume : 完整档（≈35s）额外**编译并运行**一个真实 consumer
# 设计依据: ADR-0021 §7（双仓策略）+ D1 打包裁定（形态 3b「头 + 归档 + 手写 Config」）
# 作者: AgenticDSL
# 最后修改日期: 2026-12-15
#
# 用法:
#   bash scripts/verify_sdk_package.sh --surface [build_dir]
#   bash scripts/verify_sdk_package.sh --consume [build_dir]
#
# 返回: exit 0 = 通过（或**显式 SKIP**，见下）；exit 1 = 失败；exit 2 = 前置不满足
#
# ⚠️ 为什么要有这个守卫（2026-12-15 实测）：
#   D1 SDK 打包落地后**只有一次手工验证**；CI 不覆盖 `AGENTICDSL_INSTALL_SDK=ON`
#   ⇒ 以后谁改根 CMakeLists.txt，SDK 可能**静默坏掉**（下一个下游才会发现）。
#   上一轮真实消费一次性暴露了三处（链接顺序 / 漏装 pdk_chat_session / 守卫解析截断），
#   它们**全部**是这类「只有真消费者才会踩到」的缺陷。
#
# ⚠️ SKIP 语义（不是失败）：
#   - build tree 没有开 `AGENTICDSL_INSTALL_SDK=ON` ⇒ 无安装面可验 ⇒ SKIP；
#   - 独立仓 `hydraforge-pdk` 不在同级目录 ⇒ 无法生成 PDK 包 ⇒ `--consume` SKIP。
#   SKIP 必须**显式打印**（不能静默），否则「守卫没跑」与「守卫跑了通过」分不开。

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MODE="${1:---surface}"
BUILD_DIR="${2:-build-test}"
PDK_REPO="${PDK_REPO:-$ROOT/../hydraforge-pdk}"

RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[0;33m'; NC='\033[0m'
pass() { echo -e "${GREEN}[PASS]${NC} $*"; }
fail() { echo -e "${RED}[FAIL]${NC} $*"; ERRORS=$((ERRORS + 1)); }
skip() { echo -e "${YELLOW}[SKIP]${NC} $*"; exit 0; }
info() { echo -e "${YELLOW}[INFO]${NC} $*"; }

ERRORS=0

case "$MODE" in
  --surface|--consume) ;;
  *) echo "用法: $0 --surface|--consume [build_dir]"; exit 2 ;;
esac

BUILD_DIR="${BUILD_DIR:-$ROOT/$BUILD_DIR}"
[ -d "$BUILD_DIR" ] || skip "build tree 不存在: $BUILD_DIR"

# ── 前置 1：SDK 安装面必须被启用 ────────────────────────────────────────────
CACHE="$BUILD_DIR/CMakeCache.txt"
[ -f "$CACHE" ] || skip "无 CMakeCache.txt: $CACHE"
if ! grep -q "^AGENTICDSL_INSTALL_SDK:BOOL=ON" "$CACHE"; then
  skip "build tree 未开 AGENTICDSL_INSTALL_SDK=ON ⇒ 本 build 无安装面可验"
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/hydraforge-sdk-verify.XXXXXX")"
cleanup() { rm -rf "$WORK"; }
trap cleanup EXIT

PREFIX="$WORK/prefix"
mkdir -p "$PREFIX"

# ── 前置 2：PDK 包（**只有 --consume 需要**它提供 find_dependency(hydraforge_pdk)）──
PDK_SRC=""
if [ "$MODE" = "--surface" ]; then
  info "--surface 档不需要 PDK 包（它只验 SDK 自己的安装面）"
else
  # ⚠️ 独立仓**不是必需的**：`sync-pdk.sh` 的 include/tests/external/CMakeLists.txt 全是
  # 从 monorepo **重新生成**的产物 ⇒ 独立仓只提供 extra_tests/ + examples/（不在安装面内）
  # ⇒ 仓库不在时用空目录起，sync 会自己 seed（`seed_standalone_only_content`）。
  if [ -d "$PDK_REPO" ]; then
    PDK_SRC="$WORK/pdk"
    cp -a "$PDK_REPO" "$PDK_SRC"
  else
    PDK_SRC="$WORK/pdk"
    mkdir -p "$PDK_SRC"
    info "独立仓不存在（$PDK_REPO）⇒ 用空目录生成 PDK 包（sync 会 seed 缺省内容）"
  fi
  # 独立仓的 CMakeLists/头是**生成物**（由 scripts/sync-pdk.sh 产出）⇒ 用离线模式生成一份，
  # 不碰真实独立仓、不 commit、不 push、不跑它的自检（发布路径才需要）。
  rm -rf "$PDK_SRC/include" "$PDK_SRC/tests" "$PDK_SRC/external" "$PDK_SRC/CMakeLists.txt"
  info "生成 PDK 包（离线，不发布）…"
  ( cd "$ROOT" && PDK_SYNC_NO_GIT=1 PDK_SYNC_SKIP_VERIFY=1 \
      PDK_SYNC_WORK_DIR="$PDK_SRC" bash scripts/sync-pdk.sh ) >/dev/null 2>&1 \
    || skip "PDK 离线生成失败（独立仓：$PDK_REPO）"
  cmake -S "$PDK_SRC" -B "$WORK/pdk-build" \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DHYDRAFORGE_PDK_BUILD_TESTS=OFF >/dev/null 2>&1 \
    || fail "PDK configure 失败"
  cmake --install "$WORK/pdk-build" >/dev/null 2>&1 \
    || fail "PDK install 失败"
  pass "PDK 包已安装到 prefix"
fi

# ── 安装 SDK ───────────────────────────────────────────────────────────────
cmake --install "$BUILD_DIR" --prefix "$PREFIX" >/dev/null 2>&1 \
  || fail "SDK install 失败（$BUILD_DIR）"

CFG="$PREFIX/lib/cmake/hydraforge/hydraforgeConfig.cmake"
[ -f "$CFG" ] || fail "Config 缺失: $CFG"
[ -f "$PREFIX/lib/cmake/hydraforge/hydraforgeConfigVersion.cmake" ] \
  || fail "ConfigVersion 缺失"
pass "Config / ConfigVersion 已安装"

# ── 判据 1：Config 里列的**每个**归档都真的装出来了 ──────────────────────
# 缺一个 ⇒ 下游 find_package 成功但**链接期 undefined reference**（离事故很远才发现）。
MISSING=""
for lib in $(grep -oE '/lib[A-Za-z0-9_.+-]+\.a"' "$CFG" | tr -d '"' | sed 's|^/||'); do
  [ -f "$PREFIX/lib/$lib" ] || MISSING="$MISSING $lib"
done
if [ -n "$MISSING" ]; then
  fail "Config 列了但未安装的归档:$MISSING"
else
  pass "Config 列出的归档全部存在（$(grep -c '/lib[A-Za-z0-9_.+-]*\.a"' "$CFG") 个）"
fi

# ── 判据 2：ODR 宏契约必须在 Config 里（下游 TU 靠它与 Runtime 保持一致）────
# ⚠️ 定位必须**按属性块**、不能全文 grep：
#   - 全文 grep 会被「把这行注释掉」骗过（突变体实测：surface 假绿）；
#   - 也会被 **引号字符串里的说明文字**骗过（Config 里那句 FATAL_ERROR 文案就含
#     "LINK_GROUP:RESCAN" 字样）⇒ 必须限定在属性赋值附近。
CFG_NOCOMMENT="$(grep -vE '^[[:space:]]*#' "$CFG")"
if echo "$CFG_NOCOMMENT" \
     | grep -A1 'INTERFACE_COMPILE_DEFINITIONS' \
     | grep -q 'CPPHTTPLIB_OPENSSL_SUPPORT'; then
  pass "Config 带 ODR 宏契约（CPPHTTPLIB_OPENSSL_SUPPORT）"
else
  fail "Config 缺 ODR 宏契约 ⇒ 下游 include httplib.h 会 ODR 违例"
fi

# ── 判据 3：静态链接顺序（系统库必须在归档组**之后**）────────────────────
if echo "$CFG_NOCOMMENT" \
     | grep -A2 'INTERFACE_LINK_LIBRARIES' \
     | grep -q 'LINK_GROUP:RESCAN'; then
  pass "Config 用 LINK_GROUP:RESCAN（静态链接顺序可解析）"
else
  fail "Config 缺 LINK_GROUP:RESCAN ⇒ 归档顺序会退化成依赖方在后"
fi

# ── 判据 4：关键公共头装出来了（下游 include 的路径形态）───────────────────
for h in include/agenticdsl/pdk/chat_session.h \
         include/agenticdsl/contract/itool_registry.h \
         include/core/engine.h \
         include/core/session_manager.h \
         include/core/types/tool_result.h \
         include/common/llm/llm_types.h \
         include/nlohmann/json.hpp \
         include/httplib.h; do
  [ -f "$PREFIX/$h" ] || fail "公共头缺失: $h"
done
[ "$ERRORS" -eq 0 ] && pass "关键公共头齐备（chat_session / engine / session_manager / tool_result / llm_types / nlohmann / httplib）"

# ── 判据 5：SDK 发布的插件（含 model_router）真的装出来了 ─────────────────────
# 口径（pdk-model-router-release-face，2026-12-16）：**model_router 走 SDK 发布路径**
# （standalone pdk.h 不含 model_router.h；见 scripts/sync-pdk.sh 的「入口头差异」）。
# 这里点名断言，防再次静默漏装（此前 pdk/model_router 无 install 规则 ⇒ 装不出）。
for f in lib/pdk/fs_tools/libFSTools.so \
         lib/pdk/shell_tools/libShellTools.so \
         lib/pdk/model_router/libhydraforge_model_router_cost.so \
         lib/pdk/model_router/libhydraforge_model_registry.so; do
  [ -f "$PREFIX/$f" ] || fail "SDK 插件缺失: $f"
done
[ "$ERRORS" -eq 0 ] && pass "SDK 插件已装出（含 model_router 策略 + registry）"

[ "$MODE" = "--surface" ] && { [ "$ERRORS" -eq 0 ] && exit 0 || exit 1; }

# ══ --consume：编译并运行一个真实 consumer ═══════════════════════════════════
CONSUMER="$WORK/consumer"
mkdir -p "$CONSUMER"
cat > "$CONSUMER/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.24)
project(sdk_consumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
find_package(hydraforge REQUIRED)
add_executable(sdk_consumer main.cpp)
target_link_libraries(sdk_consumer PRIVATE hydraforge::runtime)
# 使 consumer 能由 <prefix>/bin 运行（PluginLoader 由可执行文件位置推导 <prefix>/lib/pdk）
install(TARGETS sdk_consumer RUNTIME DESTINATION bin)
EOF
cat > "$CONSUMER/main.cpp" <<'EOF'
// 真实 consumer：下游用 SDK 的最小形态（sdk-consume-guard-coverage，2026-12-16）。
// ① include httplib.h 并要求 ODR 宏 —— 验证 Config 的 INTERFACE_COMPILE_DEFINITIONS 真的传下来了；
// ② LLMProviderFactory::create ⇒ 链接器从 libagenticdsl_common.a 拉进 cloud_adapter.cpp.o
//    ⇒ httplib/SSL 符号需要 OpenSSL ⇒ 验证**静态链接顺序**；
// ③ ToolResult::success ⇒ 归档清单确有 libagenticdsl_common.a；
// ④ PluginLoader 默认发现（sdk-plugin-discovery）：二进制装在 <prefix>/bin/，
//    loader 由 exe 位置推导 <prefix>/lib/pdk 扫 `<name>/` 子目录 ⇒ 加载 fs_tools (+ model_router)
//    ⇒ has_tool("fs/read") / has_tool("model_router/cost")；
// ⑤ `sdk-consume-guard-coverage` AC-1..AC-4：ChatSession（chat + dispose 后拒绝）·
//    set_approval_gate（符号 + 可调用）· SessionManager（open）· InMemoryBus（订阅 + 收到 session.disposed）。
#include <httplib.h>
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#error "ODR contract broken: downstream TU did not get CPPHTTPLIB_OPENSSL_SUPPORT"
#endif
#include <agenticdsl/contract/inmemory_bus.h>
#include <agenticdsl/contract/itool_registry.h>
#include <agenticdsl/plugin/plugin_loader.h>
#include <agenticdsl/pdk/chat_session.h>
#include <common/llm/llm_provider_factory.h>
#include <common/llm/turn_provider_adapter.h>
#include <common/tools/registry.h>
#include <core/session_manager.h>
#include <core/types/tool_result.h>
#include <unistd.h>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stop_token>
#include <string>

namespace {
struct StubTurnProvider : agenticdsl::ITurnProvider {
  agenticdsl::TurnResponse generate(const agenticdsl::TurnRequest&, std::stop_token) override {
    agenticdsl::TurnResponse r;
    r.ok = true;
    r.text = "sdk-consumer-answer";
    r.finish_reason = "stop";
    return r;
  }
};
}  // namespace

int main() {
  agenticdsl::LLMConfig cfg;
  cfg.provider = "mock";
  agenticdsl::LLMProviderFactory factory;
  auto p = factory.create(cfg);
  auto r = agenticdsl::ToolResult::success({{"k", 1}});
  // ADR-AF-005-U3：TurnProviderAdapter 头在 SDK 安装树 + PDK 发布面均可见。
  // （仅 include + 构造，不改变下面的 chat 测试桩。）
  static_assert(sizeof(agenticdsl::TurnProviderAdapter) > 0);

  // ⚠️ 声明顺序：registry 必须**后**于 loader 声明（先析构）—— 它持有插件 .so 内的
  // std::function 目标；loader 析构会 dlclose。
  hydraforge::PluginLoader loader;
  agenticdsl::ToolRegistry registry;
  const std::size_t loaded = loader.load_all(registry);
  const bool has_fs_read = registry.has_tool("fs/read");
  const bool has_model_router = registry.has_tool("model_router/cost");

  // --- ChatSession / approval gate / SessionManager / bus ---
  auto bus = std::make_shared<agenticdsl::InMemoryBus>();
  std::atomic<int> disposed_events{0};
  bus->subscribe("session.disposed",
                 [&](const agenticdsl::BusEvent&) { disposed_events.fetch_add(1); });

  const auto dir = std::filesystem::temp_directory_path() /
                   ("hydraforge_sdk_consumer_" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  agenticdsl::SessionManager mgr(dir);
  mgr.open("sdk_consumer_sess");

  hydraforge::pdk::AgentConfig agent;
  agent.provider = "mock";
  agent.enable_turn_loop = true;
  hydraforge::pdk::SessionConfig sess_cfg;
  sess_cfg.persist_dir = dir.string();
  sess_cfg.enable_input_thread = false;
  hydraforge::pdk::ChatSession session(nullptr, bus, &registry, agent, sess_cfg,
                                       nullptr, nullptr, nullptr, nullptr, &mgr);
  session.set_model_capabilities(true);
  // ADR-AF-005-U3：SDK 公共面 streaming 入口（符号 + 可调用；不触发真实流式请求）。
  if (p) session.set_llm_provider(*p, /*enable_streaming=*/false);
  session.set_provider(std::make_shared<StubTurnProvider>());
  // 审批门：只验证符号可链接 + setter 可调用（不触发真实审批交互）。
  session.set_approval_gate([](const auto&, const auto&) { return false; });

  const auto chat_res = session.chat("hello");
  const bool chat_ok = chat_res.success && chat_res.response == "sdk-consumer-answer";
  session.dispose();
  const auto after = session.chat("after dispose");
  const bool disposed_ok = !after.success && after.error_message == "session disposed";
  bus->wait_for_drain();
  const bool bus_ok = disposed_events.load() == 1;

  std::printf("sdk_consumer OK: provider=%s json=%s plugins_loaded=%zu has_fs_read=%s "
              "has_model_router=%s chat=%s disposed=%s bus=%s\n",
              p ? "created" : "null", r.to_json().dump().c_str(), loaded,
              has_fs_read ? "yes" : "no", has_model_router ? "yes" : "no",
              chat_ok ? "yes" : "no", disposed_ok ? "yes" : "no", bus_ok ? "yes" : "no");
  return (p && has_fs_read && has_model_router && chat_ok && disposed_ok && bus_ok) ? 0 : 1;
}
EOF

info "配置并构建 consumer…"
if ! cmake -S "$CONSUMER" -B "$CONSUMER/b" -DCMAKE_PREFIX_PATH="$PREFIX" >/dev/null 2>&1; then
  fail "consumer configure 失败"
elif ! cmake --build "$CONSUMER/b" -j"$(nproc)" >/dev/null 2>&1; then
  fail "consumer 构建失败（多半是链接面缺东西）"
else
  pass "consumer 编译 + 链接通过"
  # 安装到 <prefix>/bin 再运行：PluginLoader 的默认发现由**可执行文件位置**推导
  # <prefix>/lib/pdk（AC-1：不设 HYDRAFORGE_PLUGIN_PATH、不手拼 per-plugin 路径）。
  if ! cmake --install "$CONSUMER/b" --prefix "$PREFIX" >/dev/null 2>&1; then
    fail "consumer install 失败"
  elif OUT="$("$PREFIX/bin/sdk_consumer" 2>&1)"; then
    pass "consumer 运行通过：$OUT"
  else
    fail "consumer 运行失败: $OUT"
  fi
fi

[ "$ERRORS" -eq 0 ] && { echo -e "${GREEN}SDK 包校验通过${NC}"; exit 0; }
echo -e "${RED}SDK 包校验失败：${ERRORS} 项${NC}"
exit 1
