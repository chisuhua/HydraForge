# examples/turn_loop/CMakeLists.txt
# 功能描述：turn_loop 示例 — harness turn loop + loop/meta_loop 组合（mock S1–S10 / --real-llm）
# 设计依据：docs/architecture/turn-loop-example-2026-12.md（D1–D5 / AC-1..AC-14）
#          openspec/changes/turn-loop-example/
# 作者：builder（rdd-builder P2）
# 最后修改日期：2026-12-20

add_executable(turn_loop turn_loop.cpp)

target_link_libraries(turn_loop PRIVATE
    agenticdsl_includes
    agenticdsl_core
    pdk_chat_session
    hydraforge_pdk
    Threads::Threads
)

target_include_directories(turn_loop PRIVATE
    ${PROJECT_SOURCE_DIR}/external/nlohmann_json/single_include
    ${PROJECT_SOURCE_DIR}/pdk/chat_session/src
)

target_compile_definitions(turn_loop PRIVATE
    LOOP_AGENT_SO_PATH="${PROJECT_BINARY_DIR}/pdk/loop_agent/libLoopAgent.so"
    TURN_LOOP_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)

# 使 dlopen 的 .so 插件能解析宿主二进制中的 agenticdsl_core 符号
target_link_options(turn_loop PRIVATE -Wl,--export-dynamic)

# libLoopAgent.so 由 pdk/loop_agent 构建（add_subdirectory(pdk) 先于 examples）
add_dependencies(turn_loop LoopAgent)
