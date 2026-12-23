add_library(agenticdsl_modules_budget STATIC
    budget_controller.cpp
    factory.cpp
)
target_include_directories(agenticdsl_modules_budget PUBLIC include)
target_link_libraries(agenticdsl_modules_budget PUBLIC agenticdsl_common agenticdsl_runtime) # 链接 common+runtime (ADR-0096 D4: run ledger projection)
# ... 其他依赖 ...
