# scripts/acceptance/check-legacy-loop-marker.cmake
# 功能描述：ADR-0090 §五 V7 的**运行期**判据 —— 迁移期 fallback 形态
#          `examples/agent_loop` 必须退出码 0 且输出含固定标记 EXTERNAL_DRIVEN_LOOP。
# 设计依据：ADR-0090 §五 V7
#          「迁移期 fallback 形态 examples/agent_loop 退出码 0 且输出含固定标记
#            EXTERNAL_DRIVEN_LOOP；该标记不得出现在 harness 路径输出中」
# 作者：AgenticDSL Pi 对齐 Phase 3 收尾
# 最后修改日期：2026-12-02
#
# 为什么用 CMake 脚本而不是 PASS_REGULAR_EXPRESSION：
#   PASS_REGULAR_EXPRESSION 是**列表**属性，多个正则之间是 OR 关系 ⇒
#   「Steps executed: 3」与「EXTERNAL_DRIVEN_LOOP」写在一起会退化成「任一命中即过」
#   （实测踩过：拼成 "A;B" 后删掉 B 仍然 PASS）。
#   本判据需要 AND 语义（两者都必须出现）⇒ 用 execute_process 抓真实 stdout 自行判定。
#
# 「标记不得出现在 harness 路径输出中」不在本脚本范围（harness 不写 stdout）：
#   由 tests/test_external_driven_loop_marker.cpp 以源码级断言承担。

if(NOT DEFINED EXAMPLE_BIN OR NOT DEFINED DSL_FILE)
  message(FATAL_ERROR "check-legacy-loop-marker.cmake: 缺 EXAMPLE_BIN / DSL_FILE")
endif()

execute_process(
  COMMAND "${EXAMPLE_BIN}" "${DSL_FILE}"
  WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
  RESULT_VARIABLE rc)

if(NOT rc EQUAL 0)
  message(FATAL_ERROR
    "check-legacy-loop-marker: 示例退出码 ${rc}（期望 0）\n--- stdout ---\n${out}\n--- stderr ---\n${err}")
endif()

# 判据 1：汇总行（3 轮迭代真的跑完）
if(NOT out MATCHES "Steps executed: 3")
  message(FATAL_ERROR
    "check-legacy-loop-marker: 输出缺 'Steps executed: 3'\n--- stdout ---\n${out}")
endif()

# 判据 2：迁移期 fallback 固定标记
if(NOT out MATCHES "EXTERNAL_DRIVEN_LOOP")
  message(FATAL_ERROR
    "check-legacy-loop-marker: 输出缺固定标记 'EXTERNAL_DRIVEN_LOOP'（ADR-0090 §五 V7）\n--- stdout ---\n${out}")
endif()

message(STATUS "check-legacy-loop-marker: OK (exit 0 / 'Steps executed: 3' / 'EXTERNAL_DRIVEN_LOOP')")
