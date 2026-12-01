# pdk/chat_session/CMakeLists.txt
# ChatSession + CancellationRegistry PDK lift (chat-session-pdk-lift Change 1)
# 关联: docs/superpowers/specs/2026-09-11-chat-session-pdk-lift-design.md §4

# 2026-09-14 实施偏差: plan 原设计 OBJECT 库 (pdk_chat_session_obj)。
# 实测 OBJECT→OBJECT 链接不传递对象文件到最终消费者
# (undefined reference to hydraforge::pdk::CancellationRegistry::*)。
# 改为 STATIC 库: target_link_libraries 传递语义可靠, 与 agenticdsl_common 同模式。
add_library(pdk_chat_session STATIC
    src/cancellation_registry.cpp
    src/cancellation_globals.cpp
    src/chat_session.cpp
    src/agent_harness.cpp            # ADR-0090: harness turn 体 (L4 内部结构)
    src/request_assembly.cpp         # Phase 2.1: 请求组装 (#7/#8/#9/#10 system 分段 + AGENTS.md)
)

target_include_directories(pdk_chat_session PUBLIC
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
    # pdk-chat-session-shim-cleanup: cancellation_globals.h now in PDK include/
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(pdk_chat_session PUBLIC
    agenticdsl_common
)

target_compile_features(pdk_chat_session PUBLIC cxx_std_23)

# 被 PDK .so / 宿主二进制链接, 需 PIC
set_target_properties(pdk_chat_session PROPERTIES POSITION_INDEPENDENT_CODE ON)
