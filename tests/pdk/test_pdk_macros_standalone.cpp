// tests/pdk/test_pdk_macros_standalone.cpp
// 文件头注释
// 功能描述：PDK **独立仓库**的单元测试（不需要 HydraForge Runtime），只测 PDK 自身契约：
//          - DECLARE_TOOL 宏展开（4 参数 + 元数据形态，见 include/agenticdsl/pdk/tool_macros.h）
//          - SafeExec 正常 / 超时 / 异常传播
//          - PDK 头文件不依赖 Runtime 内部头（P3 静态链接验证）
//          - PDK 版本宏
//
// 为什么这个文件在 monorepo 里：`scripts/sync-pdk.sh` 会把它拷进独立仓库的 `tests/`。
// 历史上它只存在于 `/tmp/opencode/hydraforge-pdk-extract/`（一次性引导目录）——
// 目录消失后每次 sync 都会 `rm -rf tests/` 却不补回来 ⇒ 已发布仓库静默丢掉测试覆盖
// （`099ef7c` 删掉了 `2f9fa2c` 建的这份测试，直到 2026-12-05 才被发现）。
// 现在源在仓库内，sync 缺失即 fail-fast。
//
// ⚠️ 本文件用**独立仓库的 include 路径 / 命名空间**（`hydraforge/pdk/*` + `hydraforge::pdk`），
//    而不是 monorepo 的 `agenticdsl/pdk/*` —— sync 只做逐字拷贝，不做路径改写。
// ⚠️ 本文件**不在** monorepo 的测试构建里：`tests/CMakeLists.txt` 用 `file(GLOB "test_*.cpp")`
//    （非递归）⇒ `tests/pdk/` 不被收集。改动后请用 sync 的验证步骤（或手工 cmake 独立树）跑。
//
// 注: DEFINE_AGENT 的完整测试需要 Runtime（DSLEngine + IInteractionBus），
//     由 monorepo 的 `tests/test_pdk_macros.cpp` 覆盖；此处只验证 enum / 头文件自洽。
// 设计依据：ADR-0021 §7（Dual-Repo Policy）+ openspec/changes/2026-12-04-phase4-model-metadata-routing
// 作者：AgenticDSL Phase 1 Sprint 4（原版）；2026-12-05 按当前宏 API 重新对齐
// 最后修改日期：2026-12-05

#include "catch_amalgamated.hpp"

#include "hydraforge/pdk/pdk.h"
#include "hydraforge/pdk/tool_macros.h"
#include "hydraforge/pdk/agent_macros.h"
#include "hydraforge/pdk/safe_exec.h"

#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

using namespace hydraforge::pdk;

// =====================================================================
// Test 1: DECLARE_TOOL 展开（4 参数 + 元数据）
// =====================================================================
// DECLARE_TOOL 必须在 file scope 声明（inline 变量不可在 block scope）。
// 用法: DECLARE_TOOL(name, description, category, approval_policy, body...)
DECLARE_TOOL(test_echo, "回显工具", ReadOnly, "agent",
  return __pdk_args;
)

DECLARE_TOOL(test_throw, "抛异常工具", ReadOnly, "agent",
  throw std::runtime_error("disk full");
)

TEST_CASE("PDK DECLARE_TOOL expands to ToolSpec + handler (standalone)",
          "[pdk][standalone][declare_tool]") {
  SECTION("ToolSpec metadata is correct") {
    REQUIRE(tool_spec_test_echo.name == "test_echo");
    REQUIRE(tool_spec_test_echo.description == "回显工具");
    REQUIRE(tool_spec_test_echo.params.empty());
    REQUIRE_FALSE(tool_spec_test_echo.permissions.network);
  }

  SECTION("Handler returns input args") {
    nlohmann::json input = {{"message", "hello"}};
    nlohmann::json output = tool_handler_test_echo(input);
    REQUIRE(output["message"] == "hello");
    REQUIRE_FALSE(output.contains("error"));
  }

  SECTION("Handler exception is caught and returned as error json") {
    nlohmann::json output = tool_handler_test_throw(nlohmann::json::object());
    REQUIRE(output.contains("error"));
    REQUIRE(output["error"] == "disk full");
  }

  SECTION("DECLARE_TOOL generates inline spec (header-only)") {
    // 验证 tool_spec_test_echo 是 inline 变量（C++17 inline 变量语义）
    REQUIRE(tool_spec_test_echo.name == "test_echo");
  }
}

// =====================================================================
// Test 2: SafeExec 超时处理
// =====================================================================
TEST_CASE("PDK SafeExec enforces timeout (standalone)",
          "[pdk][standalone][safe_exec][timeout]") {
  SafeExec exec;

  SECTION("Function completes within timeout") {
    int result = exec.with_timeout(std::chrono::milliseconds(100)).run([] {
      return 42;
    });
    REQUIRE(result == 42);
  }

  SECTION("Function exceeds timeout → throw runtime_error") {
    REQUIRE_THROWS_AS(
        exec.with_timeout(std::chrono::milliseconds(10)).run([] {
          std::this_thread::sleep_for(std::chrono::milliseconds(100));
          return 42;
        }),
        std::runtime_error);
  }

  SECTION("Timeout error message contains timeout value") {
    try {
      // ⚠️ 睡眠必须明显超过 `timeout + grace_period`（默认 grace = 50ms）：
      //    实现等到 deadline+grace 才放弃，5ms 超时 + 50ms grace 时睡 50ms 会「刚好完成」。
      exec.with_timeout(std::chrono::milliseconds(5)).run([] {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        return 42;
      });
      FAIL("Expected timeout exception");
    } catch (const std::runtime_error& e) {
      std::string msg = e.what();
      REQUIRE(msg.find("timed out") != std::string::npos);
      REQUIRE(msg.find("5ms") != std::string::npos);
    }
  }

  SECTION("Default timeout is 30s") {
    SafeExec default_exec;
    REQUIRE(default_exec.timeout() == std::chrono::milliseconds(30000));
  }
}

// =====================================================================
// Test 3: SafeExec 异常传播
// =====================================================================
TEST_CASE("PDK SafeExec propagates handler exceptions (standalone)",
          "[pdk][standalone][safe_exec][exception]") {
  SafeExec exec;

  SECTION("std::runtime_error is propagated") {
    REQUIRE_THROWS_AS(
        exec.with_timeout(std::chrono::milliseconds(1000)).run([] {
          throw std::runtime_error("file not found");
        }),
        std::runtime_error);
  }

  SECTION("Original exception message preserved") {
    try {
      exec.with_timeout(std::chrono::milliseconds(1000)).run([] {
        throw std::runtime_error("connection refused");
      });
      FAIL("Expected exception");
    } catch (const std::exception& e) {
      std::string msg = e.what();
      REQUIRE(msg == "connection refused");
    }
  }

  SECTION("Different exception types propagate correctly") {
    REQUIRE_THROWS_AS(
        exec.with_timeout(std::chrono::milliseconds(1000)).run([] {
          throw std::invalid_argument("bad arg");
        }),
        std::invalid_argument);

    REQUIRE_THROWS_AS(
        exec.with_timeout(std::chrono::milliseconds(1000)).run([] {
          throw std::out_of_range("out of range");
        }),
        std::out_of_range);
  }
}

// =====================================================================
// Test 4: PDK 头文件不依赖 Runtime 内部头（P3 静态链接验证）
// =====================================================================
TEST_CASE("PDK headers compile without Runtime internal dependencies (standalone)",
          "[pdk][standalone][runtime_decoupling]") {
  SECTION("ToolSpec / ToolParam / ToolPermissions are usable structs") {
    ToolSpec spec;
    spec.name = "x";
    spec.description = "y";
    spec.params = {{"p1", "string", true}};
    spec.permissions.readonly_paths = {"/tmp"};
    spec.permissions.network = true;

    REQUIRE(spec.name == "x");
    REQUIRE(spec.params.size() == 1);
    REQUIRE(spec.params[0].required);
    REQUIRE(spec.permissions.readonly_paths.size() == 1);
  }

  SECTION("AgentLoopType enum has expected values") {
    REQUIRE(static_cast<int>(AgentLoopType::React) == 0);
    REQUIRE(static_cast<int>(AgentLoopType::PlanExecute) == 1);
    REQUIRE(static_cast<int>(AgentLoopType::ForkJoin) == 2);
  }

  SECTION("SafeExec chainable configuration returns self-reference") {
    SafeExec exec;
    SafeExec& ref1 = exec.with_timeout(std::chrono::milliseconds(100));
    SafeExec& ref2 = exec.with_layer_profile(2);
    REQUIRE(&ref1 == &exec);
    REQUIRE(&ref2 == &exec);
    REQUIRE(exec.timeout() == std::chrono::milliseconds(100));
    REQUIRE(exec.layer_profile() == 2);
  }

  SECTION("PDK version macros are defined") {
#ifndef HYDRAFORGE_PDK_VERSION
    FAIL("HYDRAFORGE_PDK_VERSION not defined");
#endif
    std::string version = HYDRAFORGE_PDK_VERSION;
    REQUIRE_FALSE(version.empty());
    // 版本字符串与三个分量宏一致（不硬编码具体版本号，避免每次 bump 都改测试）
    REQUIRE(version == std::to_string(HYDRAFORGE_PDK_VERSION_MAJOR) + "." +
                         std::to_string(HYDRAFORGE_PDK_VERSION_MINOR) + "." +
                         std::to_string(HYDRAFORGE_PDK_VERSION_PATCH));
  }
}
