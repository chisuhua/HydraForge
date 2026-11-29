# tests/perf/CMakeLists.txt
# 性能基准测试 — EventLogWriter::query() P4
# 3 cases: 1k / 10k / 100k events (性能目标: 10k < 100ms)
# 设计依据: openspec/changes/event-log-query-api (P4)

# catch_amalgamated.hpp + main_test_runner.cpp (沿用 tests/ 主 CMakeLists 模板)
add_executable(test_event_log_query_perf
    test_event_log_query_perf.cpp
    ${CMAKE_SOURCE_DIR}/tests/catch_amalgamated.cpp
    ${CMAKE_SOURCE_DIR}/tests/main_test_runner.cpp
)

target_include_directories(test_event_log_query_perf PRIVATE
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/external/nlohmann_json/single_include
)

target_link_libraries(test_event_log_query_perf PRIVATE
    agenticdsl
    agenticdsl_modules_parser
)

# 严格阈值默认 **关闭**（2026-11-29 修正）：
#   原先按 CONFIG=Release/RelWithDebInfo 自动定义 ⇒ 常规 Release 构建也在共享机器上跑
#   100ms 级断言，宿主机负载稍高（实测 load 18 / 4 核）即假红（10k 查询 133–213ms）。
#   性能基线应在专用 CI 上显式开启：cmake -DHYDRAFORGE_PERF_STRICT=ON
option(HYDRAFORGE_PERF_STRICT "启用严格性能阈值（仅限专用 CI）" OFF)

target_compile_definitions(test_event_log_query_perf PRIVATE
    CATCH_CONFIG_ENABLE_ALL_STRINGMAKERS=1
    $<$<BOOL:${HYDRAFORGE_PERF_STRICT}>:HYDRAFORGE_PERF_STRICT>
)

add_test(
    NAME test_event_log_query_perf
    COMMAND test_event_log_query_perf
)

# 计时型基线：并行跑（ctest -jN）时测到的是 CPU 争用而非 query 复杂度 ⇒ 必须独占运行。
# 症状（未加 RUN_SERIAL 时）：全量 -j2 下 10k case 的 250ms 阈值约 50% 概率超时失败，
# 单跑恒过；同族问题见 AGENTS.md 模式 #7（timing assertion 需给并行留缓冲）。
set_tests_properties(test_event_log_query_perf PROPERTIES RUN_SERIAL TRUE)
