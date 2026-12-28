# tests/CMakeLists.txt
# pdk_chat_demo tests

# test_chat_session
add_executable(test_chat_session
    test_chat_session.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_chat_session PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    hydraforge_cxxopts
    Threads::Threads
)
target_include_directories(test_chat_session PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..   # for #include "chat_session.h"
)
target_compile_definitions(test_chat_session PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_chat_session
    COMMAND test_chat_session
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}  # config.json is here (../ relative to tests/)
)

# test_cli_args_parser - CLI parser unit tests (Task 1-2)
add_executable(test_cli_args_parser
    test_cli_args_parser.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_cli_args_parser PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    hydraforge_cxxopts
    Threads::Threads
)
target_include_directories(test_cli_args_parser PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_cli_args_parser PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_cli_args_parser
    COMMAND test_cli_args_parser
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_pdk_chat_demo_modes - Pi #65/#66：interactive / print / json 三种输出模式
add_executable(test_pdk_chat_demo_modes
    test_pdk_chat_demo_modes.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_modes PRIVATE
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_modes PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_pdk_chat_demo_modes PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    PDK_CHAT_DEMO_PATH="${PROJECT_BINARY_DIR}/examples/pdk_chat_demo/pdk_chat_demo"
)
add_test(
    NAME test_pdk_chat_demo_modes
    COMMAND test_pdk_chat_demo_modes
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..
)
set_tests_properties(test_pdk_chat_demo_modes PROPERTIES TIMEOUT 300)

# check-mode-equivalence — objective §6.2 P2 门禁的**可机判**版本（2026-12-15）
# 「--print 与 --mode json 跑同一任务产出等价结果」（文本 + 事件序列 + 工具序列）
# 关联: .rddf/improvements/coding-agent-interfaces.md 主 AC（此前无判定方法）
add_test(
    NAME examples_pdk_chat_demo_mode_equivalence
    COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/acceptance/check-mode-equivalence.sh
            ${PROJECT_BINARY_DIR}/examples/pdk_chat_demo/pdk_chat_demo
    WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
)
set_tests_properties(examples_pdk_chat_demo_mode_equivalence PROPERTIES TIMEOUT 300)

# test_pdk_chat_demo_cli_args - E2E CLI process tests (Task 3)
add_executable(test_pdk_chat_demo_cli_args
    test_pdk_chat_demo_cli_args.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_cli_args PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    hydraforge_cxxopts
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_cli_args PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_pdk_chat_demo_cli_args PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    PDK_CHAT_DEMO_PATH="${PROJECT_BINARY_DIR}/examples/pdk_chat_demo/pdk_chat_demo"
)
target_link_options(test_pdk_chat_demo_cli_args PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_pdk_chat_demo_cli_args
    COMMAND test_pdk_chat_demo_cli_args
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..
)

# test_chat_session_events - ADR-0068 §4: session.persisted + EventBuilder migration
add_executable(test_chat_session_events
    test_chat_session_events.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_chat_session_events PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_chat_session_events PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_chat_session_events PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_chat_session_events
    COMMAND test_chat_session_events
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
# Real LLM test: DeepSeek API 调用 + session JSONL 写入可能 >20s
# 60s 在用户环境仍 timeout (60.06s 实证), 提升到 120s 给 system-specific 缓冲
set_tests_properties(test_chat_session_events PROPERTIES TIMEOUT 120)

# test_tool_model_router - Phase 4.2 / Pi #47: 路由**工具** → IModelRouter 适配 + engine 接线
add_executable(test_tool_model_router
    test_tool_model_router.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_tool_model_router PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_tool_model_router PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_tool_model_router PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_tool_model_router
    COMMAND test_tool_model_router
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_model_physical_observability - Phase 4.2 / Pi #48 #50: 实际派发的物理模型可观测
add_executable(test_model_physical_observability
    test_model_physical_observability.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_model_physical_observability PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    pdk_chat_session
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_model_physical_observability PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_model_physical_observability PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_model_physical_observability
    COMMAND test_model_physical_observability
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_agent_harness - ADR-0090: harness turn 体 (turn/run 循环) 行为守卫
add_executable(test_agent_harness
    test_agent_harness.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_agent_harness PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    pdk_chat_session
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_agent_harness PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_agent_harness PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_agent_harness
    COMMAND test_agent_harness
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_agent_harness_capability - ADR-0091 §二.7.4 + §五 V8: 装配期能力位
# （capable ⇒ tools 非空 / incapable ⇒ tools 空 + free_text fallback / 未填 ⇒ fail-fast）
add_executable(test_agent_harness_capability
    test_agent_harness_capability.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_agent_harness_capability PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    pdk_chat_session
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_agent_harness_capability PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_agent_harness_capability PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_agent_harness_capability
    COMMAND test_agent_harness_capability
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_e2e_mock
add_executable(test_e2e_mock
    test_e2e_mock.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_e2e_mock PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_e2e_mock PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/tests
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_e2e_mock PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
# dlopen 的 LoopAgent.so 需解析 agenticdsl_core 符号
target_link_options(test_e2e_mock PRIVATE -Wl,--export-dynamic)
add_dependencies(test_e2e_mock LoopAgent)
add_test(
    NAME test_e2e_mock
    COMMAND test_e2e_mock
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
set_tests_properties(test_e2e_mock PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk:${CMAKE_BINARY_DIR}/pdk"
    TIMEOUT 120
)

# test_dsl_validation — T2: DSL schema 校验 (≥5 scenarios)
add_executable(test_dsl_validation
    test_dsl_validation.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_dsl_validation PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_dsl_validation PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_dsl_validation PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_dsl_validation
    COMMAND test_dsl_validation
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_loop_agent_plugin — loop-agent-dsl-execution 集成测试
# 验证: dlopen LoopAgent.so → set_parent_provider → loop/run 真实执行
add_executable(test_loop_agent_plugin
    test_loop_agent_plugin.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_loop_agent_plugin PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_loop_agent_plugin PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_loop_agent_plugin PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
# dlopen 的 LoopAgent.so 需解析 agenticdsl_core 符号
target_link_options(test_loop_agent_plugin PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_loop_agent_plugin
    COMMAND test_loop_agent_plugin
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/../../..  # build/tests → workspace root
)
set_tests_properties(test_loop_agent_plugin PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk:${CMAKE_BINARY_DIR}/pdk"
)

# test_chat_session_loop_result_ok — fix-loop-run-return-contract (5 cases)
# C2: CMake 显式 add_executable (非 GLOB, 必须注册)
add_executable(test_chat_session_loop_result_ok
    test_chat_session_loop_result_ok.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_chat_session_loop_result_ok PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_chat_session_loop_result_ok PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_chat_session_loop_result_ok PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_chat_session_loop_result_ok
    COMMAND test_chat_session_loop_result_ok
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_pdk_chat_demo_rpc_mode - Pi #67/#68：`--mode rpc` 的命令面 + id 关联 + 并发不串话
add_executable(test_pdk_chat_demo_rpc_mode
    test_pdk_chat_demo_rpc_mode.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_rpc_mode PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_rpc_mode PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_pdk_chat_demo_rpc_mode PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_pdk_chat_demo_rpc_mode
    COMMAND test_pdk_chat_demo_rpc_mode
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_pdk_chat_demo_rpc_commands - Pi #67：本批新增的 11 条 RPC 命令（表驱动）
add_executable(test_pdk_chat_demo_rpc_commands
    test_pdk_chat_demo_rpc_commands.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_rpc_commands PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_rpc_commands PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_pdk_chat_demo_rpc_commands PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_pdk_chat_demo_rpc_commands
    COMMAND test_pdk_chat_demo_rpc_commands
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_pdk_chat_demo_rpc_error_containment - Pi #67 / 3.1b：后台路径异常不逃逸的回归守卫
add_executable(test_pdk_chat_demo_rpc_error_containment
    test_pdk_chat_demo_rpc_error_containment.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_rpc_error_containment PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_rpc_error_containment PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_pdk_chat_demo_rpc_error_containment PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_pdk_chat_demo_rpc_error_containment
    COMMAND test_pdk_chat_demo_rpc_error_containment
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_prompt_template - Pi #58 / 3.2b：prompt 模板的参数切分与占位符规范
add_executable(test_prompt_template
    test_prompt_template.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_prompt_template PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_prompt_template PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_prompt_template PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_prompt_template
    COMMAND test_prompt_template
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_resource_roots - Pi #56 / 3.2b：资源发现目录可扩展
add_executable(test_resource_roots
    test_resource_roots.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_resource_roots PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_resource_roots PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_resource_roots PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_resource_roots
    COMMAND test_resource_roots
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_skill_frontmatter - Pi #57 / 3.2c：Agent Skills frontmatter 四键规范化
add_executable(test_skill_frontmatter
    test_skill_frontmatter.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_skill_frontmatter PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_skill_frontmatter PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_skill_frontmatter PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_skill_frontmatter
    COMMAND test_skill_frontmatter
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_usage_entry_persistence - Pi #18: usage entry「不进上下文但计统计」的生产链路
# （此前只有 SessionManager 写侧 API + 单测，零生产调用方 ⇒ 会话里从来没有 usage entry）
add_executable(test_usage_entry_persistence
    test_usage_entry_persistence.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_usage_entry_persistence PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_usage_entry_persistence PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_usage_entry_persistence PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_usage_entry_persistence
    COMMAND test_usage_entry_persistence
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_session_persistence - T1: session save/restore, corrupted JSON, stale cleanup
add_executable(test_session_persistence
    test_session_persistence.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_session_persistence PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_session_persistence PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/tests
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_session_persistence PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_session_persistence
    COMMAND test_session_persistence
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
# Real LLM + JSONL 持久化 (跨进程) — 用户环境 60s 不够, 提升到 120s
set_tests_properties(test_session_persistence PROPERTIES TIMEOUT 120)

# test_budget_alert - T1: budget exceeded emit, at-limit, thread-safe callback
add_executable(test_budget_alert
    test_budget_alert.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_budget_alert PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_budget_alert PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/tests
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_budget_alert PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_budget_alert
    COMMAND test_budget_alert
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
# budget 实时计算 + mock LLM 多次调用 — 用户环境 60s 不够, 提升到 120s
set_tests_properties(test_budget_alert PROPERTIES TIMEOUT 120)

# test_e2e_real_llm — 真实 LLM 集成测试 (minimax)
# 需要 MINIMAX_API_KEY 环境变量；未设置时自动跳过
add_executable(test_e2e_real_llm
    test_e2e_real_llm.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_e2e_real_llm PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_e2e_real_llm PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_e2e_real_llm PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
target_link_options(test_e2e_real_llm PRIVATE -Wl,--export-dynamic)
add_dependencies(test_e2e_real_llm LoopAgent)
add_test(
    NAME test_e2e_real_llm
    COMMAND test_e2e_real_llm
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
set_tests_properties(test_e2e_real_llm PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk"
    LABELS "must_realllm"
    TIMEOUT 60
)

# test_e2e_real_llm_generate_subgraph — chat-real-llm-coverage Phase C.2
# 真实 LLM GenerateSubGraphNode 端到端 (2 cases: 简单 prompt + 复杂 prompt)
add_executable(test_e2e_real_llm_generate_subgraph
    test_e2e_real_llm_generate_subgraph.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_e2e_real_llm_generate_subgraph PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_e2e_real_llm_generate_subgraph PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_e2e_real_llm_generate_subgraph PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_e2e_real_llm_generate_subgraph
    COMMAND test_e2e_real_llm_generate_subgraph
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
set_tests_properties(test_e2e_real_llm_generate_subgraph PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk"
    LABELS "must_realllm"
    TIMEOUT 120
)

# test_e2e_real_llm_multi_turn — chat-real-llm-coverage Phase D.2: 3-turn context preservation
add_executable(test_e2e_real_llm_multi_turn
    test_e2e_real_llm_multi_turn.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_e2e_real_llm_multi_turn PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_e2e_real_llm_multi_turn PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_e2e_real_llm_multi_turn PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_e2e_real_llm_multi_turn
    COMMAND test_e2e_real_llm_multi_turn
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
set_tests_properties(test_e2e_real_llm_multi_turn PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk"
    LABELS "must_realllm"
    TIMEOUT 180
)

# test_e2e_real_llm_errors — chat-real-llm-coverage Phase G: error handling (3 cases)
add_executable(test_e2e_real_llm_errors
    test_e2e_real_llm_errors.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_e2e_real_llm_errors PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_e2e_real_llm_errors PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_e2e_real_llm_errors PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_e2e_real_llm_errors
    COMMAND test_e2e_real_llm_errors
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
set_tests_properties(test_e2e_real_llm_errors PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk"
    LABELS "must_realllm"
    TIMEOUT 120
)

# test_pdk_chat_unknown_command — unknown slash command handling + /exit sentinel
add_executable(test_pdk_chat_unknown_command
    test_pdk_chat_unknown_command.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_unknown_command PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_unknown_command PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_pdk_chat_unknown_command PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_pdk_chat_unknown_command
    COMMAND test_pdk_chat_unknown_command
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_session_tree_commands — /tree /fork /clone + session_fork/clone tools
add_executable(test_session_tree_commands
    test_session_tree_commands.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_session_tree_commands PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_session_tree_commands PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_session_tree_commands PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_session_tree_commands
    COMMAND test_session_tree_commands
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_pdk_chat_demo_session_tree_cli_flags — session-tree-tui Wave 2-B startup wiring
add_executable(test_pdk_chat_demo_session_tree_cli_flags
    test_pdk_chat_demo_session_tree_cli_flags.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_session_tree_cli_flags PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    hydraforge_cxxopts
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_session_tree_cli_flags PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_pdk_chat_demo_session_tree_cli_flags PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    PDK_CHAT_DEMO_PATH="${PROJECT_BINARY_DIR}/examples/pdk_chat_demo/pdk_chat_demo"
)
add_test(
    NAME test_pdk_chat_demo_session_tree_cli_flags
    COMMAND test_pdk_chat_demo_session_tree_cli_flags
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..
)

# test_event_handler_rendering — chat-streaming-slash-tui EventHandler enhancements
add_executable(test_event_handler_rendering
    test_event_handler_rendering.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_event_handler_rendering PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_event_handler_rendering PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_event_handler_rendering PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_event_handler_rendering
    COMMAND test_event_handler_rendering
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_chat_session_queues — Phase A: steering + follow-up queue infrastructure
add_executable(test_chat_session_queues
    test_chat_session_queues.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_chat_session_queues PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_chat_session_queues PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_chat_session_queues PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_chat_session_queues
    COMMAND test_chat_session_queues
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
# Real LLM + 双队列 (steering/follow-up) input thread + LLM 多次串行
set_tests_properties(test_chat_session_queues PROPERTIES TIMEOUT 60)

# test_signal_shutdown — subprocess regression tests for SIGINT/SIGTERM shutdown safety
add_executable(test_signal_shutdown
    test_signal_shutdown.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_signal_shutdown PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_signal_shutdown PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_signal_shutdown PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
# dlopen 的 LoopAgent.so 需解析 agenticdsl_core 符号
target_link_options(test_signal_shutdown PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_signal_shutdown
    COMMAND test_signal_shutdown
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..
)

# test_cancellation_registry — Phase B: CancellationRegistry unit tests
add_executable(test_cancellation_registry
    test_cancellation_registry.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_cancellation_registry PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_cancellation_registry PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_cancellation_registry PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_cancellation_registry
    COMMAND test_cancellation_registry
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_loop_agent_cancellation — Phase B Step 3: cancellation chain integration tests
add_executable(test_loop_agent_cancellation
    test_loop_agent_cancellation.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_loop_agent_cancellation PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_loop_agent_cancellation PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_loop_agent_cancellation PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_loop_agent_cancellation
    COMMAND test_loop_agent_cancellation
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_chat_session_cancellation — Phase B Step 5: E2E mid-loop cancellation tests
add_executable(test_chat_session_cancellation
    test_chat_session_cancellation.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_chat_session_cancellation PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_chat_session_cancellation PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_chat_session_cancellation PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_chat_session_cancellation
    COMMAND test_chat_session_cancellation
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_chat_session_consumer — §8 chat-async-io-consumer-loop: try_pop_input + pop_next_input + try_peek_input
add_executable(test_chat_session_consumer
    test_chat_session_consumer.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_chat_session_consumer PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_chat_session_consumer PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_chat_session_consumer PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_chat_session_consumer
    COMMAND test_chat_session_consumer
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_chat_session_shared_registry — §4.0.6: ChatSession register → shared registry → loop_agent resolve identity
add_executable(test_chat_session_shared_registry
    test_chat_session_shared_registry.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_chat_session_shared_registry PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_chat_session_shared_registry PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_chat_session_shared_registry PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_chat_session_shared_registry
    COMMAND test_chat_session_shared_registry
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_pdk_chat_demo_null_registry — §4.0.13: g_cancellation_registry == nullptr → non-cancellable-but-executable fallback
add_executable(test_pdk_chat_demo_null_registry
    test_pdk_chat_demo_null_registry.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_null_registry PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_null_registry PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_pdk_chat_demo_null_registry PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_pdk_chat_demo_null_registry
    COMMAND test_pdk_chat_demo_null_registry
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_pdk_chat_demo_stdin_e2e — §9: fork+exec pipe-mode E2E (single-reader mode regression guard)
add_executable(test_pdk_chat_demo_stdin_e2e
    test_pdk_chat_demo_stdin_e2e.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_demo_stdin_e2e PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_demo_stdin_e2e PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_pdk_chat_demo_stdin_e2e PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    PDK_CHAT_DEMO_PATH="${PROJECT_BINARY_DIR}/examples/pdk_chat_demo/pdk_chat_demo"
)
target_link_options(test_pdk_chat_demo_stdin_e2e PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_pdk_chat_demo_stdin_e2e
    COMMAND test_pdk_chat_demo_stdin_e2e
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/..
)

# test_model_switching — Wave 3-A Phase C: /model runtime switching tests
add_executable(test_model_switching
    test_model_switching.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_model_switching PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_model_switching PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_model_switching PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_model_switching
    COMMAND test_model_switching
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
# Real LLM + model runtime switching (含 mock-mode guard + stderr verify)
set_tests_properties(test_model_switching PROPERTIES TIMEOUT 60)

# test_plan_execute_loop_integration — Phase 6a U1: PlanExecuteLoop end-to-end integration
add_executable(test_plan_execute_loop_integration
    test_plan_execute_loop_integration.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_plan_execute_loop_integration PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_plan_execute_loop_integration PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_plan_execute_loop_integration PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_plan_execute_loop_integration
    COMMAND test_plan_execute_loop_integration
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_fork_join_loop_integration — Phase 6a U1: ForkJoinLoop end-to-end integration
add_executable(test_fork_join_loop_integration
    test_fork_join_loop_integration.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_fork_join_loop_integration PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_fork_join_loop_integration PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_fork_join_loop_integration PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_fork_join_loop_integration
    COMMAND test_fork_join_loop_integration
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

add_executable(test_dsl_validator_yaml
    test_dsl_validator_yaml.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_dsl_validator_yaml PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    yaml-cpp::yaml-cpp
    Threads::Threads
)
target_include_directories(test_dsl_validator_yaml PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_dsl_validator_yaml PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_dsl_validator_yaml
    COMMAND test_dsl_validator_yaml
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/../../..
)

# U2 (Sprint 25+ carry-over): code-review-run.skill.md v0.3 C++ 集成验证
# 必须使用 main_skill_test_runner.cpp (支持 --skill-child 早期分支, posix_spawn /proc/self/exe),
# 否则 posix_spawn 子进程会回跑 Catch2 main 导致递归/失败
# CATCH_AMALGAMATED_CUSTOM_MAIN 标记使 main_skill_test_runner.cpp 接管 main
add_executable(test_code_review_skill
    test_code_review_skill.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_skill_test_runner.cpp
)
target_compile_definitions(test_code_review_skill PRIVATE
    CATCH_AMALGAMATED_CUSTOM_MAIN
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
target_include_directories(test_code_review_skill PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/tests   # test_helpers/mock_bus.h
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_link_libraries(test_code_review_skill PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    agenticdsl_modules_skill_interpreter
    hydraforge_pdk
    Threads::Threads
)
# dlopen 的插件需解析 agenticdsl_core 符号
target_link_options(test_code_review_skill PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_code_review_skill
    COMMAND test_code_review_skill
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# chat-real-llm-coverage Phase A.1 — /help 命令路径覆盖
add_executable(test_command_help
    test_command_help.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_command_help PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_command_help PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..          # for #include "commands/..."
    ${CMAKE_CURRENT_SOURCE_DIR}            # for #include "test_helpers/..."
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_command_help PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_command_help
    COMMAND test_command_help
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# chat-real-llm-coverage Phase A.2 — /compact 命令路径覆盖
add_executable(test_command_compact
    test_command_compact.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_command_compact PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_command_compact PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..          # for #include "commands/..."
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_command_compact PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_command_compact
    COMMAND test_command_compact
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# chat-real-llm-coverage Phase C.1 — helper 自测 (不依赖 LLM)
add_executable(test_real_llm_env_helper
    test_real_llm_env_helper.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_real_llm_env_helper PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_real_llm_env_helper PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..          # for #include "commands/..." (if any)
    ${CMAKE_CURRENT_SOURCE_DIR}            # for #include "test_helpers/real_llm_env.h"
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_real_llm_env_helper PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_real_llm_env_helper
    COMMAND test_real_llm_env_helper
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# chat-real-llm-coverage Phase B — GenerateSubGraph + Mock LLM (NodeExecutor 级)
add_executable(test_generate_subgraph_pdk_chat
    test_generate_subgraph_pdk_chat.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_generate_subgraph_pdk_chat PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_generate_subgraph_pdk_chat PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..          # for #include "chat_session.h"
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/tests
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_generate_subgraph_pdk_chat PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_generate_subgraph_pdk_chat
    COMMAND test_generate_subgraph_pdk_chat
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_loop_agent_autonomous — Wave 2 P0: Autonomous mode E2E
add_executable(test_loop_agent_autonomous
    test_loop_agent_autonomous.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_loop_agent_autonomous PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_loop_agent_autonomous PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/tests
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_loop_agent_autonomous PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
target_link_options(test_loop_agent_autonomous PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_loop_agent_autonomous
    COMMAND test_loop_agent_autonomous
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../..
)
set_tests_properties(test_loop_agent_autonomous PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk:${CMAKE_BINARY_DIR}/pdk"
    TIMEOUT 120
)

# test_loop_agent_fork_join — ADR-0089 v1.4 GAP-2/3: ForkJoin DSL 路径测试 (mock)
add_executable(test_loop_agent_fork_join
    test_loop_agent_fork_join.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_loop_agent_fork_join PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_loop_agent_fork_join PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/tests
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_loop_agent_fork_join PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
target_link_options(test_loop_agent_fork_join PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_loop_agent_fork_join
    COMMAND test_loop_agent_fork_join
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../..
)
set_tests_properties(test_loop_agent_fork_join PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk:${CMAKE_BINARY_DIR}/pdk"
    TIMEOUT 120
)

# test_loop_agent_plan_execute_realllm — ADR-0089 v1.4 GAP-5: PlanExecute DSL 路径真实 LLM 测试
add_executable(test_loop_agent_plan_execute_realllm
    test_loop_agent_plan_execute_realllm.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_loop_agent_plan_execute_realllm PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_loop_agent_plan_execute_realllm PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/tests
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_loop_agent_plan_execute_realllm PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
target_link_options(test_loop_agent_plan_execute_realllm PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_loop_agent_plan_execute_realllm
    COMMAND test_loop_agent_plan_execute_realllm
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../..
)
set_tests_properties(test_loop_agent_plan_execute_realllm PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk:${CMAKE_BINARY_DIR}/pdk"
    LABELS "must_realllm"
    TIMEOUT 120
)

# test_mcp_host_e2e - Phase 4.1 T6.5: improvement AC-2 / AC-5 的**宿主级**证据
# harness turn 体 + 真 MCP server（stdio 子进程）+ 自建审批门（放行/拒绝两种）。
# ⚠️ 该树**没有**自动链接逻辑 ⇒ 三件事必须显式写：add_executable / target_link_libraries / add_test。
# ⚠️ fixture 在 core 树（build_root()/tests/mcp_fake_server）⇒ 必须 add_dependencies，
#    否则并行构建时测试可能先于 fixture 链接完成而跑红。
add_executable(test_mcp_host_e2e
    test_mcp_host_e2e.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_mcp_host_e2e PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    pdk_chat_session
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_mcp_host_e2e PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../tests
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_mcp_host_e2e PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    # test_helpers/repo_paths.h 靠这两个宏定位构建产物；**不注入就回退成
    # repo_root()/build**（另一个构建树）⇒ 表现是「fixture 不存在」+「start 注册 0 个」，
    # 很容易被误读成 MCP 装配坏了。
    HYDRAFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    HYDRAFORGE_BUILD_DIR="${CMAKE_BINARY_DIR}"
)
add_dependencies(test_mcp_host_e2e mcp_fake_server)
add_test(
    NAME test_mcp_host_e2e
    COMMAND test_mcp_host_e2e
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_yolo_turn_loop_e2e - `--yolo` / `host_callback_` 的真 turn-loop e2e（证据补齐）。
# 用真实产品件：MockLLMProvider::enqueue_tool_calls + TurnProviderAdapter + AgentHarness +
# CoordinatorBackend + AgentModePolicy + demo 的真接线（console_approval.h）。
# ⚠️ 本树没有自动链接逻辑 ⇒ add_executable / target_link_libraries / add_test 必须显式写。
# ⚠️ 新增本文件后必须**重新 configure**（examples 树同样靠显式登记，非 GLOB）。
add_executable(test_yolo_turn_loop_e2e
    test_yolo_turn_loop_e2e.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_yolo_turn_loop_e2e PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    pdk_chat_session
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_yolo_turn_loop_e2e PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..            # console_approval.h
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/pdk/chat_session/src  # agent_harness.h
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_yolo_turn_loop_e2e PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(
    NAME test_yolo_turn_loop_e2e
    COMMAND test_yolo_turn_loop_e2e
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# test_mcp_project_config_e2e - Phase 4.4 T2.1: 项目级 `.hydraforge/mcp.json` 的**信任门控**。
# 真进程 e2e（信任决策 + MCP 装配都在 main.cpp 里 ⇒ 库层测不到 ⇒ 必须起真进程）。
# ⚠️ fixture 仍在 core 树（build_root()/tests/mcp_fake_server）⇒ 必须 add_dependencies。
# ⚠️ 隔离 HOME（测试里做）⇒ `--trust=trusted` 的落盘不进真实 home。
add_executable(test_mcp_project_config_e2e
    test_mcp_project_config_e2e.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_mcp_project_config_e2e PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_mcp_project_config_e2e PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../tests
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_mcp_project_config_e2e PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    HYDRAFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    HYDRAFORGE_BUILD_DIR="${PROJECT_BINARY_DIR}"
    PDK_CHAT_DEMO_PATH="${PROJECT_BINARY_DIR}/examples/pdk_chat_demo/pdk_chat_demo"
)
add_dependencies(test_mcp_project_config_e2e mcp_fake_server)
add_test(
    NAME test_mcp_project_config_e2e
    COMMAND test_mcp_project_config_e2e
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
set_tests_properties(test_mcp_project_config_e2e PROPERTIES TIMEOUT 120)

# Pi 对齐 4.3 / #64：`--mode json` 协议输出面的凭证告警（落点 (a)）
add_executable(test_json_credential_warning
    test_json_credential_warning.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_json_credential_warning PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_json_credential_warning PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_json_credential_warning PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(NAME test_json_credential_warning COMMAND test_json_credential_warning)

# Pi 4.3（#60 / #61 / AC-6）：--trust 三态 + --yolo 默认关 + 配置通道契约
add_executable(test_pdk_chat_session_trust_cli
    test_pdk_chat_session_trust_cli.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_pdk_chat_session_trust_cli PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_pdk_chat_session_trust_cli PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_compile_definitions(test_pdk_chat_session_trust_cli PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
)
add_test(NAME test_pdk_chat_session_trust_cli COMMAND test_pdk_chat_session_trust_cli)

# test_meta_loop_bridge — ADR-0094: harness → meta-loop 桥接（loop/meta_loop）回归守卫（V1–V7）
add_executable(test_meta_loop_bridge
    test_meta_loop_bridge.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_meta_loop_bridge PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    pdk_chat_session
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_meta_loop_bridge PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_meta_loop_bridge PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
target_link_options(test_meta_loop_bridge PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_meta_loop_bridge
    COMMAND test_meta_loop_bridge
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../..
)
set_tests_properties(test_meta_loop_bridge PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk:${CMAKE_BINARY_DIR}/pdk"
    TIMEOUT 120
)

# test_subengine_error_code_e2e — ADR-0097 V2/V4 收口（E3.5 AC-1 / AC-3）
# loop 子引擎错误码端到端（harness 三层）+ 实际 loop 路径审计 sink 父侧可读
add_executable(test_subengine_error_code_e2e
    test_subengine_error_code_e2e.cpp
    ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
    ${CATCH_INCLUDE_DIR}/main_test_runner.cpp
)
target_link_libraries(test_subengine_error_code_e2e PRIVATE
    pdk_chat_demo_obj
    agenticdsl_includes
    agenticdsl_core
    hydraforge_pdk
    Threads::Threads
)
target_include_directories(test_subengine_error_code_e2e PRIVATE
    ${CATCH_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
target_compile_definitions(test_subengine_error_code_e2e PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
)
target_link_options(test_subengine_error_code_e2e PRIVATE -Wl,--export-dynamic)
add_test(
    NAME test_subengine_error_code_e2e
    COMMAND test_subengine_error_code_e2e
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/../../..
)
set_tests_properties(test_subengine_error_code_e2e PROPERTIES
    ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk:${CMAKE_BINARY_DIR}/pdk"
    TIMEOUT 120
)
