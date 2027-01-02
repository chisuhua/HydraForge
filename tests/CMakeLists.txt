# 启用测试支持
enable_testing()

# Catch2 单头文件路径
set(CATCH_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR})

# 定义创建单个 Catch2 测试的函数
function(add_catch_test TEST_NAME)
    # 参数：测试名称，其余为该测试的源文件（不含 catch_amalgamated.cpp/main_test_runner.cpp）
    set(SOURCES ${ARGN})

    # test_skill_interpreter 需要自定义 main（支持 --skill-child 早期分支）
    if(TEST_NAME STREQUAL "test_skill_interpreter")
        list(APPEND SOURCES
            ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp
            ${CATCH_INCLUDE_DIR}/main_skill_test_runner.cpp
        )
    else()
        # 自动包含 catch_amalgamated.cpp 和 main_test_runner.cpp
        list(APPEND SOURCES ${CATCH_INCLUDE_DIR}/catch_amalgamated.cpp main_test_runner.cpp)
    endif()

    # 创建可执行文件
    add_executable(${TEST_NAME} ${SOURCES})

    # 包含目录
    target_include_directories(${TEST_NAME} PRIVATE
        ${CATCH_INCLUDE_DIR}
        ${PROJECT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
        ${PROJECT_SOURCE_DIR}/external/inja/include
        ${PROJECT_SOURCE_DIR}/external/yaml-cpp/include
        ${PROJECT_SOURCE_DIR}/external/taskflow
        ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/include
    )

    target_link_libraries(${TEST_NAME} PRIVATE agenticdsl agenticdsl_modules_parser yaml-cpp::yaml-cpp)

    # 仓库根 / 构建根（供测试定位仓库内文件与 PDK .so，避免硬编码绝对路径）
    target_compile_definitions(${TEST_NAME} PRIVATE
        HYDRAFORGE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
        HYDRAFORGE_BUILD_DIR="${CMAKE_BINARY_DIR}")
    # Plugin 模块 (Sprint 5): dlopen/dlsym 实现的 PluginLoader
    target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_modules_plugin)
    # Sprint 16 (B.5): test_system_nodes 需要 EndNode 定义 (来自 agenticdsl_modules_system)
    target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_modules_system)
    # Sprint 23 (T14): 行为回归测试套件需要 testing 模块
    if(TEST_NAME MATCHES "^test_behavioral_regression")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_modules_testing)
    endif()
    # Sprint 24 (T15): TrajectoryIR 测试需要 ir 模块 (backends + pass)
    if(TEST_NAME STREQUAL "test_trajectory_ir")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_modules_ir)
    endif()
    # Phase 1 (capture-mode-and-distillation-writer-v1): FileDistillationWriter 测试需要 distillation 模块
    if(TEST_NAME STREQUAL "test_distillation_writer")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_distillation)
    endif()
    # Real-LLM only validation (2026-09-29): Distillation Capture Training 真 LLM 测试
    if(TEST_NAME STREQUAL "test_distillation_capture_training_real_llm")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_distillation)
    endif()
    # Phase 2 (capture-mode-and-distillation-writer-v1): TrajectoryIR bridge 测试需要 distillation 模块
    if(TEST_NAME STREQUAL "test_trajectory_bridge")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_distillation)
    endif()
    # Phase 6c (adr-0086-v1-1-harness-change-confounder): Attribution layer 测试需要 evolution 模块
    if(TEST_NAME STREQUAL "test_credit_assignment")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_evolution)
    endif()
    # Real-LLM only validation (2026-09-29): Harness-RSI 真 LLM mutation proposal 测试
    if(TEST_NAME STREQUAL "test_harness_mutation_proposal_real_llm")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_evolution)
    endif()
    # harness-mutation-commit-persist (2026-10-15, M1 路径 A 修正后): commit + IGenomeRegistry persist 集成测试
    if(TEST_NAME STREQUAL "test_harness_mutation_commit_persist")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_evolution)
    endif()
    # Phase 6c (2026-09-16-h-d-m-transition-guard): Transition Guard 测试需要 evolution 模块
    if(TEST_NAME STREQUAL "test_transition_guard")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_evolution)
    endif()
    # Phase 6c (2026-09-20-ig-genome-registry-walk-ancestors): judge_data_freshness integration tests
    if(TEST_NAME STREQUAL "test_genome_walk_ancestors")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_evolution)
    endif()
    # Phase 6c (2026-09-16-harness-rsi-pilot C4): apply_harness_mutation 4 cases
    if(TEST_NAME STREQUAL "test_harness_rsi_pilot")
        target_link_libraries(${TEST_NAME} PRIVATE agenticdsl_evolution)
    endif()
    target_compile_definitions(${TEST_NAME} PRIVATE CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1)

    # temporal_agent 测试需要直接链接 plugin 源码 (pdk_register_tools + pdk_plugin_info)
    if(TEST_NAME MATCHES "^test_temporal_agent")
        target_sources(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/pdk_entry.cpp
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/temporal_client.cpp
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/temporal_client_pool.cpp
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/workflow_callback_channel.cpp
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/namespace_manager.cpp
        )
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src
        )
        target_link_libraries(${TEST_NAME} PRIVATE dl)
    endif()

    # session_agent 测试需要直接链接 plugin 源码 (ADR-0079 v1.1 append-only 修复验证)
    if(TEST_NAME MATCHES "^test_session_store|^test_session_node_id_addressing|^test_session_extract_fork|^test_session_branch_cursor")
        target_sources(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/session_agent/src/session_store.cpp
        )
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/session_agent/include
        )
    endif()

    # EventLog 测试 (ADR-0080 v1.1)
    if(TEST_NAME MATCHES "^test_event_log")
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/src/core
        )
    endif()

    if(TEST_NAME MATCHES "^test_grpc_temporal_backend")
        target_sources(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/temporal_client.cpp
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/grpc_temporal_backend.cpp
        )
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/include
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src
        )
    endif()

    if(TEST_NAME MATCHES "^test_pdk_register_agent")
        target_sources(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/pdk_entry.cpp
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src/temporal_client.cpp
        )
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/include
            ${PROJECT_SOURCE_DIR}/pdk/temporal_agent/src
        )
    endif()

    if(TEST_NAME MATCHES "^test_provider_(refresh|register_dynamic|switch|dynamic_lifecycle|dynamic_integration|factory_concurrent)")
        set(PROVIDER_AGENT_TEST_SOURCES
            ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/credential_store.cpp
            ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/pdk_entry.cpp
            ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/provider_resolve.cpp
            ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/provider_refresh.cpp
        )
        if(EXISTS ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/provider_register_dynamic.cpp)
            list(APPEND PROVIDER_AGENT_TEST_SOURCES ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/provider_register_dynamic.cpp)
        endif()
        if(EXISTS ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/provider_switch.cpp)
            list(APPEND PROVIDER_AGENT_TEST_SOURCES ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src/provider_switch.cpp)
        endif()
        target_sources(${TEST_NAME} PRIVATE ${PROVIDER_AGENT_TEST_SOURCES})
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/provider_agent/include
            ${PROJECT_SOURCE_DIR}/pdk/provider_agent/src
        )
        target_link_libraries(${TEST_NAME} PRIVATE dl)
    endif()

    # 注册为 CTest 测试
    add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})

    # test_cloud_llm_live / test_cloud_llm_third_party 需真实 API key，标记为 live 标签，CI 默认不跑
    if(TEST_NAME STREQUAL "test_cloud_llm_live" OR TEST_NAME STREQUAL "test_cloud_llm_third_party")
        set_tests_properties(${TEST_NAME} PROPERTIES LABELS "live")
        # 当 AGENTICDSL_ENABLE_LIVE_TESTS=ON 时，启用真实 API 调用测试
        # 默认 OFF → 编译 disabled 占位 case (no-op)，保证文件仍被识别为有效 Catch2 测试源
        if(AGENTICDSL_ENABLE_LIVE_TESTS)
            target_compile_definitions(${TEST_NAME} PRIVATE AGENTICDSL_ENABLE_LIVE_TESTS)
            message(STATUS "[live-tests] ${TEST_NAME} enabled — will hit real LLM APIs")
        endif()
    endif()

    # Real LLM tests need longer timeout (DeepSeek API call 10-30s, retries multiply).
    # Per-test TIMEOUT overrides `ctest --timeout N` so user can keep default 20s
    # without killing slow network tests. 60s covers 3-retry plan_execute_loop worst case.
    # Affected: 2026-09-09 20s-timeout audit — 8 tests timeout, 2 flakes (Failed not Timeout).
    set(_REALLLM_TIMEOUT_TESTS
        test_cognitive_worker
        test_session_writer_eventlog_integration
    )
    list(FIND _REALLLM_TIMEOUT_TESTS "${TEST_NAME}" _idx)
    if(_idx GREATER -1)
        set_tests_properties(${TEST_NAME} PROPERTIES TIMEOUT 60)
    endif()

    # test_plan_execute_realllm: 3 TEST_CASE × (plan_phase + execute_phase + verify_phase)
    # × retry up to 3 times = worst case 12 deepseek API calls.
    # DeepSeek API 单次 10-30s, 含 reasoning 模式 → 需 180s+
    if(TEST_NAME STREQUAL "test_plan_execute_realllm")
        set_tests_properties(${TEST_NAME} PROPERTIES TIMEOUT 180)
    endif()

    # Real-LLM only validation (2026-09-29): must_realllm label (per user
    # "只有通过了真实 LLM 验证才判定通过" + AGENTS.md Reverse Indicator Rule)
    # CI 跑两步: (1) ctest -LE must_realllm 跑所有非 LLM 测试;
    #              (2) ctest -L must_realllm 跑真 LLM (需 DEEPSEEK_API_KEY/MINIMAX_API_KEY)
    if(TEST_NAME MATCHES "^test_react_loop_real_llm$|^test_plan_execute_realllm$|^test_gepa_loop_real_llm$|^test_skill_compiler_real_llm$|^test_distillation_capture_training_real_llm$|^test_harness_mutation_proposal_real_llm$|^test_pdk_chat_session_harness_real_llm$|^test_generate_subgraph_real_llm$")
        set_tests_properties(${TEST_NAME} PROPERTIES LABELS "must_realllm")
    endif()

    # Phase 1 出口判据（真实 LLM ctest ≥ 2）：2 case × 最多 4 turn 真实调用
    # qwen-plus / deepseek 单次 3-10s ⇒ 300s 给足缓冲（含重试余量）。
    if(TEST_NAME STREQUAL "test_pdk_chat_session_harness_real_llm")
        set_tests_properties(${TEST_NAME} PROPERTIES TIMEOUT 300)
    endif()

    # DSL runtime / meta-loop labels (Phase 0.7 测试先行):
    #   ctest -L dsl-runtime   → 语义契约套件（无 token）
    #   ctest -L meta-loop     → generate_subgraph 元循环矩阵（mock，无 token）
    if(TEST_NAME STREQUAL "test_dsl_semantics")
        set_tests_properties(${TEST_NAME} PROPERTIES LABELS "dsl-runtime" TIMEOUT 60)
    endif()
    if(TEST_NAME STREQUAL "test_generate_subgraph_e2e")
        set_tests_properties(${TEST_NAME} PROPERTIES LABELS "meta-loop" TIMEOUT 60)
    endif()
    if(TEST_NAME STREQUAL "test_llm_tool_protocol")
        set_tests_properties(${TEST_NAME} PROPERTIES LABELS "tool-protocol" TIMEOUT 60)
    endif()

    # Real LLM stress test: 8 workers × 20 deepseek tasks = 160 API calls
    # SerializingDecorator 串行化 → 需 300s+ (单次 API 1-2s × 160 = 160-320s + 重试开销)
    if(TEST_NAME STREQUAL "test_cloud_adapter_multithread")
        set_tests_properties(${TEST_NAME} PROPERTIES TIMEOUT 300)
    endif()

    # test_async_bridge 仅链接 Taskflow (C2 Day 1-2 移除 async_simple, ADR-0030 V2 决策)
    if(TEST_NAME STREQUAL "test_async_bridge")
        target_link_libraries(${TEST_NAME} PRIVATE Taskflow)
    endif()

    # test_skill_interpreter 需要 CATCH_AMALGAMATED_CUSTOM_MAIN
    # 自定义 main() 支持 --skill-child 早期分支
    if(TEST_NAME STREQUAL "test_skill_interpreter")
        target_compile_definitions(${TEST_NAME} PRIVATE CATCH_AMALGAMATED_CUSTOM_MAIN)
    endif()

    # budget_agent hook 集成测试需要 .so 路径 (dlopen)
    # test_hook_wiring_e2e 走 PluginLoader 真实加载同一 .so（ADR-0069 §7 条件 6 E2E 腿）
    if(TEST_NAME STREQUAL "test_budget_agent_hooks" OR TEST_NAME STREQUAL "test_hook_wiring_e2e"
       OR TEST_NAME STREQUAL "test_hook_source_revocation")
        target_compile_definitions(${TEST_NAME} PRIVATE
            TEST_BUDGET_AGENT_SO_PATH="${CMAKE_BINARY_DIR}/pdk/budget_agent/libBudgetAgent.so")
        target_link_libraries(${TEST_NAME} PRIVATE dl)
    endif()

    # Pi #53 扩展面 E2E：需要测试专用探针插件的 .so 路径（dlopen）
    if(TEST_NAME STREQUAL "test_extension_registry_e2e")
        target_compile_definitions(${TEST_NAME} PRIVATE
            TEST_EXT_PROBE_SO_PATH="${CMAKE_BINARY_DIR}/tests/test_plugins/ext_probe/libExtProbePlugin.so")
        target_link_libraries(${TEST_NAME} PRIVATE dl)
    endif()

    # session-manager-jsonl-v2 (2026-08-05): session_manager.cpp 已在 agenticdsl_core 生产库,
    # 4 个 test target 通过 link agenticdsl_core 自动获得, 无需单独 target_sources.
    # chat-session-pdk-lift Change 1/2 (2026-09-14): lifted ChatSession +
    # CancellationRegistry 实现位于 pdk/chat_session (STATIC lib).
    if(TEST_NAME MATCHES "^test_pdk_chat_session")
        target_link_libraries(${TEST_NAME} PRIVATE pdk_chat_session)
        # harness 头（agent_harness.h）位于 pdk/chat_session/src 且不对外导出
        # ⇒ 需要直接驱动 harness 的测试显式加路径（pdk_chat_session PUBLIC include 只到 pdk/chat_session/include）。
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/chat_session/src)
    endif()

    # ADR-0096 D1/D2（loop-runtime-execution-scope-e1）：ChatSession run-scope 用例
    # 需要 pdk_chat_session 链接 + agent_harness.h 头路径（同 test_pdk_chat_session 条件）。
    if(TEST_NAME STREQUAL "test_chat_session_llm_scope")
        target_link_libraries(${TEST_NAME} PRIVATE pdk_chat_session)
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/chat_session/src)
    endif()

    # ADR-0096 D4（run-ledger-subengine-wiring）：ExtensionDenied 早退 release 用例需要
    # AgentHarness（pdk_chat_session）链接 + agent_harness.h 头路径（同上）。
    if(TEST_NAME STREQUAL "test_run_ledger_subengine_wiring")
        target_link_libraries(${TEST_NAME} PRIVATE pdk_chat_session)
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
            ${PROJECT_SOURCE_DIR}/pdk/chat_session/include)
    endif()

    # ADR-0096 D4/H3（run-ledger-usd-cost-wiring）：harness + ledger USD 断言
    if(TEST_NAME STREQUAL "test_run_ledger_usd_cost_wiring")
        target_link_libraries(${TEST_NAME} PRIVATE pdk_chat_session)
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
            ${PROJECT_SOURCE_DIR}/pdk/chat_session/include)
    endif()

    # ADR-0096 D4（run-ledger-subengine-wiring）：ProviderLLMTool 流式/空文本入账用例
    # 白盒包含 pdk/loop_agent/src/pdk_entry.cpp（TU-local ProviderLLMTool）⇒ 需要
    # pdk_chat_session（cancellation_globals）链接与其 include 路径。
    if(TEST_NAME STREQUAL "test_run_ledger_provider_llm_tool")
        target_link_libraries(${TEST_NAME} PRIVATE pdk_chat_session)
        target_include_directories(${TEST_NAME} PRIVATE
            ${PROJECT_SOURCE_DIR}/pdk/loop_agent/include
            ${PROJECT_SOURCE_DIR}/pdk/chat_session/include)
    endif()
endfunction()

# ================================
# 方案一：为每个 test_xxx.cpp 创建独立测试（推荐）
# ================================

# Pi #53：测试专用扩展面探针插件（SHARED ⇒ 可被 PluginLoader 真实 dlopen）。
# ⚠️ 只服务测试：它导出 canonical ABI `pdk_register_extension`（ADR-0069 §8.3），
#    订阅 5 类事件 + 注册一个 transform_context 变换器。
add_library(ExtProbePlugin SHARED
    test_plugins/ext_probe/ext_probe.cpp
)
target_include_directories(ExtProbePlugin PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/src
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
)
set_target_properties(ExtProbePlugin PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests/test_plugins/ext_probe"
    PREFIX "lib"
)

file(GLOB SINGLE_TEST_SOURCES "test_*.cpp")
# 列出所有独立的测试源文件（每个文件一个测试）
#set(SINGLE_TEST_SOURCES
#    test_basic.cpp
#    test_engine.cpp
#    test_parser.cpp
#    test_scheduler.cpp
#)

# 为每个源文件创建一个独立的测试
foreach(TEST_SRC ${SINGLE_TEST_SOURCES})
    # 提取测试名，如 test_reg.cpp -> test_reg
    get_filename_component(TEST_NAME ${TEST_SRC} NAME_WE)
    # real-llm-core-coverage Phase 0: sibling (chat-real-llm-coverage) 已在
    # examples/pdk_chat_demo/tests 注册同名 target → core 树副本改名避免 CMP0002 冲突
    if(TEST_NAME STREQUAL "test_real_llm_env_helper")
        set(TEST_NAME "test_real_llm_env_helper_core")
    endif()
    add_catch_test(${TEST_NAME} ${TEST_SRC})
    # ADR-0099 V2/V4/V6：生产 loop_agent 插件经 dlopen 加载，需导出宿主符号
    if(TEST_NAME STREQUAL "test_loop_parent_policy_propagation")
        target_link_options(${TEST_NAME} PRIVATE -Wl,--export-dynamic)
    endif()
    # ADR-0023 v1.1 V1（A′ 矩阵）：dlopen libLoopAgent.so 需导出宿主符号 + 构建依赖
    if(TEST_NAME STREQUAL "test_subengine_wire_envelope")
        target_link_options(${TEST_NAME} PRIVATE -Wl,--export-dynamic)
        if(TARGET LoopAgent)
            add_dependencies(${TEST_NAME} LoopAgent)
        endif()
    endif()
    # ADR-0096 D4（run-ledger-subengine-wiring）：dlopen libLoopAgent.so 需导出宿主符号 + 构建依赖
    if(TEST_NAME STREQUAL "test_run_ledger_subengine_wiring")
        target_link_options(${TEST_NAME} PRIVATE -Wl,--export-dynamic)
        if(TARGET LoopAgent)
            add_dependencies(${TEST_NAME} LoopAgent)
        endif()
    endif()
endforeach()

# P4 perf 基准测试子目录
add_subdirectory(perf)

# ADR-0074 C1 — few-shot 数据测试使用相对路径 lib/prompts/fewshot, 需以仓库根为工作目录
if(TEST test_few_shot_examples)
    set_tests_properties(test_few_shot_examples PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# ADR-0074 C2 — golden suite 测试使用相对路径 lib/prompts/golden, 需以仓库根为工作目录
if(TEST test_golden_suite)
    set_tests_properties(test_golden_suite PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# ADR-0074 C3 — V1/V2/V3 prompt 测试经 V2/V3 相对路径读取 lib/prompts/fewshot,
# 需以仓库根为工作目录
if(TEST test_prompt_v1_v2_v3)
    set_tests_properties(test_prompt_v1_v2_v3 PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# ADR-0074 C3 — measure_prompt_baseline 测试: 注入 CLI 实际路径 + 相对 golden dir
# 需以仓库根为工作目录 (CLI 默认 --golden-dir lib/prompts/golden)
if(TEST test_measure_prompt_baseline)
    target_compile_definitions(test_measure_prompt_baseline PRIVATE
        TEST_MEASURE_CLI_PATH="$<TARGET_FILE:measure_prompt_baseline>")
    set_tests_properties(test_measure_prompt_baseline PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# phase-7a-baseline-retest-v2 — baseline retest 脚本测试 spawn 相对路径
# scripts/evidence-gate-v1.sh, 需以仓库根为工作目录
if(TEST test_baseline_retest_scripts)
    set_tests_properties(test_baseline_retest_scripts PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# T21 — test_prompt_evidence_gate 需以仓库根为工作目录
# (lib/prompt/few_shots + lib/prompt/golden 相对路径 + python 工具调用)
if(TEST test_prompt_evidence_gate)
    set_tests_properties(test_prompt_evidence_gate PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# Wave 3 Phase 1 — test_training_data_pipeline 调用 scripts/prepare_training_data.py
# (相对路径 python 脚本, 需以仓库根为工作目录; Oracle pre-impl review C1)
if(TEST test_training_data_pipeline)
    set_tests_properties(test_training_data_pipeline PROPERTIES
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})
endif()

# ─────────────────────────────────────────────────────────────
# C6+C7 (from-roadmap-phase-6c-execution-dsl): dual_syntax_lint 独立可执行工具
# C7 lint 工具: 检测 legacy 语法 → warning + 行级豁免 + 新文件 heuristic
# 供 test_dsl_extensions 通过 TEST_DUAL_SYNTAX_LINT_PATH 调用
# ─────────────────────────────────────────────────────────────
add_executable(dual_syntax_lint
    ${PROJECT_SOURCE_DIR}/src/modules/parser/dual_syntax_lint.cpp
)
target_include_directories(dual_syntax_lint PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
)

# test_dsl_extensions 注入 lint 二进制路径 (E2E 调用)
if(TEST test_dsl_extensions)
    target_compile_definitions(test_dsl_extensions PRIVATE
        TEST_DUAL_SYNTAX_LINT_PATH="$<TARGET_FILE:dual_syntax_lint>")
endif()

# ─────────────────────────────────────────────────────────────
# Sprint 7 Day 3 quick win (Oracle Top 2 - 推迟自 Day 2 spot-check):
# 静态 grep 锁定 fork 状态契约, 防止 Day 1 fork dedup 回归。
# 详见: tests/test_fork_static_contracts.sh
# 关联 Oracle: ses_111741590ffeF6HMxhgYq7YKrr
# 关联 spec: openspec/changes/sprint-7-tech-debt-followup/specs/sprint-7-tech-debt-followup/spec.md
# ─────────────────────────────────────────────────────────────
add_test(NAME test_fork_static_contracts
         COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test_fork_static_contracts.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# ─────────────────────────────────────────────────────────────
# G3 sync-pdk-contract-header: PDK contract 头同步 DRY_RUN 离线验证
# 详见: tests/test_sync_pdk_contract.sh
# 关联 spec: openspec/changes/sync-pdk-contract-header/specs/sync-pdk-contract-header/spec.md
# ─────────────────────────────────────────────────────────────
add_test(NAME test_sync_pdk_contract
         COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test_sync_pdk_contract.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# ─────────────────────────────────────────────────────────────
# L2 evolution finalization T0.1 — nested configure detection.
# Detects build/tests/CMakeCache.txt + build/examples-tests/CMakeCache.txt
# which clobber the outer CTestTestfile causing "No tests were found!!!"
# from project root ctest invocation.
# 详见: scripts/check-no-nested-configure.sh
# 关联 spec: openspec/changes/2026-09-26-l2-evolution-finalization/specs/l2-evolution/spec.md
#            (Requirement: hermetic-home-composition + housekeeping)
# ─────────────────────────────────────────────────────────────
add_test(NAME housekeeping_no_nested_configure

         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-no-nested-configure.sh)

# ─────────────────────────────────────────────────────────────
# Phase 0.7 — known-defect 登记表与源码标记必须一致（双向前置守卫）。
# 关联: tests/DSL_KNOWN_DEFECTS.md / .rddf/improvements/dsl-test-first-harness.md
# ─────────────────────────────────────────────────────────────
# httplib SSL 宏必须全局定义（禁止 TU 内 #define）—— ODR 守卫
add_test(NAME housekeeping_httplib_macro
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-httplib-macro.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

add_test(NAME housekeeping_known_defects
         COMMAND python3 ${PROJECT_SOURCE_DIR}/scripts/check-known-defects.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# change 2026-12-05-tool-registry-read-safety：COW 并发契约的**声明**守卫
# （spec R3「范围与缺口 MUST 写成可核对的声明」的那一半原本只能靠人读注释）
# 判据：排除项三条 + TOCTOU + 无「是线程安全的」式无限定承诺 + 无裸容器成员残留。
add_test(NAME housekeeping_toolregistry_contract_doc
         COMMAND python3 ${PROJECT_SOURCE_DIR}/scripts/check-toolregistry-contract-doc.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# change 2026-12-09-spec-baseline-promotion：
# 「归档 change 的 spec delta MUST 提升为生效 spec」的机械守卫。
# 判据：archive 里出现过的 capability ⇒ openspec/specs/<cap>/spec.md 必须存在，
#       且结构必须是生效态（## Purpose + ## Requirements），MUST NOT 含 delta 专属节。
# 历史缺口按 tools/spec_baseline_allowlist.txt 显式豁免（只减不增）。
# 输出契约：无论通过与否都必须打印「豁免 N 项 / 未豁免缺口 M 项」（豁免规模可见）。
add_test(NAME housekeeping_spec_baseline
         COMMAND rddf openspec baseline --quiet --project-root ${PROJECT_SOURCE_DIR}
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# change 2026-12-09-rddf-status-vocabulary：
# ① 状态行守卫：每份提案恰好 1 行 `## Status:`，token ∈ 8 类白名单，emoji 与词绑定。
# ② 索引同步：`.rddf/improvement-suggestions.md` 必须由 gen-improvement-index.py 生成且一致。
# 两者都从 tools/rddf_status.py 取词表（单一真源）。
add_test(NAME housekeeping_rddf_status
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_rddf_status.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

add_test(NAME housekeeping_improvement_index
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/gen-improvement-index.py --check
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# AGENTS.md 治理（ADR-0093，2026-12-13）：
# 根 AGENTS.md 此前不在 docs/GOVERNANCE.md §一 的分层内且无任何守卫
# ⇒ 实测 2154 行里 865 行（40%）是流水账。判据（详见 tools/check_agents_md_shape.py docstring）：
# ① 行数 ratchet 只减不增（cap 还受 CEILINGS 硬顶约束，改常量不能越过 400）
# ② 禁 `##`–`####` 级 `<日期>` 形态节 + 禁 Changelog / Ship Log / 日志 / 流水账等别名
# ③ 退役段（Recent Changes 及其别名，大小写不敏感）必须是**纯指针**：非 blockquote 行数 = 0
# ④ 模式索引表编号**多重集** == 正文 `#### N.`（防删契约换行数、防删掉重复编号一份）
# ⑤ MAX_SLACK：cap 比实测高 >20 行 ⇒ 提示下调基线（防 ratchet 静默放宽）
# 覆盖 8 个路由落点（ADR-0093 D3）：根 AGENTS.md / engineering-patterns / guides/testing /
# tests/AGENTS.md / src 下 4 个模块 AGENTS.md
add_test(NAME housekeeping_agents_md_shape
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_agents_md_shape.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# 同上守卫的**判别力自检**（2026-12-13 新增判据 ⑦：ADR-0093 D3 的两个会话记录落点
# `.rddf/audits/` + `.rddf/handoffs/` 此前零守卫 ⇒ D3 把「会话工作日志」路由过去后，
# 它们就是下一个无守卫堆放场）。
# 判据：① 合规文件不报；② `## Changelog` 报别名；③ `### 2026-12-13 …` 报日期形态；
# ④ 未登记的新文件报「未在 TARGETS 登记」（显式清单外的新文件不得从约束下溜走）；
# ⑤ 突变体对照（LOG_DIRS 置空）⇒ ④ 变绿 ⇒ 证明 ④ 有判别力（非恒绿断言）。
add_test(NAME housekeeping_agents_md_shape_selftest
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_agents_md_shape.py --self-test
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# ADR-0093 §Verification 未勾项：迁移**逐字性**可复现判据。
# 治理第 2/3 期把 609 行判据正文 + 363 行操作手册从 AGENTS.md 迁出；迁移时逐次做了
# 「Python list 完全相等」比对但脚本没留下 ⇒ 只能 trust commit message。
# 判据：git show <迁移前 commit>:AGENTS.md 的源段 == 当前目标文件的迁入段（list 相等）。
# 退化：历史 commit 不可得（浅克隆 / squash）⇒ SKIP + exit 0，不判失败（不是内容错了）。
add_test(NAME housekeeping_agents_migration_fidelity
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/verify_agents_migration.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# 提案台账守卫（提案 `improvement-creation-ledger-wiring`）：
# 新建提案要动三处（提案 `## Status:` / 生成段 / 手写路线图表），前两处各有守卫，
# 手写表此前**零守卫** ⇒ 实测过「提案已 CANCELLED、手写表仍 OPEN」。
# 判据：手写表无悬空链接、无重复；带 `<!-- ledger-required -->` 标记（new-improvement.py 写入）
# 的提案必须已登记手写表。
add_test(NAME housekeeping_improvement_ledger
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_improvement_ledger.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# 提案台账守卫的**判别力自检**（2026-12-14）：判据 4（链接路径必须解析到真实文件）
# 落地时补的。判据 1 只比对链接的**文件名 stem** ⇒ 链接**路径写错**照样放行：
# 实测生成段的 126 处链接写成 `[name](name.md)`，从 `.rddf/` 解析到 `.rddf/<name>.md`
# （不存在，真实位置在 `.rddf/improvements/`）⇒ 全断而守卫全绿。
# 判据：① 规范链接不报；② **旧形态**链接（断链）必报；③ 指向不存在文件必报；
# ④ 突变体对照（判据 4 失效）⇒ ②③ 变绿 ⇒ 证明判据 4 有判别力（非恒绿断言）。
add_test(NAME housekeeping_improvement_ledger_selftest
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_improvement_ledger.py --self-test
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# SDK 归档清单漂移守卫（D1 / 形态 3b，2026-12-14）：
# `AGENTICDSL_INSTALL_SDK=ON` 走「头 + 归档 + 手写 Config」，**不走** install(EXPORT)
# ⇒ 归档清单在根 CMakeLists 的 `_hf_sdk_static_libs` 与
#   `cmake/hydraforgeConfig.cmake.in` 的 `_hydraforge_sdk_archives` 各写一份。
# 两处漂移的后果是**静默的**：Config 少一项 ⇒ 下游 find_package 成功但链接期
# undefined reference；多一项 ⇒ 只在**下游**构建时 FATAL_ERROR。
# 判据：J1 两处集合双向相等；J2 每个名字都是真实 `add_library(... STATIC)`
# （防拼写错 —— 该错误只在 AGENTICDSL_INSTALL_SDK=ON 时才暴露，CI 默认 OFF 跑不到）；
# J3 Config 必须带 CPPHTTPLIB_OPENSSL_SUPPORT 的 INTERFACE 契约（ODR 防线）。
add_test(NAME housekeeping_sdk_archive_list
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_sdk_archive_list.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# 同上守卫的判别力自检：Config 少 1 项 ⇒ J1 红；两处同错名 ⇒ J2 红；
# 去掉 ODR 宏契约 ⇒ J3 红（三个突变体，证明不是恒绿断言）。
add_test(NAME housekeeping_sdk_archive_list_selftest
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_sdk_archive_list.py --self-test
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# change 2026-12-09-adr-index-audit-status-alignment：
# 同一批 ADR 的状态被 adr_relationships.py / doc_metrics.py / adr_lint.py 各自解析，
# 历史上三份正则不同 ⇒ relationships.md 与 active-status.md 的计数互相矛盾。
# 判据：逐文件状态对拍（非 impl-scope 部分）+ 7 标签白名单 + 两侧扫描集大小对账。
add_test(NAME housekeeping_adr_status_parity
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/check_adr_status_parity.py
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# docs_drift_audit 场景 4 的**状态门槛**判别力自检（2026-12-13 修「提到 ≠ 声明」缺陷）：
# 场景 4 原来用「全文搜 ✅ Approved / 🟡 Partial」当扫描门槛 ⇒ ADR 正文里**引用他文档**
# 或**描述未来翻牌**的状态字样会被当成本文档的声明（实测 adr-0002 / adr-0076 / adr-0089-v1-3
# 三份 ADR 因此被误扫）。现改为读 `## 状态` 章节（复用 tools/adr_relationships.py 的规范解析器）。
# 判据：① 引用他文档状态的 ADR 不报 drift；② 本文档自称 Approved 且类缺失**仍须**报 DRIFT；
# ③ 突变体对照（把门槛退回全文搜状态词）⇒ ① 变红 ⇒ 证明 ① 有判别力（非恒绿断言）。
add_test(NAME housekeeping_docs_drift_scenario4_status_gate
         COMMAND python3 ${PROJECT_SOURCE_DIR}/tools/docs_drift_audit.py --self-test
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# change 2026-12-09-adr-0072-d1-scope-closure：
# ADR-0072 v1.1 amendment D1 的**文本层**守卫。
# ① tool_result.h 无指针式所有权成员 ② 无 ToolStreamHandle ③ apply_post_hooks 签名未变
# ④ ADR-0072 §D1 含「不采用」且 amendment 指针有效 ⑤ ADR-0060 每处 stream_handle 带否定词
# ⑥ 旧事件名每次出现带取代标记 ⑦ §影响范围 旧路径带订正标记 ⑧ ADR-0068 payload 栏含 session_id
# ⑨ dsl.md 写明「当前流式路径不执行任何 redaction」
# ⚠️ 语义层（可拷贝 + 拷贝独立 + JSON round-trip）在 tests/test_tool_result_value_semantics.cpp。
# 突变体自检（≥4 种 + 空变异对照）由 scripts/check-adr0072-d1-scope.sh --self-test 手动跑（会改文件）。
add_test(NAME housekeeping_adr0072_d1_scope
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-adr0072-d1-scope.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# 工具输出敏感性守卫（change 2026-12-10-stream-sensitive-tool-classification，design D5-1）
# 判据：每个 contextual（真流式生产者）注册点的 ToolMetadata 块内 MUST 显式声明 sensitive_output。
# ⚠️ 覆盖边界：不含 V1 切片回放路径（任何工具经 stream:true 都会切片写出）—— 那条外发面归
#    adr-0072-d1-stream-redaction 的闸口。突变体自检：bash scripts/check-tool-sensitivity.sh --self-test
add_test(NAME housekeeping_tool_sensitivity
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-tool-sensitivity.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# ─────────────────────────────────────────────────────────────
# Phase 0.7 — 示例冒烟：examples/agent_loop 必须可运行（退出码 0）。
# 背景: 该示例曾因未解 CostTrackingDecorator 而必然失败（无测试发现）。
# 关联: .rddf/improvements/dsl-test-first-harness.md（第 4 部分）
# ─────────────────────────────────────────────────────────────
if(TARGET agent_loop)
    add_test(NAME examples_agent_loop_smoke
             COMMAND $<TARGET_FILE:agent_loop> ${PROJECT_SOURCE_DIR}/examples/agent_loop/initial.md)
    set_tests_properties(examples_agent_loop_smoke PROPERTIES
        LABELS "smoke" TIMEOUT 60
        # 退出码 0 还不够：示例曾在中途失败但走到 return 0 的路径上。
        # 断言汇总行，确保 3 轮迭代真的跑完。
        # ⚠️ PASS_REGULAR_EXPRESSION 是**列表**（多个正则之间是 OR，不是 AND）⇒
        #    「Steps executed: 3」与「EXTERNAL_DRIVEN_LOOP」不能塞进同一个属性。
        #    迁移期 fallback 标记（ADR-0090 §五 V7）由下面的 examples_agent_loop_legacy_marker
        #    用脚本（AND 语义）断言。
        PASS_REGULAR_EXPRESSION "Steps executed: 3"
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    # ADR-0090 §五 V7：迁移期 fallback 形态必须输出固定标记 EXTERNAL_DRIVEN_LOOP，
    # 且该标记不得出现在 harness 路径输出中（后者由 tests/test_external_driven_loop_marker.cpp 守）。
    # 用 CMake 脚本断言（execute_process 抓真实 stdout）：PASS_REGULAR_EXPRESSION 表达不了
    # 「两个标记必须同时出现」（它是 OR 语义）。
    add_test(NAME examples_agent_loop_legacy_marker
             COMMAND ${CMAKE_COMMAND}
                     -DEXAMPLE_BIN=$<TARGET_FILE:agent_loop>
                     -DDSL_FILE=${PROJECT_SOURCE_DIR}/examples/agent_loop/initial.md
                     -P ${PROJECT_SOURCE_DIR}/scripts/acceptance/check-legacy-loop-marker.cmake
             WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    set_tests_properties(examples_agent_loop_legacy_marker PROPERTIES
        LABELS "smoke" TIMEOUT 60)
endif()

# ─────────────────────────────────────────────────────────────
# fix-agent-simple-dsl-relative-next — agent_simple 示例冒烟：
# agent_simple 必须可运行（退出码 0 + 汇总行）。
# ─────────────────────────────────────────────────────────────
if(TARGET agent_simple)
    add_test(NAME examples_agent_simple_smoke
             COMMAND $<TARGET_FILE:agent_simple>)
    set_tests_properties(examples_agent_simple_smoke PROPERTIES
        LABELS "smoke" TIMEOUT 60
        PASS_REGULAR_EXPRESSION "\\[OK\\] Engine ready\\. Execution succeeded\\."
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endif()

# ─────────────────────────────────────────────────────────────
# generate-subgraph-min-support Phase 4 — meta-loop 示例冒烟：
# examples/meta_loop 必须可运行（退出码 0 + 汇总行）。
# ─────────────────────────────────────────────────────────────
if(TARGET meta_loop)
    add_test(NAME examples_meta_loop_smoke
             COMMAND $<TARGET_FILE:meta_loop> ${PROJECT_SOURCE_DIR}/examples/meta_loop/meta_loop.agent.md)
    set_tests_properties(examples_meta_loop_smoke PROPERTIES
        LABELS "smoke" TIMEOUT 60
        PASS_REGULAR_EXPRESSION "meta_loop PASS generation_demo=ok budget_demo=ok"
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
endif()

# ─────────────────────────────────────────────────────────────
# turn-loop-example — mock 冒烟（examples/turn_loop，AC-2）
# if(TARGET turn_loop) 守卫：AGENTICDSL_BUILD_EXAMPLES=OFF 的 tests 树不注册
# ─────────────────────────────────────────────────────────────
if(TARGET turn_loop)
    add_test(NAME examples_turn_loop_smoke
             COMMAND $<TARGET_FILE:turn_loop>)
    set_tests_properties(examples_turn_loop_smoke PROPERTIES
        LABELS "smoke" TIMEOUT 60
        PASS_REGULAR_EXPRESSION "\\[SUMMARY\\] turn_loop PASS mock_scenarios=10"
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        ENVIRONMENT "HYDRAFORGE_PLUGIN_PATH=${PROJECT_BINARY_DIR}/pdk")
endif()

# === Phase 4.1 MCP：假 server 子进程 fixture ==============================
# tests/test_mcp_stdio_transport.cpp 要验的是 **spawn / 换行分帧 / stderr 隔离 /
# 超时 / EOF** 这些进程级行为 —— 只有真子进程能测到，故这里产出一个可执行 fixture。
# 不是 catch 测试（名字不以 test_ 开头 ⇒ 不被 GLOB 收），也不注册成 ctest 用例；
# 由测试用 build_root()/tests/mcp_fake_server 定位（见 test_helpers/repo_paths.h）。
# ─────────────────────────────────────────────────────────────
# Evidence Gate 的 parse_valid 判定器（change 2026-12-10-evidence-gate-real-3model-baseline）
# 用**项目自己的** MarkdownParser 判定，而不是正则近似（见该文件的头注释）。
# 不是 ctest 用例：由 scripts/measure-baseline.py 以 subprocess 调用。
# ─────────────────────────────────────────────────────────────
# 判定器自检（change 2026-12-10-evidence-gate-real-3model-baseline）：
# 若判定器失效，测量会得到「全 false」而**看起来像模型能力差** —— 必须能区分。
add_test(NAME housekeeping_parse_valid_probe
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-parse-valid-probe.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# 脱敏闸口自身开销的基准（change 2026-12-10-stream-redaction-gate，AC-6）
# tool.execution 事件 payload 形状守卫（change 2026-12-10-tool-event-payload-unification，工作项 ①）
# 判据：session_id 的唯一位置 = meta；exporter 对 tool.execution.* 不得保留 args 回退。
add_test(NAME housekeeping_tool_event_payload
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-tool-event-payload.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# 流式口径一致性守卫（change 2026-12-11-stream-contract-consistency-sync）
# 6 条口径判据 + 2 个突变体自检（脚本内 --self-test）
add_test(NAME housekeeping_stream_contract_consistency
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-stream-contract-consistency.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

add_executable(stream_redaction_bench support/stream_redaction_bench.cpp)
target_link_libraries(stream_redaction_bench PRIVATE agenticdsl_core)
set_target_properties(stream_redaction_bench PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# 门槛守卫：≤ 500 µs / 1000 块 × 64B（实测 ≈270 µs ⇒ 1.8× 余量）
add_test(NAME housekeeping_stream_redaction_perf
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-stream-redaction-perf.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

# ADR-0072 D5 文本层守卫：on_stream_end 调用点集合 == 矩阵（R1/R2/R3×3/R5，R4 不调）
add_test(NAME housekeeping_stream_end_call_sites
         COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/check-stream-end-call-sites.sh
         WORKING_DIRECTORY ${PROJECT_SOURCE_DIR})

add_executable(parse_valid_probe support/parse_valid_probe.cpp)
target_link_libraries(parse_valid_probe PRIVATE agenticdsl_core)
set_target_properties(parse_valid_probe PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

add_executable(mcp_fake_server support/mcp_fake_server.cpp)
target_include_directories(mcp_fake_server PRIVATE
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include)
set_target_properties(mcp_fake_server PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

# ADR-0096 D4 / AC-E2-7：禁止 pdk_entry.cpp 硬编码 tokens_used=0 伪装不可用（四态表达守卫）
add_test(NAME housekeeping_no_tokens_used_zero_fill
         COMMAND bash ${CMAKE_SOURCE_DIR}/scripts/check-no-tokens-used-zero-fill.sh
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
