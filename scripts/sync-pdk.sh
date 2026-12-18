#!/usr/bin/env bash
# scripts/sync-pdk.sh
# 文件头注释
# 功能描述: 将 HydraForge monorepo 的 PDK 源文件同步到独立的 hydraforge-pdk 发布仓库
#          (Option C: vendored + 单独发布 repo, ADR-0021 §7 Dual-Repo Policy)
#
#          工作流:
#          1. 准备待发布工作目录（默认临时 clone 到 /tmp/hydraforge-pdk-sync；
#             可用 PDK_SYNC_WORK_DIR 指向持久目录，如 /workspace/main/hydraforge-pdk —— 
#             已存在则 git pull 增量而非重 clone。⚠️ 持久目录里请勿手工改动：
#             commit_and_push 是 git add -A，任何本地改动都会被发布）
#          2. 从 monorepo pdk/ + include/agenticdsl/pdk/ 拷贝源文件
#          3. 同步 nlohmann_json + Catch2 bundled headers
#          4. 在临时目录 git commit + push 到 chisuhua/hydraforge-pdk
#
# 设计依据: ADR-0021 §7 Dual-Repo Policy + plan §Sprint 4 T4b
# 作者: AgenticDSL Phase 1 Sprint 4
# 最后修改日期: 2026-06-19

set -euo pipefail

# === 配置 ===
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MONOREPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
WORK_DIR="${PDK_SYNC_WORK_DIR:-/tmp/hydraforge-pdk-sync}"
STANDALONE_REPO="${PDK_STANDALONE_REPO:-git@github.com:chisuhua/hydraforge-pdk.git}"
STANDALONE_BRANCH="${PDK_STANDALONE_BRANCH:-main}"
DRY_RUN="${PDK_SYNC_DRY_RUN:-0}"
# PDK_SYNC_NO_GIT=1 — 离线全量生成: 跳过 clone/pull 与 commit/push，但仍生成完整树 + 验证。
# ⚠️ set -u 生效 ⇒ 必须在这里给默认值，否则任何 `${PDK_SYNC_NO_GIT}` 引用都会因未定义而退出。
PDK_SYNC_NO_GIT="${PDK_SYNC_NO_GIT:-0}"
# PDK_SYNC_SKIP_VERIFY=1 — 只生成，**不跑** verify_standalone_build（构建 + ctest + examples）。
# 用途：本地「安装面校验」需要一份可安装的树，但不需要重复验证独立仓自身能构建
#       （那件事由发布路径承担）。发布时**必须**保持默认 0。
PDK_SYNC_SKIP_VERIFY="${PDK_SYNC_SKIP_VERIFY:-0}"

# Monorepo 路径
# PDK 头文件实际位置: include/agenticdsl/pdk/ (canonical)
# pdk/ 子目录仅含 CMakeLists.txt + hydraforge/pdk/pdk.h (forward stub)
SRC_INCLUDE_DIR="${MONOREPO_ROOT}/include/agenticdsl/pdk"
SRC_CATCH_H="${MONOREPO_ROOT}/tests/catch_amalgamated.hpp"
SRC_CATCH_CPP="${MONOREPO_ROOT}/tests/catch_amalgamated.cpp"
SRC_NLOHMANN="${MONOREPO_ROOT}/external/nlohmann_json/single_include/nlohmann/json.hpp"

# Monorepo contract 头源路径
SRC_CONTRACT_DIR="${MONOREPO_ROOT}/include/agenticdsl/contract"

# Standalone 测试源（**在 monorepo 里**，不再依赖 /tmp 引导目录 —— 历史上它只存在于
# /tmp/opencode/hydraforge-pdk-extract/，该目录消失后每次 sync 都会「rm -rf tests/ 但不补回」
# ⇒ 已发布仓库静默丢掉测试覆盖，见 099ef7c 删掉了 2f9fa2c 建的 tests/test_pdk_macros_standalone.cpp）
SRC_STANDALONE_TEST="${MONOREPO_ROOT}/tests/pdk/test_pdk_macros_standalone.cpp"

# PDK 头的**传递依赖**（header-only，但 `#include` 的是 monorepo 内部路径）⇒ 必须一起发布，
# 否则独立仓库编译失败：tool_macros.h → common/policy/execution_policy.h + agenticdsl/tools/schema_generation.h。
# 格式: "<monorepo 相对路径>|<standalone include 下的目标路径>"
#
# ⚠️ 2026-12-15 扩充（`pdk-standalone-header-closure` (b) 项 —— contract 面的 src/ 依赖）：
# 17 个 contract 头的 include 闭包里含 4 个 **src/ 内部头**（llm_tool / llm_types /
# llm_config / tool_result）⇒ 不发布它们，**已发布的 contract 头在独立仓里编不过**
# （实测：itool_registry.h / i_llm_provider_decorator.h / bus_event.h / itool_hook_registry.h）。
# ⇒ 一并发布（src/ → include/ 的路径映射），使独立仓的 contract 面**自足**。
PDK_HEADER_DEPS=(
  "src/common/policy/execution_policy.h|include/common/policy/execution_policy.h"
  "include/agenticdsl/tools/schema_generation.h|include/agenticdsl/tools/schema_generation.h"
  # ↓ 2026-12-15 新增：contract 面的 src/ 依赖（(b) 项）
  "src/common/llm/llm_tool.h|include/common/llm/llm_tool.h"
  "src/common/llm/llm_types.h|include/common/llm/llm_types.h"
  "src/common/llm/llm_config.h|include/common/llm/llm_config.h"
  "src/core/types/tool_result.h|include/core/types/tool_result.h"
  # ↓ 2026-12-18 新增（ADR-AF-005-U3）：streaming 开启面类型进发布面
  "src/common/llm/turn_provider_adapter.h|include/common/llm/turn_provider_adapter.h"
)

# PDK 独立仓**额外发布**的公共头（`pdk-standalone-header-closure` (a) 项）
# —— 格式: "相对 monorepo include/ 的路径"（发布到独立仓同名路径）。
# ⚠️ 这 5 个是 17 个 contract 头的 include 闭包成员，但**不在** PDK_CONTRACT_DEPS 里
#    （它们分处 contract/ pdk/ types/ 三个目录，而 PDK_CONTRACT_DEPS 只收 contract/ 下的裸文件名）
# ⇒ 不发布它们，contract 面在独立仓里编不过（iextension_registry.h → icommand_registry.h
#    → command_macros.h；ievaluator.h → reward_signal.h / execution_trace.h）。
PDK_EXTRA_PUBLIC_HEADERS=(
  "agenticdsl/contract/bus_event.h"
  "agenticdsl/contract/icommand_registry.h"
  "agenticdsl/pdk/command_macros.h"
  "agenticdsl/types/execution_trace.h"
  "agenticdsl/types/reward_signal.h"
  # ↓ 2026-12-18（ADR-AF-005-U3）：TurnProviderAdapter 的可选 tool-call delta 契约依赖；
  #   不在 17 头 PDK_CONTRACT_DEPS 里（可选扩展点），但发布头 `turn_provider_adapter.h`
  #   include 它 ⇒ 必须一起发布。
  "agenticdsl/contract/iturn_provider_tool_call_delta.h"
)

# 独立仓**自有**的 pdk 入口头（standalone 形态 —— 与 monorepo 的同名头**不是同一份文件**：
# agent_macros.h 是 sync 生成的带 stub 版，pdk.h 是生成的转发版）⇒ 守卫的期望集合必须
# 知道它们，否则它们会被判成「发了不该发的」。
PDK_STANDALONE_ENTRY_HEADERS=(
  "pdk.h"
  "tool_macros.h"
  "agent_macros.h"
  "safe_exec.h"
)

# PDK_CONTRACT_DEPS — 实测 17 头 (2026-09-21 grep 枚举, 2026-11-30 增 4 头, 2026-12-01 增 1 头, 2026-12-03 增 1 头)
# chat_session.h 依赖 (10): ilogger / iinput_source / iinteraction_bus / itool_registry / resume_token / timer_service
#                          + illm_turn (ADR-0090 harness turn 体) / llm_protocol (illm_turn 的协议类型依赖)
#                          + tool_exposure_policy (1.4b2 暴露度策略) / tool_approval (1.4b3 审批门签名)
#                          + iextension_registry (Pi #53 扩展注册对象 —— chat_session 转发扩展面)
# cross_cutting 依赖 (5): ievaluator / itool_hook_registry / iagent_hook_registry / iagent_registry / i_llm_provider_decorator
# Phase 2.0 依赖 (1): model_catalog (最小模型目录 —— 2.2 的压缩阈值按物理模型窗口计算)
# 设计依据: openspec/changes/sync-pdk-contract-header/design.md D1 (硬编码 + drift-guard)
# 维护: 新增 contract include 时同步扩展; drift-guard 测试 (tests/test_sync_pdk_contract.sh) 锁定 ⊆ 关系
PDK_CONTRACT_DEPS=(
  "ilogger.h"
  "iinput_source.h"
  "iinteraction_bus.h"
  "itool_registry.h"
  "resume_token.h"
  "timer_service.h"
  "illm_turn.h"
  "llm_protocol.h"
  "tool_exposure_policy.h"
  "tool_approval.h"
  "ievaluator.h"
  "itool_hook_registry.h"
  "iagent_hook_registry.h"
  "iagent_registry.h"
  "i_llm_provider_decorator.h"
  "model_catalog.h"
  "iextension_registry.h"
)

# === 颜色输出 ===
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

log_info() { echo -e "${BLUE}[INFO]${NC} $*"; }
log_warn() { echo -e "${YELLOW}[WARN]${NC} $*" >&2; }
log_error() { echo -e "${RED}[ERROR]${NC} $*" >&2; }
log_ok() { echo -e "${GREEN}[OK]${NC} $*"; }

# === 前置检查 ===
preflight_check() {
  log_info "Running preflight checks..."

  local errors=0

  # 检查 monorepo 源文件存在
  if [[ ! -d "${SRC_INCLUDE_DIR}" ]]; then
    log_error "Monorepo include/agenticdsl/pdk/ not found: ${SRC_INCLUDE_DIR}"
    errors=$((errors + 1))
  fi
  if [[ ! -f "${SRC_CATCH_H}" ]]; then
    log_warn "Catch2 header not found: ${SRC_CATCH_H} (will skip Catch2 bundling)"
  fi
  if [[ ! -f "${SRC_NLOHMANN}" ]]; then
    log_error "nlohmann_json not found: ${SRC_NLOHMANN}"
    errors=$((errors + 1))
  fi

  # 检查 git 可达性
  if ! command -v git >/dev/null 2>&1; then
    log_error "git not found in PATH"
    errors=$((errors + 1))
  fi

  if [[ ${errors} -gt 0 ]]; then
    log_error "Preflight failed with ${errors} error(s)"
    exit 1
  fi
  log_ok "Preflight passed"
}

# === 准备临时工作目录 ===
prepare_workdir() {
  log_info "Preparing workdir: ${WORK_DIR}"

  # PDK_SYNC_NO_GIT=1 — 离线模式: 不 clone / 不 pull（WORK_DIR 必须已存在）。
  # 用途: sandbox / CI 无 SSH 凭据时**完整生成**一次独立仓树（含 CMakeLists / README）
  #       并跑 verify_standalone_build，但不 commit / 不 push。
  # 与 PDK_SYNC_DRY_RUN 的区别: DRY_RUN 只同步 contract 头就退出（不生成 CMakeLists）。
  if [[ "${PDK_SYNC_NO_GIT}" == "1" ]]; then
    if [[ ! -d "${WORK_DIR}" ]]; then
      log_error "PDK_SYNC_NO_GIT=1 要求 WORK_DIR 已存在: ${WORK_DIR}"
      exit 1
    fi
    log_info "PDK_SYNC_NO_GIT=1: 跳过 git clone/pull，直接使用 ${WORK_DIR}"
    return 0
  fi

  if [[ -d "${WORK_DIR}" ]]; then
    log_info "Existing workdir found, pulling latest..."
    (cd "${WORK_DIR}" && \
      git checkout "${STANDALONE_BRANCH}" >/dev/null 2>&1 && \
      git pull origin "${STANDALONE_BRANCH}" >/dev/null 2>&1) || \
      { log_error "Failed to update existing workdir"; exit 1; }
  else
    log_info "Cloning standalone repo..."
    git clone "${STANDALONE_REPO}" "${WORK_DIR}" >/dev/null 2>&1 || \
      { log_error "Failed to clone ${STANDALONE_REPO}"; exit 1; }
    (cd "${WORK_DIR}" && git checkout "${STANDALONE_BRANCH}" >/dev/null 2>&1) || \
      { log_error "Failed to checkout ${STANDALONE_BRANCH}"; exit 1; }
  fi
}

# === 同步文件 ===
sync_files() {
  log_info "Syncing files from monorepo..."

  local pdk_version
  pdk_version=$(grep -oP 'HYDRAFORGE_PDK_VERSION\s+"\K[^"]+' "${SRC_INCLUDE_DIR}/pdk.h" 2>/dev/null || echo "0.3.0")
  local pdk_major pdk_minor pdk_patch
  IFS=. read -r pdk_major pdk_minor pdk_patch <<< "${pdk_version}"
  log_info "Detected PDK version: ${pdk_version}"

  # 1. 清理 standalone 旧文件 (保留 .git, README.md, LICENSE 等)
  rm -rf "${WORK_DIR}/include" "${WORK_DIR}/tests" "${WORK_DIR}/external" \
         "${WORK_DIR}/CMakeLists.txt"
  mkdir -p "${WORK_DIR}/include/hydraforge/pdk" \
           "${WORK_DIR}/tests" \
           "${WORK_DIR}/external/nlohmann_json/single_include/nlohmann"

  # 2. 复制 PDK 头文件 (tool_macros.h + safe_exec.h 直接复制, 无 monorepo 依赖)
  cp "${SRC_INCLUDE_DIR}/tool_macros.h"  "${WORK_DIR}/include/hydraforge/pdk/"
  cp "${SRC_INCLUDE_DIR}/safe_exec.h"    "${WORK_DIR}/include/hydraforge/pdk/"
  log_ok "Copied 2 PDK headers (tool_macros + safe_exec) to include/hydraforge/pdk/"

  # 2b. agent_macros.h 特殊处理: monorepo 版本 include monorepo 内部
  #     (agenticdsl/contract/iinteraction_bus.h + core/engine.h 等),
  #     standalone 版本必须替换为前向声明 + minimal stubs。
  cp "${SRC_INCLUDE_DIR}/agent_macros.h" "${WORK_DIR}/include/hydraforge/pdk/.agent_macros.h.monorepo.tmp"
  cat > "${WORK_DIR}/include/hydraforge/pdk/agent_macros.h" << 'AGENT_MACROS_EOF'
// include/hydraforge/pdk/agent_macros.h (standalone version)
// 文件头注释
// 功能描述: DEFINE_AGENT 宏 — Agent 循环脚手架 (ADR-0021 §3.2, 独立仓库版本)
//          展开为 class XXXAgent 含 run(prompt) 方法。MVP 仅支持 React 循环。
// 设计依据: ADR-0021 + openspec/changes/2026-07-07-pdk-skeleton
// 注: 此文件由 scripts/sync-pdk.sh 自动生成 (从 monorepo 版本转换),
//     勿手动编辑。monorepo 原版在 include/agenticdsl/pdk/agent_macros.h

#pragma once

// Standalone 版本: 使用前向声明 + minimal stubs (无 monorepo Runtime 依赖)
// 真实使用需链接 HydraForge Runtime (find_package(hydraforge))

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <utility>

namespace agenticdsl {

// 前向声明 Runtime 类型 (Phase 2 链接时由 HydraForge Runtime 提供完整定义)
class DSLEngine;
class SimpleCognitiveOrchestrator;
class IInteractionBus;

// Minimal ToolResult stub (用于 standalone MVP, Phase 2 替换为 Runtime 版本)
struct ToolResult {
  bool ok = false;
  nlohmann::json data = nlohmann::json::object();
  nlohmann::json meta = nlohmann::json::object();
};

} // namespace agenticdsl

namespace hydraforge::pdk {

enum class AgentLoopType {
  React,
  PlanExecute,
  ForkJoin,
};

#define DEFINE_AGENT(name, loop_type)                                                  \
  static_assert(loop_type == ::hydraforge::pdk::AgentLoopType::React,                  \
                "DEFINE_AGENT MVP only supports AgentLoopType::React. "                 \
                "PlanExecute / ForkJoin are Phase 2 TODO(ADR-0021).");                    \
  class name##Agent {                                                                  \
   public:                                                                             \
    name##Agent(std::unique_ptr<agenticdsl::DSLEngine> engine,                         \
                std::shared_ptr<agenticdsl::IInteractionBus> bus)                      \
        : engine_(std::move(engine)), bus_(std::move(bus)) {}                           \
    agenticdsl::ToolResult run(const std::string& prompt) {                             \
      if (!engine_) {                                                                  \
        agenticdsl::ToolResult err;                                                    \
        err.meta["error_message"] = "Agent DSLEngine is null";                         \
        return err;                                                                    \
      }                                                                                \
      agenticdsl::ToolResult result;                                                   \
      result.ok = true;                                                                \
      result.meta["prompt"] = prompt;                                                  \
      result.meta["note"] = "DEFINE_AGENT standalone MVP: orch not invoked";            \
      return result;                                                                  \
    }                                                                                  \
   private:                                                                            \
    std::unique_ptr<agenticdsl::DSLEngine> engine_;                                   \
    std::shared_ptr<agenticdsl::IInteractionBus> bus_;                                 \
  };

} // namespace hydraforge::pdk
AGENT_MACROS_EOF
  # ⚠️ 临时对照文件必须删掉: 它在 `include/hydraforge/pdk/` 下 ⇒ 会随
  #    install(DIRECTORY include/) 一起进安装树（2026-12-14 实测：装出
  #    `include/hydraforge/pdk/.agent_macros.h.monorepo.tmp`）。.gitignore 只挡 git，不挡 install。
  rm -f "${WORK_DIR}/include/hydraforge/pdk/.agent_macros.h.monorepo.tmp"
  log_ok "Generated standalone agent_macros.h (with stubs)"

  # 3. 生成 standalone 版本的 pdk.h (引用 hydraforge/pdk/ 路径)
  cat > "${WORK_DIR}/include/hydraforge/pdk/pdk.h" << 'PDK_H_EOF'
// include/hydraforge/pdk/pdk.h (standalone version)
// 文件头注释
// 功能描述: PDK 统一入口 (独立仓库版本, ADR-0021 §7)
//          引用 3 个子头 + 版本宏
// 设计依据: ADR-0021 + openspec/changes/2026-07-07-pdk-skeleton
// 注: 此文件由 scripts/sync-pdk.sh 自动生成, 勿手动编辑
//     (monorepo 路径在 include/agenticdsl/pdk/pdk.h)

#pragma once

#include <hydraforge/pdk/tool_macros.h>
#include <hydraforge/pdk/agent_macros.h>
#include <hydraforge/pdk/safe_exec.h>

// PDK 版本 (与 monorepo 同步, 由 sync-pdk.sh 注入)
#ifndef HYDRAFORGE_PDK_VERSION
#define HYDRAFORGE_PDK_VERSION_MAJOR @PDK_VERSION_MAJOR@
#define HYDRAFORGE_PDK_VERSION_MINOR @PDK_VERSION_MINOR@
#define HYDRAFORGE_PDK_VERSION_PATCH @PDK_VERSION_PATCH@
#define HYDRAFORGE_PDK_VERSION "@PDK_VERSION@"
#endif
PDK_H_EOF
  # 注入版本号（heredoc 是 quoted ⇒ 占位符 + sed，来源 = monorepo pdk.h 的 HYDRAFORGE_PDK_VERSION）
  sed -i "s/@PDK_VERSION_MAJOR@/${pdk_major}/g; s/@PDK_VERSION_MINOR@/${pdk_minor}/g; s/@PDK_VERSION_PATCH@/${pdk_patch}/g; s/@PDK_VERSION@/${pdk_version}/g" "${WORK_DIR}/include/hydraforge/pdk/pdk.h"
  log_ok "Generated standalone pdk.h (v${pdk_version})"

  # 4. 复制 Catch2 bundled headers (用于 standalone 测试)
  if [[ -f "${SRC_CATCH_H}" ]]; then
    cp "${SRC_CATCH_H}" "${WORK_DIR}/tests/catch_amalgamated.hpp"
    log_ok "Copied catch_amalgamated.hpp"
  fi
  if [[ -f "${SRC_CATCH_CPP}" ]]; then
    cp "${SRC_CATCH_CPP}" "${WORK_DIR}/tests/catch_amalgamated.cpp"
    log_ok "Copied catch_amalgamated.cpp"
  fi

  # 5. 复制 nlohmann_json bundled header
  if [[ -f "${SRC_NLOHMANN}" ]]; then
    cp "${SRC_NLOHMANN}" "${WORK_DIR}/external/nlohmann_json/single_include/nlohmann/json.hpp"
    log_ok "Copied nlohmann_json header"
  fi

  # 6. 复制 CMakeLists.txt (来自 extract repo, 用 sed 调整路径)
  cat > "${WORK_DIR}/CMakeLists.txt" << 'CMAKE_EOF'
# hydraforge-pdk — independent repo CMakeLists
# 功能描述: PDK 独立仓库根 CMakeLists (K3 决策, ADR-0021 §2.2)
#          此文件由 scripts/sync-pdk.sh 自动生成, 勿手动编辑
# 设计依据: ADR-0021 + openspec/changes/2026-07-07-pdk-skeleton
# 作者: AgenticDSL Phase 1 Sprint 4 (T4b)

cmake_minimum_required(VERSION 3.20)
project(hydraforge_pdk VERSION @PDK_VERSION@ LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# --- PDK INTERFACE 库 (header-only) ---
add_library(hydraforge_pdk INTERFACE)
add_library(hydraforge::pdk ALIAS hydraforge_pdk)
# 导出名: 让下游拿到 `hydraforge::pdk`（而不是 hydraforge::hydraforge_pdk）
set_target_properties(hydraforge_pdk PROPERTIES EXPORT_NAME pdk)

target_include_directories(hydraforge_pdk INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_compile_features(hydraforge_pdk INTERFACE cxx_std_23)

# nlohmann_json 依赖 (bundled, 独立仓库版本)
# ⚠️ 必须用 BUILD_INTERFACE 包裹: 裸绝对源码路径在 install(EXPORT) 生成时会被
#    CMake 判为 "prefixed in the source directory" 而 generate 失败。
#    安装面走 install(DIRECTORY ...) 把 nlohmann 放进 <prefix>/include ⇒ INSTALL_INTERFACE:include 已覆盖。
target_include_directories(hydraforge_pdk INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/external/nlohmann_json/single_include>
  $<INSTALL_INTERFACE:include>
)

# --- 测试 (独立仓库验证) ---
option(HYDRAFORGE_PDK_BUILD_TESTS "Build PDK standalone tests" ON)
if(HYDRAFORGE_PDK_BUILD_TESTS)
  enable_testing()

  # Standalone 测试 (不需要 Runtime, 仅测试 PDK 自身契约)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_pdk_macros_standalone.cpp")
    add_executable(test_pdk_macros
      tests/test_pdk_macros_standalone.cpp
      tests/catch_amalgamated.cpp
    )
    target_link_libraries(test_pdk_macros PRIVATE hydraforge_pdk)
    target_include_directories(test_pdk_macros PRIVATE tests)
    target_compile_definitions(test_pdk_macros PRIVATE
      CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
      HYDRAFORGE_PDK_STANDALONE=1
    )
    add_test(NAME test_pdk_macros COMMAND test_pdk_macros)
    message(STATUS "[hydraforge_pdk] test_pdk_macros registered")
  endif()

  # --- 独立仓**自有**的额外测试（extra_tests/，自带 TEST_CASE，只存在于独立仓）---
  # ⚠️ 这两个目录（extra_tests/ examples/）**不在** sync 的清理列表里 ⇒ 同步不会覆盖它们。
  #    改动请直接在独立仓里做（不要放回 monorepo）。
  file(GLOB HYDRAFORGE_PDK_EXTRA_TESTS "${CMAKE_CURRENT_SOURCE_DIR}/extra_tests/test_*.cpp")
  foreach(_pdk_extra ${HYDRAFORGE_PDK_EXTRA_TESTS})
    get_filename_component(_pdk_name ${_pdk_extra} NAME_WE)
    add_executable(${_pdk_name} ${_pdk_extra} tests/catch_amalgamated.cpp)
    target_link_libraries(${_pdk_name} PRIVATE hydraforge_pdk)
    target_include_directories(${_pdk_name} PRIVATE tests extra_tests)
    target_compile_definitions(${_pdk_name} PRIVATE
      CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
      HYDRAFORGE_PDK_STANDALONE=1
    )
    add_test(NAME ${_pdk_name} COMMAND ${_pdk_name})
    message(STATUS "[hydraforge_pdk] extra test registered: ${_pdk_name}")
  endforeach()
endif()

# --- 独立仓**自有**的示例程序（examples/，自带 main，只编译不运行）---
file(GLOB HYDRAFORGE_PDK_EXAMPLES "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp")
foreach(_pdk_example ${HYDRAFORGE_PDK_EXAMPLES})
  get_filename_component(_pdk_name ${_pdk_example} NAME_WE)
  add_executable(${_pdk_name} ${_pdk_example})
  target_link_libraries(${_pdk_name} PRIVATE hydraforge_pdk)
  message(STATUS "[hydraforge_pdk] example registered: ${_pdk_name}")
endforeach()

# --- 安装规则 + find_package 支持 (2026-12-14: 让下游 `find_package(hydraforge_pdk)` 真正可用) ---
include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(HYDRAFORGE_PDK_CMAKE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/hydraforge_pdk")

install(TARGETS hydraforge_pdk EXPORT hydraforge_pdkTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
# bundled nlohmann 随包分发 ⇒ 下游零额外依赖
install(DIRECTORY external/nlohmann_json/single_include/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(EXPORT hydraforge_pdkTargets
        FILE hydraforge_pdkTargets.cmake
        NAMESPACE hydraforge::
        DESTINATION ${HYDRAFORGE_PDK_CMAKE_DIR})

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/hydraforge_pdkConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)

# Config 本体: PDK 是 header-only + bundled nlohmann ⇒ 无外部依赖, 不需要 find_dependency。
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/hydraforge_pdkConfig.cmake"
"include(CMakeFindDependencyMacro)\n"
"include(\"\${CMAKE_CURRENT_LIST_DIR}/hydraforge_pdkTargets.cmake\")\n"
"set(hydraforge_pdk_VERSION \"${PROJECT_VERSION}\")\n")

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/hydraforge_pdkConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/hydraforge_pdkConfigVersion.cmake"
  DESTINATION ${HYDRAFORGE_PDK_CMAKE_DIR})
CMAKE_EOF

  # 6a. 注入版本号（heredoc 是 quoted ⇒ 用占位符 + sed，避免误展开 CMake 的 ${...}）
  if sed --version >/dev/null 2>&1; then
    sed -i "s/@PDK_VERSION@/${pdk_version}/g" "${WORK_DIR}/CMakeLists.txt"
  else
    sed -i '' "s/@PDK_VERSION@/${pdk_version}/g" "${WORK_DIR}/CMakeLists.txt"
  fi
  log_ok "Injected PDK version ${pdk_version} into CMakeLists.txt"
  log_ok "Generated standalone CMakeLists.txt"

  # 6b. 复制 PDK 头的**传递依赖**（monorepo 内部路径的 header-only 头）
  #     ⚠️ 缺一个就会让独立仓库编译失败（历史现象：`common/policy/execution_policy.h: No such file`）
  local dep src dst
  for dep in "${PDK_HEADER_DEPS[@]}"; do
    src="${MONOREPO_ROOT}/${dep%%|*}"
    dst="${WORK_DIR}/${dep##*|}"
    if [[ ! -f "${src}" ]]; then
      log_error "PDK header dependency missing: ${src}"
      exit 1
    fi
    mkdir -p "$(dirname "${dst}")"
    cp "${src}" "${dst}"
    log_ok "Copied header dep: ${dep##*|}"
  done

  # 7. 复制 standalone test（源 = monorepo tests/pdk/ ⇒ 不再依赖 /tmp 引导目录）
  #    ⚠️ 缺失即 fail-fast：`rm -rf tests/` 已经清掉仓库里的旧测试，静默跳过会让
  #      已发布仓库**丢掉测试覆盖**（历史事故：099ef7c）。
  if [[ ! -f "${SRC_STANDALONE_TEST}" ]]; then
    log_error "Standalone test source missing: ${SRC_STANDALONE_TEST}"
    log_error "(它是 PDK 双仓契约的一部分 —— 缺失会导致已发布仓库没有测试)"
    exit 1
  fi
  cp "${SRC_STANDALONE_TEST}" "${WORK_DIR}/tests/"
  log_ok "Copied standalone test (from monorepo tests/pdk/)"

  # 8. 独立仓**自有**内容的引导（只在目录不存在时创建 ⇒ 之后的改动不会被覆盖）
  #    ⚠️ `extra_tests/` 与 `examples/` **不在**清理列表里 ⇒ sync 只补水，不覆盖。
  seed_standalone_only_content
}

# === 独立仓自有内容（extra_tests/ + examples/）===
# 这两类内容**只存在于 hydraforge-pdk**（不在 monorepo），因此：
#   - sync 不删除它们（清理列表只有 include/ tests/ external/ CMakeLists.txt）；
#   - 生成的 CMakeLists 会自动 glob 并构建/注册它们 ⇒ 不会 bit-rot；
#   - 这里只在**目录缺失**时放一份起步内容，已有内容一律不动。
seed_standalone_only_content() {
  local extra_dir="${WORK_DIR}/extra_tests"
  local example_dir="${WORK_DIR}/examples"

  if [[ ! -d "${extra_dir}" ]]; then
    mkdir -p "${extra_dir}"
    cat > "${extra_dir}/README.md" << 'EXTRA_README_EOF'
# extra_tests/ — 本仓自有的测试

- 只属于 **hydraforge-pdk**（不在 HydraForge monorepo 里），**同步不会覆盖**。
- `test_*.cpp` 会被根 `CMakeLists.txt` 自动发现：各自链接 `tests/catch_amalgamated.cpp`
  （它已提供 `main`）、注册进 CTest，并在 `scripts/sync-pdk.sh` 的验证步骤里被执行。
- 依赖：只能 include `include/hydraforge/pdk/**` + `include/agenticdsl/contract/**`
  + `external/nlohmann_json/**`（不得引用 monorepo 的 `core/`、`src/`）。

```bash
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure
```
EXTRA_README_EOF

    cat > "${extra_dir}/test_tool_metadata_standalone.cpp" << 'EXTRA_TEST_EOF'
// extra_tests/test_tool_metadata_standalone.cpp
// 功能描述：本仓自有测试 —— DECLARE_TOOL 的**元数据**形态（category / approval / domain）
//          与 SafeExec 的链式配置。属于 hydraforge-pdk，sync 不会覆盖。
// 最后修改日期：2026-12-05

#include "catch_amalgamated.hpp"

#include "hydraforge/pdk/pdk.h"  // 版本宏定义在这里；tool_macros/safe_exec 由它一并引入

#include <chrono>
#include <stdexcept>
#include <string>

using namespace hydraforge::pdk;

DECLARE_TOOL(meta_write_tool, "写入示例", WriteFile, "always",
  return __pdk_args;
)

DECLARE_TOOL(meta_yolo_tool, "无需审批示例", Execute, "yolo",
  throw std::runtime_error("boom");
)

TEST_CASE("DECLARE_TOOL carries security metadata (standalone)",
          "[pdk][standalone][metadata]") {
  REQUIRE(tool_spec_meta_write_tool.name == "meta_write_tool");
  // 宏把 name/description 一起写进 ToolMetadata（domain 固定 "plugin"）。
  REQUIRE(tool_spec_meta_write_tool.metadata.name == "meta_write_tool");
  REQUIRE(tool_spec_meta_write_tool.metadata.description == "写入示例");
  REQUIRE(tool_spec_meta_write_tool.metadata.domain == "plugin");
  REQUIRE(tool_spec_meta_write_tool.metadata.category ==
          ::agenticdsl::ToolCategory::WriteFile);

  // approval 策略字符串是**有语义**的（make_approval 映射到真实结构）：
  //   always ⇒ plan/agent/yolo 全审且 force_approval_always；yolo ⇒ 仅 yolo 审、不 force。
  REQUIRE(tool_spec_meta_write_tool.metadata.approval.requires_approval_in_plan);
  REQUIRE(tool_spec_meta_write_tool.metadata.approval.requires_approval_in_agent);
  REQUIRE(tool_spec_meta_write_tool.metadata.approval.force_approval_always);
  REQUIRE_FALSE(tool_spec_meta_yolo_tool.metadata.approval.requires_approval_in_plan);
  REQUIRE_FALSE(tool_spec_meta_yolo_tool.metadata.approval.requires_approval_in_agent);
  REQUIRE(tool_spec_meta_yolo_tool.metadata.approval.requires_approval_in_yolo);
  REQUIRE_FALSE(tool_spec_meta_yolo_tool.metadata.approval.force_approval_always);
}

TEST_CASE("DECLARE_TOOL handler errors become JSON, not exceptions (standalone)",
          "[pdk][standalone][metadata]") {
  const auto out = tool_handler_meta_yolo_tool(nlohmann::json::object());
  REQUIRE(out.contains("error"));
  REQUIRE(out["error"] == "boom");
  // 成功路径把入参原样返回（handler body 是 `return __pdk_args;`）。
  const auto ok = tool_handler_meta_write_tool(nlohmann::json{{"path", "/tmp/x"}});
  REQUIRE(ok["path"] == "/tmp/x");
  REQUIRE_FALSE(ok.contains("error"));
}

TEST_CASE("SafeExec chains configuration without allocating per call (standalone)",
          "[pdk][standalone][safe_exec]") {
  SafeExec exec;
  REQUIRE(&exec.with_layer_profile(1) == &exec);
  REQUIRE(exec.with_timeout(std::chrono::milliseconds(250)).timeout() ==
          std::chrono::milliseconds(250));
  REQUIRE(exec.grace_period() == std::chrono::milliseconds(50));  // 默认 grace

  const int value = exec.run([] { return 7; });
  REQUIRE(value == 7);
}
EXTRA_TEST_EOF
    cat > "${extra_dir}/test_model_catalog_standalone.cpp" << 'EXTRA_TEST2_EOF'
// extra_tests/test_model_catalog_standalone.cpp
// 功能描述：本仓自有测试 —— 守卫**已发布**的 contract 头 `agenticdsl/contract/model_catalog.h`：
//          内置虚拟模型表合法（无 id 冲突 / 无空候选）、thinking level 映射的四态可区分。
//          属 hydraforge-pdk，sync 不会覆盖。
// 最后修改日期：2026-12-05

#include "catch_amalgamated.hpp"

#include "agenticdsl/contract/model_catalog.h"

using namespace agenticdsl;

TEST_CASE("builtin virtual models are valid (no id clash, no empty candidates)",
          "[pdk][standalone][model_catalog]") {
  const auto& catalog = builtin_virtual_models();
  REQUIRE_FALSE(catalog.entries.empty());

  // 查重守卫必须对内置表**自身**跑一遍（虚拟 id 不得撞物理 id，也不得互相撞）。
  const auto issues = validate_virtual_models(catalog);
  std::string joined;
  for (const auto& i : issues) joined += i.id + ": " + i.message + "; ";
  INFO(joined);
  REQUIRE(issues.empty());

  for (const auto& m : catalog.entries) {
    REQUIRE_FALSE(m.id.empty());
    REQUIRE_FALSE(m.candidates.empty());
    // 虚拟 id 不得与物理目录里的 id 同名，也不得撞另一个虚拟条目的候选。
    REQUIRE_FALSE(is_builtin_physical_id(m.id));
    REQUIRE(catalog.find(m.id) != nullptr);
  }
}

TEST_CASE("thinking level mapping keeps the four states distinguishable",
          "[pdk][standalone][model_catalog]") {
  const auto supported = thinking_request_fields("openai", ThinkingLevel::high);
  REQUIRE(supported.state == ThinkingFields::State::kSupported);
  REQUIRE(supported.key == "reasoning_effort");
  REQUIRE(supported.value == "high");

  // off ⇒ 不下发（kNotRequested），既不告警也不失败
  const auto not_requested = thinking_request_fields("openai", ThinkingLevel::off);
  REQUIRE(not_requested.state == ThinkingFields::State::kNotRequested);

  // 已知 provider 但本仓无映射 ⇒ kUnsupported（≠ unknown）
  const auto unsupported = thinking_request_fields("anthropic", ThinkingLevel::high);
  REQUIRE(unsupported.state == ThinkingFields::State::kUnsupported);

  // provider 名不在映射表内 ⇒ kUnknownProvider（告警要点名 provider）
  const auto unknown = thinking_request_fields("no-such-provider", ThinkingLevel::high);
  REQUIRE(unknown.state == ThinkingFields::State::kUnknownProvider);
}
EXTRA_TEST2_EOF

    log_ok "Seeded ${extra_dir}/ (README + 2 tests) — sync 不会覆盖它"
  else
    log_info "extra_tests/ exists ⇒ 保留仓库自有内容（不覆盖）"
  fi

  if [[ ! -d "${example_dir}" ]]; then
    mkdir -p "${example_dir}"
    cat > "${example_dir}/README.md" << 'EXAMPLE_README_EOF'
# examples/ — 本仓自有的示例程序

- 只属于 **hydraforge-pdk**（不在 HydraForge monorepo 里），**同步不会覆盖**。
- `*.cpp` 会被根 `CMakeLists.txt` 自动发现并**构建**（各自带 `main`，不参与 CTest）。
- ⚠️ 它们还会被 `scripts/sync-pdk.sh` 的验证步骤**执行**（每个带 60s 超时）⇒
  必须**非交互、退出码 0**（打印点东西没问题，输出会进 sync 日志）。
- 依赖：只能 include `include/hydraforge/pdk/**` + `include/agenticdsl/contract/**`
  + `external/nlohmann_json/**`。

```bash
cmake -S . -B build && cmake --build build -j
./build/pdk_tool_demo      # 或你新加的示例
```
EXAMPLE_README_EOF

    cat > "${example_dir}/pdk_tool_demo.cpp" << 'EXAMPLE_EOF'
// examples/pdk_tool_demo.cpp
// 功能描述：最小可运行的 PDK 使用示例（**只要 PDK 头 + nlohmann/json**，不需要 Runtime）：
//          1) DECLARE_TOOL 声明一个工具；2) 直接调用其 handler；
//          3) 用 SafeExec 跑一段带超时的逻辑。
//           属于 hydraforge-pdk，sync 不会覆盖。
// 最后修改日期：2026-12-05

#include "hydraforge/pdk/pdk.h"  // 版本宏 + tool_macros/safe_exec 都在这里统一入口

#include <chrono>
#include <iostream>
#include <string>

using namespace hydraforge::pdk;

DECLARE_TOOL(demo_echo, "回显示例", ReadOnly, "yolo",
  return __pdk_args;
)

int main() {
  std::cout << "hydraforge-pdk " << HYDRAFORGE_PDK_VERSION << "\n";

  // 1) 工具元数据（注册时由宿主读取）
  std::cout << "tool: " << tool_spec_demo_echo.name
            << " | category=" << static_cast<int>(tool_spec_demo_echo.metadata.category)
            << " | desc=" << tool_spec_demo_echo.metadata.description << "\n";

  // 2) 直接调用 handler（宿主在 workflow 里做的就是这一步）
  const auto echoed = tool_handler_demo_echo(nlohmann::json{{"msg", "hello"}});
  std::cout << "handler -> " << echoed.dump() << "\n";

  // 3) SafeExec：超时保护（默认 30s，这里收到 1s）
  SafeExec exec;
  const auto n = exec.with_timeout(std::chrono::milliseconds(1000)).run([] {
    return 42;
  });
  std::cout << "safe_exec -> " << n << "\n";
  return 0;
}
EXAMPLE_EOF
    cat > "${example_dir}/model_catalog_demo.cpp" << 'EXAMPLE2_EOF'
// examples/model_catalog_demo.cpp
// 功能描述：展示已发布的模型目录契约（`agenticdsl/contract/model_catalog.h`）：
//          1) 内置虚拟模型（id → 候选物理模型）；2) thinking level → 请求字段的四态映射。
//           属 hydraforge-pdk，sync 不会覆盖；非交互、退出码 0。
// 最后修改日期：2026-12-05

#include "agenticdsl/contract/model_catalog.h"

#include <iostream>
#include <string>

namespace {

const char* state_name(agenticdsl::ThinkingFields::State s) {
  using S = agenticdsl::ThinkingFields::State;
  switch (s) {
    case S::kNotRequested:    return "not-requested";
    case S::kSupported:       return "supported";
    case S::kUnsupported:     return "unsupported";
    case S::kUnknownProvider: return "unknown-provider";
  }
  return "?";
}

}  // namespace

int main() {
  using namespace agenticdsl;

  std::cout << "== virtual models ==\n";
  for (const auto& m : builtin_virtual_models().entries) {
    std::cout << "  " << m.id << " -> ";
    for (std::size_t i = 0; i < m.candidates.size(); ++i) {
      if (i) std::cout << ", ";
      std::cout << m.candidates[i];
    }
    std::cout << "\n";
  }

  const auto issues = validate_virtual_models(builtin_virtual_models());
  std::cout << "== catalog issues: " << issues.size() << " ==\n";
  for (const auto& i : issues) std::cout << "  " << i.id << ": " << i.message << "\n";

  std::cout << "== thinking level -> request fields ==\n";
  const ThinkingLevel levels[] = {ThinkingLevel::off, ThinkingLevel::low,
                                  ThinkingLevel::medium, ThinkingLevel::high};
  for (const char* provider : {"openai", "deepseek", "no-such-provider"}) {
    for (auto lv : levels) {
      const auto f = thinking_request_fields(provider, lv);
      std::cout << "  " << provider << " / " << thinking_level_name(lv) << ": "
                << state_name(f.state) << "\n";
    }
  }
  return 0;
}
EXAMPLE2_EOF

    log_ok "Seeded ${example_dir}/ (README + 2 examples) — sync 不会覆盖它"
  else
    log_info "examples/ exists ⇒ 保留仓库自有内容（不覆盖）"
  fi
}

# === 同步 contract 头 (PDK_CONTRACT_DEPS 清单) ===
sync_contract_headers() {
  log_info "Syncing contract headers (PDK_CONTRACT_DEPS = ${#PDK_CONTRACT_DEPS[@]} deps)..."

  local contract_dir="${WORK_DIR}/include/agenticdsl/contract"
  mkdir -p "${contract_dir}"

  local count=0
  for dep in "${PDK_CONTRACT_DEPS[@]}"; do
    local src="${SRC_CONTRACT_DIR}/${dep}"
    if [[ -f "${src}" ]]; then
      cp "${src}" "${contract_dir}/${dep}"
      log_ok "  [contract] ${dep}"
      count=$((count + 1))
    else
      log_warn "  [contract] ${dep} NOT FOUND at ${src} — skipping"
    fi
  done
  log_ok "Synced ${count}/${#PDK_CONTRACT_DEPS[@]} contract headers"
}

# === 同步额外公共头 (PDK_EXTRA_PUBLIC_HEADERS 清单) ===
# ⚠️ 2026-12-15 新增 —— 见清单处的说明：这 5 个头是 17 个 contract 头的 include 闭包成员，
#    但不在 PDK_CONTRACT_DEPS 里（分处 3 个目录）⇒ 不发布则 contract 面在独立仓编不过。
sync_extra_public_headers() {
  log_info "Syncing extra public headers (PDK_EXTRA_PUBLIC_HEADERS = ${#PDK_EXTRA_PUBLIC_HEADERS[@]} headers)..."

  local count=0
  for rel in "${PDK_EXTRA_PUBLIC_HEADERS[@]}"; do
    local src="${MONOREPO_ROOT}/include/${rel}"
    local dst="${WORK_DIR}/include/${rel}"
    if [[ ! -f "${src}" ]]; then
      log_error "Extra public header missing: ${src}"
      exit 1
    fi
    mkdir -p "$(dirname "${dst}")"
    cp "${src}" "${dst}"
    log_ok "  [extra] ${rel}"
    count=$((count + 1))
  done
  log_ok "Synced ${count}/${#PDK_EXTRA_PUBLIC_HEADERS[@]} extra public headers"
}

# === 生成 standalone README ===
generate_readme() {
  cat > "${WORK_DIR}/README.md" << 'README_EOF'
# hydraforge-pdk

**Plugin Development Kit (PDK) for HydraForge** — independent, header-only library for building domain plugins.

> **Status**: 🟡 Partial (v0.1.0, 2026-06-19, Sprint 4 MVP)
> This standalone repo is **auto-synced** from [HydraForge monorepo](https://github.com/chisuhua/HydraForge) via `scripts/sync-pdk.sh` (ADR-0021 §7 Dual-Repo Policy).
> Design: [ADR-0021 PDK Design](https://github.com/chisuhua/HydraForge/blob/main/docs/adr/adr-0021-pdk-design.md)

## Dual-Repo Policy

PDK is developed in the HydraForge monorepo (`include/agenticdsl/pdk/` + `pdk/`) and
periodically synced to this standalone repo for external consumers.

- **Vendored in monorepo** for zero-friction internal dev + tests
- **Published standalone** for downstream consumers via `find_package(hydraforge_pdk)`

See ADR-0021 §7 in HydraForge monorepo for full rationale.

### 本仓自有内容（同步不覆盖）

| 目录 | 内容 | 由谁维护 |
|------|------|----------|
| `tests/` | `test_pdk_macros_standalone.cpp` | **monorepo**（`tests/pdk/`，每次同步覆盖） |
| `extra_tests/` | 本仓额外的 catch 测试（`test_*.cpp` 自动发现 + 注册 CTest） | **本仓**（同步不覆盖） |
| `examples/` | 本仓示例程序（自带 `main`，编译后**会被执行**，须非交互、退出码 0） | **本仓**（同步不覆盖） |

`scripts/sync-pdk.sh` 的验证步骤会：构建全部目标 → 跑 `ctest`（含 `extra_tests/`）→ 逐个执行 `examples/`。
所以「本仓自有内容」也是**每次同步都被验证**的，不会 bit-rot。

## Overview

PDK provides a **standardized development toolkit** for HydraForge domain plugin authors, reducing boilerplate from ~20 lines to ~5 lines per tool:

| Component | Purpose | Status |
|-----------|---------|--------|
| `DECLARE_TOOL` macro | Tool registration scaffold (Schema + permissions + error handling) | ✅ MVP |
| `DEFINE_AGENT` macro | Agent loop template (React MVP; PlanExecute/ForkJoin TODO(ADR-0021)) | ✅ MVP (React) |
| `SafeExec` wrapper | Sandbox execution (timeout + exception; no fork/seccomp) | ✅ MVP |
| `ToolSpec` / `ToolParam` / `ToolPermissions` | Tool metadata structures | ✅ MVP |
| `FakeStateStore` / `StubLLM` / `MockSandbox` | Test doubles | 🔜 Phase 2 |
| `PluginLifecycle` | Plugin init/load/unload/health_check | 🔜 Phase 3 |
| Full SafeExec with fork/cgroups/seccomp | Process-level isolation | 🔜 Phase 3 |
| CMake project generator | `cmake_init()` / `project_template()` | 🔜 Phase 4 |

## Quick Start

```cpp
// my_plugin.cpp
#include <hydraforge/pdk/pdk.h>
#include <nlohmann/json.hpp>

using namespace hydraforge::pdk;

// DECLARE_TOOL: 5 lines of domain logic
DECLARE_TOOL(echo_tool, "Echo back input",
  return __pdk_args;
)

// DEFINE_AGENT: React loop MVP (auto-generated agent class)
DEFINE_AGENT(my_agent, AgentLoopType::React);
// Expands to: class my_agentAgent { ... };

// SafeExec: timeout + exception isolation
SafeExec().with_timeout(std::chrono::milliseconds(100))
          .run([] { /* your code */ });
```

## Build

```bash
mkdir build && cd build
cmake .. -DCMAKE_CXX_COMPILER=g++-13
cmake --build .
ctest --output-on-failure
```

**Requirements**: C++20, nlohmann_json (bundled), HydraForge Runtime (for full integration in Phase 2+).

## Design Principles (ADR-0021 P1-P6)

1. **P1**: PDK is **not** part of Runtime — independent repo (this one)
2. **P2**: PDK is **optional** — advanced developers can hand-write
3. **P3**: PDK **statically links** to plugins — Runtime has zero awareness, zero overhead
4. **P4**: PDK wraps only **general development patterns** — no domain logic
5. **P5**: PDK version is **decoupled** from Runtime — independent upgrade path
6. **P6**: PDK provides **test doubles** — plugins can be tested in isolation

## Repository Structure

```
hydraforge-pdk/
├── CMakeLists.txt                 # INTERFACE library (header-only)
├── README.md                      # This file
├── include/
│   ├── hydraforge/pdk/            # standalone 入口头（**改写版**，见下「入口头差异」）
│   │   ├── pdk.h                  # Unified entry
│   │   ├── tool_macros.h          # DECLARE_TOOL
│   │   ├── agent_macros.h         # DEFINE_AGENT（standalone 改写版：stub 化）
│   │   └── safe_exec.h            # SafeExec
│   ├── agenticdsl/
│   │   ├── contract/              # 17 个 contract 头 + bus_event / icommand_registry
│   │   ├── pdk/command_macros.h   # CommandSpec
│   │   └── types/                 # execution_trace / reward_signal
│   ├── common/llm/                # llm_tool / llm_types / llm_config（contract 面的 src/ 依赖）
│   ├── common/policy/             # execution_policy.h
│   ├── core/types/                # tool_result.h（已 header-only 内联）
│   └── tools/                     # schema_generation.h
├── external/
│   └── nlohmann_json/             # Bundled header
└── tests/
    ├── catch_amalgamated.{hpp,cpp}  # Bundled Catch2
    └── test_pdk_macros_standalone.cpp
```

### 入口头差异（**显式化**，2026-12-15）

⚠️ **standalone 的入口头是 monorepo 入口头的子集** —— 两者**不是同一份文件**：

| 头 | monorepo | standalone | 说明 |
|---|---|---|---|
| `pdk.h` | 引用 **4** 个子头（含 `model_router.h`） | 引用 **3** 个子头 | `model_router.h` **不在 contract 面** ⇒ 不发布 ⇒ standalone 入口不含它 |
| `agent_macros.h` | monorepo 原版（含 `agent_loops/*`） | **standalone 改写版**（前向声明 + minimal stubs，由 `sync-pdk.sh` 生成） | monorepo 版依赖 `core/engine.h` 等内部头 ⇒ 不可直接发布 |
| `tool_macros.h` / `safe_exec.h` | 原版 | 原版（逐字复制） | 一致 |

⇒ **消费方按「contract 面（`agenticdsl/contract/**`）」编程**，不要假设 `pdk.h` 拉进来的东西
在两个仓里等价；需要 `model_router.h` 等 monorepo 专属面 ⇒ 用 monorepo 的 vendored PDK。
（2026-12-16：`model_router` 插件走 **SDK 发布路径** —— `cmake --install` 装到 `<prefix>/lib/pdk/model_router/`，随 `find_package(hydraforge)` 消费；独立仓不发布它）

### 已发布面的自洽性（守卫）

- `agenticdsl/contract/**` 的 **17 个头**在「只给安装树 include」的条件下**逐个可编译**
  （`scripts/verify_pdk_contract_face.sh`，ctest `housekeeping_pdk_contract_face`）。
- 发布面与独立仓实际内容**双向一致**（ctest `housekeeping_pdk_closure`：
  `tools/check_pdk_closure.py` ⇒ J1 发布面纯净化 + J2 双向闭包）。

## Migration from Monorepo

The monorepo `HydraForge` (https://github.com/chisuhua/HydraForge) also vendors PDK at `include/agenticdsl/pdk/` and `pdk/`. The two paths are **API-compatible for the contract face** — switching to standalone is a CMake change only
(⚠️ 入口头的差异见上「入口头差异」):

**Monorepo** (vendored PDK):
```cmake
add_subdirectory(pdk)
target_link_libraries(my_plugin PRIVATE hydraforge_pdk)
```

**Standalone** (this repo):
```cmake
find_package(hydraforge_pdk 0.3 REQUIRED)
target_link_libraries(my_plugin PRIVATE hydraforge::pdk)
```

## Test Status

- **4/4** standalone test cases pass (31 assertions)
- Covers: DECLARE_TOOL expansion, SafeExec timeout, SafeExec exception, Runtime decoupling
- CI integration: pending (Phase 2)

## Related ADRs (in HydraForge monorepo)

- [ADR-0021 PDK Design](https://github.com/chisuhua/HydraForge/blob/main/docs/adr/adr-0021-pdk-design.md)
- [ADR-0022 Plugin Loading](https://github.com/chisuhua/HydraForge/blob/main/docs/adr/adr-0022-plugin-loading.md)
- [ADR-0019 IInteractionBus](https://github.com/chisuhua/HydraForge/blob/main/docs/adr/adr-0019-iinteraction-bus-mvp.md)
- [ADR-0020 Thread Model Isolation](https://github.com/chisuhua/HydraForge/blob/main/docs/adr/adr-0020-thread-model-isolation.md)

## License

TBD (per HydraForge project license)
README_EOF
  log_ok "Generated standalone README.md"
}

# === 提交 + 推送 ===
commit_and_push() {
  log_info "Committing and pushing..."

  cd "${WORK_DIR}"

  # 配置 git 用户 (如未设置)
  if ! git config user.email >/dev/null 2>&1; then
    git config user.email "sisyphus@hydraforge.dev"
    git config user.name "Sisyphus"
  fi

  # .gitignore
  cat > .gitignore << 'GITIGNORE_EOF'
# Build artifacts（_verify_build 是 verify_standalone_build 的临时构建树；
#   ⚠️ 历史事故：它曾被 `git add -A` 扫进已发布仓库（16 个 CMake 产物文件））
build/
_verify_build/
Testing/

# Sync script temp files
*.tmp

# IDE / editor
.vscode/
.idea/
*.swp
*.swo
.DS_Store
GITIGNORE_EOF

  git add -A
  git status --short

  # 检测变更
  if git diff --cached --quiet; then
    log_info "No changes to commit (up-to-date)"
    return 0
  fi

  # DRY_RUN 检查必须在 commit 之前 (避免污染 workdir 历史)
  if [[ "${DRY_RUN}" == "1" ]]; then
    log_info "DRY RUN: would commit + push to ${STANDALONE_REPO}:${STANDALONE_BRANCH}"
    log_info "Files staged (not committed):"
    git diff --cached --stat
    return 0
  fi

  local version
  version=$(grep -oP 'HYDRAFORGE_PDK_VERSION\s+"\K[^"]+' include/hydraforge/pdk/pdk.h 2>/dev/null || echo "0.3.0")

  git commit -m "feat(pdk): sync v${version} from HydraForge monorepo" \
             -m "Automated sync via scripts/sync-pdk.sh (ADR-0021 §7 Dual-Repo Policy).

Source: HydraForge monorepo commit \$(git rev-parse HEAD) on branch \$(git branch --show-current)
" \
             -m "Ultraworked with [Sisyphus](https://github.com/code-yeongyu/oh-my-openagent)" \
             -m "Co-authored-by: Sisyphus <clio-agent@sisyphuslabs.ai>" 2>&1 | tail -5

  git push origin "${STANDALONE_BRANCH}" 2>&1 | tail -5
  log_ok "Pushed to ${STANDALONE_REPO}:${STANDALONE_BRANCH}"
}

# === 验证 standalone 构建 ===
verify_standalone_build() {
  if [[ "${DRY_RUN}" == "1" ]]; then
    log_info "DRY RUN: skipping standalone build verification"
    return 0
  fi

  log_info "Verifying standalone build..."

  local build_dir="${WORK_DIR}/_verify_build"
  rm -rf "${build_dir}"
  mkdir -p "${build_dir}"

  (cd "${build_dir}" && \
    cmake "${WORK_DIR}" -DCMAKE_CXX_COMPILER=g++-13 >/dev/null 2>&1 && \
    cmake --build . -j2 >/dev/null 2>&1) || \
    { log_error "Standalone build failed"; return 1; }

  # ⚠️ 显式判 binary：CMakeLists 以 `tests/test_pdk_macros_standalone.cpp` 存在为注册条件，
  #    未注册时 `cmake --build .` 依然成功（只构建 INTERFACE 库）⇒ 不判 binary 就会
  #    以「tests failed」这种看不出原因的形态收场（历史事故：测试源缺失若干次 sync 未被发现）。
  if [[ ! -x "${build_dir}/test_pdk_macros" ]]; then
    log_error "Standalone test binary not built: ${build_dir}/test_pdk_macros"
    log_error "(检查 sync_files 第 7 步：${SRC_STANDALONE_TEST} 是否被拷进 tests/)"
    return 1
  fi

  (cd "${build_dir}" && \
    ./test_pdk_macros 2>&1 | tail -3) || \
    { log_error "Standalone tests failed"; return 1; }

  # 独立仓自有的额外测试（extra_tests/）：由生成的 CMakeLists 注册 ⇒ 一起跑，防止 bit-rot。
  # 示例（examples/）只编译（自带 main，不参与 ctest）—— 编译失败在上面 build 步骤已暴露。
  (cd "${build_dir}" && ctest --output-on-failure 2>&1 | tail -5) || \
    { log_error "Standalone ctest failed (见上方输出)"; return 1; }

  # 独立仓自有的示例（examples/）：**必须能跑通**（非交互、退出码 0）。
  # 只编译不运行会让示例 bit-rot（API 变了、示例还在打印旧东西却没人发现）。
  local src name out rc
  out="$(mktemp)"
  for src in "${WORK_DIR}"/examples/*.cpp; do
    [[ -e "${src}" ]] || continue
    name="$(basename "${src}" .cpp)"
    if [[ ! -x "${build_dir}/${name}" ]]; then
      log_error "Example binary not built: ${build_dir}/${name}"
      rm -f "${out}"
      return 1
    fi
    log_info "Running example: ${name}"
    if command -v timeout >/dev/null 2>&1; then
      (cd "${build_dir}" && timeout 60 "./${name}") > "${out}" 2>&1
      rc=$?
    else
      (cd "${build_dir}" && "./${name}") > "${out}" 2>&1
      rc=$?
    fi
    if [[ ${rc} -ne 0 ]]; then
      log_error "Example failed (exit ${rc}): ${name}"
      tail -15 "${out}" >&2
      rm -f "${out}"
      return 1
    fi
    sed 's/^/    /' "${out}" | tail -5
  done
  rm -f "${out}"

  log_ok "Standalone build + tests + examples passed"
  rm -rf "${build_dir}"
}

# === 主流程 ===
main() {
  echo "=========================================="
  echo "  HydraForge PDK → Standalone Sync"
  echo "  (ADR-0021 §7 Dual-Repo Policy)"
  echo "=========================================="
  echo ""

  # PDK_SYNC_DRY_RUN=1 — 离线模式, 跳过 git clone, 验证 contract 清单
  # (sandbox/CI 无 SSH 凭据, 见 openspec/changes/sync-pdk-contract-header/design.md D3)
  if [[ "${DRY_RUN}" == "1" ]]; then
    local temp_dir
    temp_dir=$(mktemp -d)
    WORK_DIR="${temp_dir}"
    log_info "PDK_SYNC_DRY_RUN=1: skipping git clone, using local temp dir: ${WORK_DIR}"

    sync_contract_headers
    sync_extra_public_headers

    echo ""
    log_ok "DRY RUN — contract headers synced to ${WORK_DIR}:"
    for dep in "${PDK_CONTRACT_DEPS[@]}"; do
      echo "  ${WORK_DIR}/include/agenticdsl/contract/${dep}"
    done
    echo ""
    log_info "Set PDK_SYNC_DRY_RUN=0 and ensure SSH key to run real sync."
    exit 0
  fi

  preflight_check
  prepare_workdir
  sync_files
  sync_contract_headers
  sync_extra_public_headers
  generate_readme

  # PDK_SYNC_NO_GIT=1: 只生成 + 验证，不提交 / 不推送（sandbox / CI 离线自检）
  if [[ "${PDK_SYNC_NO_GIT}" == "1" ]]; then
    log_info "PDK_SYNC_NO_GIT=1: 跳过 commit + push"
  else
    commit_and_push
  fi

  # PDK_SYNC_SKIP_VERIFY=1: 跳过独立仓自检（只要可安装的树时用；发布路径必须保持默认 0）
  if [[ "${PDK_SYNC_SKIP_VERIFY}" == "1" ]]; then
    log_info "PDK_SYNC_SKIP_VERIFY=1: 跳过 verify_standalone_build"
  else
    verify_standalone_build
  fi

  echo ""
  log_ok "Sync complete!"
  echo ""
  echo "  Standalone repo: ${STANDALONE_REPO}"
  echo "  Branch: ${STANDALONE_BRANCH}"
  echo "  Workdir: ${WORK_DIR}"
  echo ""
  echo "Next steps:"
  echo "  - Verify on GitHub: https://github.com/chisuhua/hydraforge-pdk"
  echo "  - (Optional) Tag a release: cd ${WORK_DIR} && git tag v\$(grep HYDRAFORGE_PDK_VERSION include/hydraforge/pdk/pdk.h | grep -oP '\"\\K[^\"]+') && git push --tags"
}

main "$@"