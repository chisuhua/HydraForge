// src/core/types/tool_denial.h
// 兼容垫片（ADR-0097 D3 / E3）：拒绝原因枚举 + 单点映射的**唯一真源**已落在
// `core/types/tool_result.h`（header-only，随 tool_result 发布面同步）——
// 这样 DSL（NodeExecutor）路径与公开头 `ToolCallExecutor` 路径共用同一定义，
// 不产生重复枚举 / ODR 问题。保留本头仅为内部 include 稳定性。
#pragma once

#include "core/types/tool_result.h"  // DenialReason / denial_reason_to_string / map_denial_to_error_code
