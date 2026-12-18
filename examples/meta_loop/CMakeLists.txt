# examples/meta_loop/CMakeLists.txt
# 功能描述：meta_loop 示例 — generate_subgraph 元循环演示 (MockLLMProvider 模式)
# 设计依据：docs/architecture/meta-loop-architecture-2026-12.md
#          openspec/changes/generate-subgraph-min-support/（Phase 4）
# 作者：build agent (general 模式)
# 最后修改日期：2026-12-18

add_executable(meta_loop meta_loop.cpp)

target_link_libraries(meta_loop
    agenticdsl_includes
    agenticdsl_core
)
