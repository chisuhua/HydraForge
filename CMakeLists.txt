cmake_minimum_required(VERSION 3.20)
# VERSION 供 SDK 打包（`AGENTICDSL_INSTALL_SDK=ON`）生成 hydraforgeConfigVersion.cmake；
# 与 hydraforge-pdk 的 0.1.x 对齐（D1：下游 `find_package(hydraforge)` ⇒ find_dependency(pdk 0.1)）。
project(AgenticDSL VERSION 0.3.0 LANGUAGES CXX)

option(AGENTICDSL_BUILD_TESTS "Build unit tests" OFF)
option(AGENTICDSL_BUILD_EXAMPLES "Build example programs (agent_basic / agent_simple / agent_loop / slice_01 / phase1_*)" OFF)

# 启用需要真实 API key 的 live 测试（默认 OFF，避免 CI/开发环境无密钥时误跑）
# 启用方式: cmake -DAGENTICDSL_ENABLE_LIVE_TESTS=ON
# 安全约束: 严禁提交真实 API key；真实请求会消耗 token 与额度
option(AGENTICDSL_ENABLE_LIVE_TESTS "Enable live tests that hit real LLM APIs (require API keys)" OFF)

# A 阶段：ThreadSanitizer 选项（验证 InMemoryBus 多线程安全）
option(AGENTICDSL_ENABLE_TSAN "Enable ThreadSanitizer (InMemoryBus verification)" OFF)
if(AGENTICDSL_ENABLE_TSAN)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=thread -g")
  set(CMAKE_LINKER_FLAGS "${CMAKE_LINKER_FLAGS} -fsanitize=thread")
endif()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)

# cpp-httplib 是 header-only：CPPHTTPLIB_OPENSSL_SUPPORT 会改变 Client/SSLClient 的
# 类布局与 inline 函数体。**必须在所有 TU 里一致定义** —— 否则链接器对同名 inline 符号
# 只保留一份，不同 TU 对同一对象的布局认知不一致 ⇒ ODR 违例。
# 实测（2026-11-28）：测试 TU include httplib.h + 链接 cloud_adapter 后调用
# CloudLLMAdapter::generate，在 httplib::ClientImpl 析构里 SIGSEGV。
# 统一在此定义；禁止任何 TU 内 #define（守卫: scripts/check-httplib-macro.sh）。
add_compile_definitions(CPPHTTPLIB_OPENSSL_SUPPORT)

# cpp-httplib (header-only)
set(HTTPLIB_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/external/cpp-httplib")

# nlohmann_json (header-only)
find_path(NLOHMANN_JSON_INCLUDE_DIR nlohmann/json.hpp)
if(NOT NLOHMANN_JSON_INCLUDE_DIR)
    set(NLOHMANN_JSON_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/external/nlohmann_json/include")
endif()

# inja (header-only)
find_path(INJA_INCLUDE_DIR inja/inja.hpp)
if(NOT INJA_INCLUDE_DIR)
    set(INJA_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/external/inja/include")
endif()

set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(external/yaml-cpp yaml-cpp-build)
set(YAML_CPP_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/external/yaml-cpp/include")

# Taskflow (header-only, v3.9.0)
# 关闭其内部测试与示例，避免 gtest 等额外依赖与编译时间
set(TF_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TF_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(external/taskflow)

# cxxopts vendored target (hydraforge_cxxopts) — header-only, offline, no network
add_subdirectory(external)

# async_simple 已 deprecated (C2 Day 1-2 移除, ADR-0030 V2 决策: std::jthread 替代)
# external/ 不再加载 (async_simple 目录保留 git 历史)
# 原代码: add_subdirectory(external)

# INTERFACE library for common includes and dependencies
add_library(agenticdsl_includes INTERFACE)

target_include_directories(agenticdsl_includes INTERFACE
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src>
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src/modules>
    $<INSTALL_INTERFACE:include>
    ${NLOHMANN_JSON_INCLUDE_DIR}
    ${INJA_INCLUDE_DIR}
    ${YAML_CPP_INCLUDE_DIR}
    ${HTTPLIB_INCLUDE_DIR}
)

target_link_libraries(agenticdsl_includes INTERFACE
    yaml-cpp::yaml-cpp
)

add_library(agenticdsl_common STATIC
    src/common/llm/cloud_adapter.cpp
    src/common/llm/http_adapter.cpp
    src/common/llm/llama_adapter.cpp
    src/common/llm/llama_adapter_provider.cpp
    src/common/llm/llama_tool.cpp
    src/common/llm/llm_provider_factory.cpp      # P1.T1: LLMProviderFactory 路由
    src/common/llm/mock_provider.cpp
    src/common/llm/mock_provider_factory.cpp    # P1.T1: MockProviderFactory
    src/common/llm/factory.cpp                  # Sprint 6 P2-7
    src/common/llm/finetune_provider.cpp        # Wave 3 Phase 1 D7: FinetuneBaseModelProvider stub
    src/common/llm/sse_stream.cpp
    src/common/llm/stream_to_bus.cpp            # C2 Day 1-2: IGenerationStream → IInteractionBus bridge
    src/common/llm/illmprovider_decorator.cpp   # Phase 5: ILLMProviderDecorator 基类 (REQ-IPD-001)
    src/common/llm/cost_tracking_decorator.cpp  # Phase 5: CostTrackingDecorator 计费 (REQ-IPD-002)
    src/common/llm/compliance_decorator.cpp     # Phase 5: ComplianceDecorator 合规日志 (REQ-IPD-003)
    src/common/llm/rate_limit_decorator.cpp     # Phase 5: RateLimitDecorator 配额限制 (REQ-IPD-004)
    src/common/llm/tracing_decorator.cpp        # Phase 6a: TracingDecorator 事件追踪 (ADR-0068 §决策 3)
    src/common/llm/turn_provider_adapter.cpp      # B1.1: ILLMProvider → ITurnProvider 适配 (ADR-0090 §二.4)
    src/common/llm/tool_call_stream.cpp           # coding-agent-toolcall-streaming: L1 tool_call 片段 SPI + 聚合器
    src/common/llm/model_catalog_adapter.cpp      # Phase 2.0 / Pi #51: ModelInfo(L1) → ModelDescriptor(L3)
    src/common/llm/serializing_decorator.cpp    # Wave 1 #2: SerializingDecorator 修复 CloudLLMAdapter 多线程 SIGSEGV
    src/common/llm/routing_provider.cpp          # Phase 4.2 / Pi #47 #48: 虚拟模型路由装饰器
    src/common/llm/orchestration_illm_provider.cpp  # Phase 5: Dual Consumer Model (REQ-ICC-001)
    src/common/prompts/v1.cpp                  # ADR-0074 D-3: V1 schema constraint builder
    src/common/prompts/v2.cpp                  # ADR-0074 D-3: V2 few-shot 注入 builder
    src/common/prompts/v3.cpp                  # ADR-0074 D-3+D-5: V3 two-stage 注入 builder
    src/common/env/local_backend.cpp          # ADR-0075 D2: LocalBackend fork+execve (C11)
    src/common/env/docker_backend.cpp         # ADR-0075 D3: DockerBackend cpp-httplib REST (C12)
    src/common/env/backend_factory.cpp        # ADR-0075 D1: create_backend 工厂
    src/common/hooks/env_validation_hook.cpp  # ADR-0075 D5: EnvValidationHook pre-hook (C13)
    src/common/extensions/extension_registry.cpp  # Pi #53: 扩展注册对象参考实现（宿主侧持有）
    src/common/tools/registry.cpp
    src/common/tools/command_registry.cpp    # adr-0070: CommandRegistry L1 (DECLARE_COMMAND 治理入口)
    src/common/tools/factory.cpp              # P2.C: ToolRegistry factory (decouple engine.cpp)
    src/common/tools/tool_schema_validator.cpp  # ADR-0073 D3: JSON Schema 2020-12 校验包装层
    src/common/tools/free_text_tool_call.cpp   # ADR-0091 §二.4: free_text fallback 解析器（插件 + harness 共用）
    src/common/tools/tool_exposure_policy_file.cpp  # 1.4b2: 暴露度策略文件加载 ($HOME/.hydraforge/tools.json)
    src/common/observability/otel_exporter.cpp  # P11: OTel span exporter 骨架 (ADR-0063)
    src/common/utils/parser_utils.cpp
    src/common/utils/template_renderer.cpp
    src/common/utils/yaml_json.cpp
    src/common/utils/timer_service.cpp  # Sprint 28 kernel-timer-service: ITimerService 默认实现 (cv + jthread)
    src/common/utils/credential_scan.cpp  # Pi 4.3 / #64: 凭证形态扫描（只告警不改内容）
    src/common/utils/stream_redactor.cpp  # 2026-12-10: 流式最小凭证脱敏（复用 credential::scan 的命中区间）
    src/common/trust/project_trust.cpp    # Pi 4.3 / #60 #61: 项目信任判定（默认不信任）
    src/common/policy/approval_transport.cpp  # Pi 4.3 / ADR-0092 D4: 审批 transport（不读 stdin / 拿不到答复即拒）
    src/common/io/stderr_logger.cpp     # chat-session-pdk-lift C1: ILogger 生产实现 (桥接 agenticdsl::log)
    src/common/io/stdin_input_source.cpp # chat-session-pdk-lift C1: IInputSource 生产实现 (self-pipe + poll2)
    src/common/mcp/mcp_types.cpp          # Phase 4.1 T1.1: MCP server 配置值类型 + exposure 允许集合
    src/common/mcp/mcp_config.cpp         # Phase 4.1 T1.2: ~/.hydraforge/mcp.json 加载
    src/common/mcp/mcp_client.cpp         # Phase 4.1 T1.3/T1.4: MCP 协议层（握手/版本/id 匹配）
    src/common/mcp/mcp_stdio_transport.cpp # Phase 4.1 T2: stdio transport (posix_spawn + 换行分帧)
    src/common/mcp/mcp_http_transport.cpp # Phase 4.1 T3: Streamable HTTP transport (单端点 POST + 会话头)
    src/common/mcp/mcp_tool_naming.cpp    # Phase 4.1 T4.2: 注册名纯函数（清洗 + 稳定 hash）
    src/common/mcp/mcp_registry.cpp      # Phase 4.1 T4.3-T4.5: 进宿主 IToolRegistry（治理单点）
    src/common/mcp/mcp_manager.cpp       # Phase 4.1 T6: 宿主装配 + 启动期并发拉取
    # ⚠️ src/core/types/tool_result.cpp 已于 2026-12-15 删除 —— 4 个方法内联进
    #    src/core/types/tool_result.h（header-only），保 ADR-0021 的 header-only 承诺。
)
# Sprint 28 microkernel migration: agenticdsl_common now linked into
# PDK .so (temporal_agent etc.) - require PIC for shared object linkage
set_target_properties(agenticdsl_common PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
target_link_libraries(agenticdsl_common PUBLIC
    agenticdsl_includes
    agenticdsl_policy
    OpenSSL::SSL
    OpenSSL::Crypto
)

# ADR-0074 C3 — prompts 子目录头文件可见性 (等价 src/common/CMakeLists.txt 修改,
# agenticdsl_common 定义于根 CMakeLists, 项目无 src/common/CMakeLists.txt)
target_include_directories(agenticdsl_common PUBLIC
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src/common/prompts>
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/src/common/observability>  # P11: OTel headers
)

add_subdirectory(src/modules/parser)
add_subdirectory(src/modules/context)
add_subdirectory(src/modules/budget)
add_subdirectory(src/modules/scheduler)
add_subdirectory(src/modules/executor)
add_subdirectory(src/modules/trace)
add_subdirectory(src/modules/library)
add_subdirectory(src/modules/system)
add_subdirectory(src/modules/cognitive)
add_subdirectory(src/modules/prompt)   # Sprint 25 T21: Prompt Evidence Gate (ADR-0074)
add_subdirectory(src/modules/plugin)
add_subdirectory(src/modules/pdk)
add_subdirectory(src/modules/skill_interpreter)
add_subdirectory(src/modules/testing)
add_subdirectory(src/modules/ir)  # Sprint 24 T15: Trajectory IR (ADR-0061-06 v1.1)
add_subdirectory(src/modules/distillation)  # Phase 1: FileDistillationWriter V1 (capture-mode-and-distillation-writer-v1)
add_subdirectory(src/evolution)  # ADR-0086 v1.0+v1.1: Attribution layer (Phase 6c MetaRSI-v1)
add_subdirectory(src/common/contract)
add_subdirectory(src/common/policy)
add_subdirectory(src/common/tools)
add_subdirectory(src/common/governance)
add_subdirectory(src/common/governance/cross_cutting)
add_subdirectory(src/common/runtime)  # ADR-0072 D1 阶段 B: IStreamHandle 参考实现

# Phase 1 公共头文件占位 (W1D2.5 启动前置, 见 .omo/plans/phase1-execution.md §W1D2.5.T1)
# 每个子目录定义为 INTERFACE library, 命名 agenticdsl_hdr_<module> 避免与 src/ 实现库冲突
add_subdirectory(include/agenticdsl/cognitive)
add_subdirectory(include/agenticdsl/contract)
add_subdirectory(include/agenticdsl/pdk)
add_subdirectory(include/agenticdsl/plugin)
add_subdirectory(include/agenticdsl/types)

# Phase 1 Sprint 4 PDK 骨架 (K3 决策: monorepo `pdk/` 子目录, ADR-0021 §2.2)
# hydraforge_pdk INTERFACE 库 (header-only), 静态链接到插件 (P3)
# Phase 2 拆分至独立 hydraforge-pdk 仓库时移除此行, 改 find_package(hydraforge_pdk REQUIRED)
# 注: enable_testing() 在 add_subdirectory(pdk) 前调用, 使 pdk 子目录中的
# add_test() 调用可被 ctest 发现 (pkm-temporal-demo-scaffold Task 1)。
enable_testing()
add_subdirectory(pdk)

add_library(agenticdsl_core STATIC
 src/core/engine.cpp
 src/core/session_manager.cpp  # session-manager-jsonl-v2: 接入生产库 (ADR-0033 存储层)
 src/core/event_log.cpp        # ADR-0080 v1.1: AppendOnlyEventLog 写入器
 src/core/extension_state_store.cpp  # Pi #55: 扩展自定义状态（落在会话 entry 层）
 src/core/session_writer.cpp   # ADR-0079 v1.1 + P5: SessionWriter (D5 + D6 topic filter)
 src/core/types/session.cpp
src/core/types/session_registry.cpp  # C11 Phase 5 Stage 1
src/core/context_compactor.cpp      # context-compactor Task 1: 上下文压缩器骨架
src/core/compaction.cpp             # ADR-0079 v1.3: 切点/摘要模板 (压缩 v2 纯函数)
src/core/agent_registry.cpp         # P7: IAgentRegistry InMemory 参考实现 (ADR-0082 §决策 7)
 src/core/agent_hook_registry.cpp    # P3: IAgentHookRegistry InMemory 参考实现 (ADR-0081)
 src/core/parsed_graph_to_trajectory_ir.cpp  # T15: TrajectoryIR 单向 Converter (ADR-0061-06 v1.1)
 src/core/genome/hmac.cpp           # C2 genome-registry: HMAC-SHA256 wrapper (D10)
 src/core/genome/canonical_yaml.cpp # C2 genome-registry: canonical YAML serialization (pitfall #2)
 src/core/genome/registry_filesystem.cpp  # C2 genome-registry: FilesystemGenomeRegistry (D9 + tmp+rename pitfall #3)
)

target_link_libraries(agenticdsl_core
 agenticdsl_includes
 agenticdsl_common
 agenticdsl_runtime  # ADR-0072 D1 阶段 B: IStreamHandle 参考实现
 agenticdsl_modules_parser
 agenticdsl_modules_context
 agenticdsl_modules_budget
 agenticdsl_modules_executor
 agenticdsl_modules_scheduler
 agenticdsl_modules_trace
 agenticdsl_modules_library
 agenticdsl_modules_system
 agenticdsl_modules_cognitive
 agenticdsl_modules_prompt
 agenticdsl_modules_plugin
 agenticdsl_modules_pdk
 agenticdsl_modules_skill_interpreter
 agenticdsl_contract
 agenticdsl_policy
 agenticdsl_governance
 agenticdsl_secure_tools
 Threads::Threads
 yaml-cpp::yaml-cpp
 OpenSSL::Crypto
 OpenSSL::SSL
)

# Alias target for tests
add_library(agenticdsl ALIAS agenticdsl_core)

# --- Examples (opt-in via AGENTICDSL_BUILD_EXAMPLES) ---
# Sprint 19: agent_simple + agent_loop 从审计债修复后纳入 opt-in 套件
if(AGENTICDSL_BUILD_EXAMPLES)
    # --- Sample: agent_basic ---
    add_executable(agent_basic
        examples/agent_basic/main.cpp
    )

    target_link_libraries(agent_basic
        agenticdsl_includes
        agenticdsl_core
    )

    # --- Sample: agent_simple (MockLLMProvider 模式) ---
    add_subdirectory(examples/agent_simple)

    # --- Sample: agent_loop (MockLLMProvider 多轮循环) ---
    add_subdirectory(examples/agent_loop)

    # --- Sample: meta_loop (generate_subgraph 元循环, MockLLMProvider 模式) ---
    add_subdirectory(examples/meta_loop)

    # --- Sample: turn_loop (harness turn loop + loop/meta_loop 组合, mock + --real-llm) ---
    add_subdirectory(examples/turn_loop)

    # --- Sample: slice_01_tool_call (Track 0.2 / B) ---
    add_subdirectory(examples/slice_01_tool_call)

    # --- Phase 1 Sprint 0 Plugin Stub examples (K1 决策) ---
    add_subdirectory(examples/phase1_model_router_plugin)
    add_subdirectory(examples/phase1_plugin_demo)

    # --- Phase 5 YIELD/STREAM token generator (C12) ---
    add_subdirectory(examples/phase5_yield_token_generator)

    # --- pdk_chat_demo (Phase A 端到端 Agent-as-Plugin 验证) ---
    # 关联: examples/pdk_chat_demo/DESIGN.md (784 行, 15 节)
    add_subdirectory(examples/pdk_chat_demo)

    # --- pdk_chat_demo_evolution (L2 reference example, OpenSpec change pdk-chat-demo-evolution-reference-example) ---
    # 关联: openspec/changes/pdk-chat-demo-evolution-reference-example/
    #      docs/architecture/harness-architecture-2026-09.md §11.7
    # 零修改 examples/pdk_chat_demo/ (N1 hard-block)
    add_subdirectory(examples/pdk_chat_demo_evolution)

    # --- pkm_temporal_demo (Temporal workflow demo, Task 4-6) ---
    add_subdirectory(examples/pkm_temporal_demo)
endif()

# Create alias for tests

# --- Tools (C++ CLI, ADR-0074 C3) ---
add_subdirectory(tools)

# --- Tests (Optional) ---
if(AGENTICDSL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ============================================================
# Public headers INTERFACE library (Stage 4 / Task 18)
#
# Exposes include/agenticdsl/ as a proper INTERFACE target so
# external projects (examples, plugins) can link against
# `agenticdsl::headers` and get the include path automatically.
# ============================================================
add_library(agenticdsl_headers INTERFACE)
add_library(agenticdsl::headers ALIAS agenticdsl_headers)

target_include_directories(agenticdsl_headers INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>
)

target_compile_features(agenticdsl_headers INTERFACE cxx_std_23)

# ============================================================
# SDK 打包（D1）—— opt-in，默认 OFF
#
# 目标：下游独立仓（AgentForge）只写一行
#     find_package(hydraforge REQUIRED)
#     target_link_libraries(app PRIVATE hydraforge::runtime)
# 即可消费 Runtime（含 pi 对齐 Phase 0-4 的全部能力），不必 FetchContent 整个 monorepo。
#
# 形态：**头 + 归档 + 手写 Config 造 IMPORTED target**（作者 2026-12-14 裁定 3b）。
#   不走 install(EXPORT)：那要求把约 20 个 CMakeLists 里的 70 处裸 source-dir
#   include 路径逐条包进 $<BUILD_INTERFACE:>，diff 与回归面不成比例。
#   代价是归档清单在 cmake/hydraforgeConfig.cmake.in 里手工维护 —— 新增静态库时
#   必须同步更新那里的 `_hydraforge_sdk_archives`（Config 会在缺失时 FATAL_ERROR，
#   不会静默漏库）。
#
# 默认 OFF ⇒ 常规构建（含 ctest / examples）行为**完全不变**，零回归风险。
# ============================================================
option(AGENTICDSL_INSTALL_SDK
       "Generate install rules for a find_package(hydraforge) SDK (D1)" OFF)

if(AGENTICDSL_INSTALL_SDK)
  include(CMakePackageConfigHelpers)
  include(GNUInstallDirs)

  # --- 归档（静态库）---
  # ⚠️ 必须是 STATIC（INTERFACE 库没有归档，install(TARGETS) 对它们只装 header 语义）
  set(_hf_sdk_static_libs
      agenticdsl_common
      agenticdsl_contract
      agenticdsl_core
      agenticdsl_cross_cutting
      agenticdsl_distillation
      agenticdsl_evolution
      agenticdsl_governance
      agenticdsl_policy
      agenticdsl_runtime
      agenticdsl_secure_tools
      agenticdsl_modules_budget
      agenticdsl_modules_cognitive
      agenticdsl_modules_context
      agenticdsl_modules_executor
      agenticdsl_modules_ir
      agenticdsl_modules_library
      agenticdsl_modules_parser
      agenticdsl_modules_pdk
      agenticdsl_modules_plugin
      agenticdsl_modules_prompt
      agenticdsl_modules_scheduler
      agenticdsl_modules_skill_interpreter
      agenticdsl_modules_system
      agenticdsl_modules_testing
      agenticdsl_modules_trace
      # PDK 运行期库：`ChatSession`（`include/agenticdsl/pdk/chat_session.h`）的**实现**
      # 不在任何 agenticdsl_* 归档里，而在 pdk/chat_session 的独立库里
      # （2026-12-14 由 AgentForge 真实消费首次暴露：`ChatSession::~ChatSession()`
      #  undefined reference）。它同样必须随 SDK 分发。
      pdk_chat_session
      yaml-cpp)
  install(TARGETS ${_hf_sdk_static_libs}
          ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})

  # --- 公共头（agenticdsl/*）---
  install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

  # --- 内部头中**已事实成为公共面**的部分 ---
  # 依据：tools/check_pdk_closure.py 的 J1 实测 —— 公共头（agenticdsl/contract/*、
  # agenticdsl/pdk/*）只依赖 src/{core,common} 下的这些头，不依赖 src/modules。
  # ⇒ 安装树里以 <core/...> / <common/...> 路径暴露（与源码内 include 写法一致）。
  install(DIRECTORY src/core/
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/core
          FILES_MATCHING PATTERN "*.h")
  install(DIRECTORY src/common/
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/common
          FILES_MATCHING PATTERN "*.h")

  # --- 第三方头（随包分发 ⇒ 下游零额外依赖；作者选定 yaml-cpp 方案 (ii) 静态吞并）---
  install(DIRECTORY external/nlohmann_json/include/
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(DIRECTORY external/inja/include/
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(FILES external/cpp-httplib/httplib.h
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(DIRECTORY external/yaml-cpp/include/
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(DIRECTORY external/taskflow/taskflow
          DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

  # --- Config / ConfigVersion ---
  set(_hf_cmake_dir "${CMAKE_INSTALL_LIBDIR}/cmake/hydraforge")
  configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/hydraforgeConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/hydraforgeConfig.cmake"
    INSTALL_DESTINATION "${_hf_cmake_dir}")
  write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/hydraforgeConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
  install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/hydraforgeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/hydraforgeConfigVersion.cmake"
    DESTINATION "${_hf_cmake_dir}")

  message(STATUS "AgenticDSL: SDK install rules enabled (find_package(hydraforge) -> hydraforge::runtime)")

  # --- SDK 包守卫（D1，2026-12-15）---
  # 为什么放在**根**而不是 tests/：这两个守卫必须能在「不开 AGENTICDSL_BUILD_TESTS」的
  # 树里注册（CI 的 SDK job 不必构建全部测试，快很多）；
  # 且「测试存在」本身就是「SDK 已启用」的信号 ⇒ 不会静默跳过。
  #
  #   --surface（≈1s）：Config/ConfigVersion 存在 · Config 列出的归档全部装出 ·
  #                     ODR 宏契约 · LINK_GROUP · 关键公共头齐备
  #   --consume（≈26s）：额外生成 PDK 包（离线，不发布）+ 编译并运行一个真实 consumer
  #                     （consumer 会拉进 cloud_adapter.cpp.o ⇒ 能抓到静态链接顺序问题）
  add_test(NAME housekeeping_sdk_install_surface
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify_sdk_package.sh
                   --surface ${CMAKE_CURRENT_BINARY_DIR}
           WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
  add_test(NAME housekeeping_sdk_consume
           COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify_sdk_package.sh
                   --consume ${CMAKE_CURRENT_BINARY_DIR}
           WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
endif()

# --- PDK 发布面闭包守卫（2026-12-15，`pdk-standalone-header-closure`）---
# 为什么放在**根**而不是 tests/：① 不依赖测试二进制 ⇒ 任何树都能注册；
#   ② 守卫的是**发布面**（独立仓对外承诺），与 SDK 无关 ⇒ 不该挂在 SDK 开关里。
#
#   housekeeping_pdk_contract_face（≈30s，CI 可跑）：重建发布面安装树 → 17 个 contract 头
#       逐个 `-std=c++23 -fsyntax-only`；**外加两个突变体**（砍一项发布清单 ⇒ 必须变红）
#       ⇒ 证明判据有判别力（禁「恒绿断言」）。**不依赖独立仓** ⇒ CI 无网也能跑。
#   housekeeping_pdk_closure（≈2s）：J1 发布面纯净化 + J2 发布面双向闭包（读独立仓实际内容）
#       ⇒ 独立仓缺失时 exit 2 ⇒ 由 SKIP_RETURN_CODE 显式标 **Skipped**（不是静默通过）。
add_test(NAME housekeeping_pdk_contract_face
         COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify_pdk_contract_face.sh
         WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME housekeeping_pdk_closure
         COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/check_pdk_closure.py
         WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
set_tests_properties(housekeeping_pdk_closure PROPERTIES
                     SKIP_RETURN_CODE 2)
