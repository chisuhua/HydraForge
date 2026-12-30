# loop-default-path-convergence · 判别力实验记录（EXP-1..EXP-4b）

**日期**: 2026-12-31（实测；命令与输出摘要均来自实际执行）
**change**: `loop-default-path-convergence`（ADR-0095 v1.1 amendment T1）
**基线**: `kExpectedDefaultTurnLoop = false` 且测试全绿（3 cases / 509 assertions）
**执行位置**: worktree `/workspace/main/HydraForge/.rddf/wt/loop-default-path-convergence`（分支 `openspec/loop-default-path-convergence`）

> 方法论：每个实验**只临时改一处** → 重新构建 `test_pdk_chat_session_route_matrix` → 跑测试 → 记录
> 失败格数（按 `cell_id` 去重计数）与 `cell_id` 列表 → 从备份恢复该文件 → 复跑基线全绿（509 assertions）。
> 恢复后工作树对这些文件无残余（见 §恢复核对）。
> 本节为**最终测试版本**（含加固断言：每组边界 18 格断言 / `unclassified == 0` / FNP 分类补 `error_message` 含 `enable_turn_loop`）上的复跑记录。

## 汇总

| 实验 | 临时改动（仅此一处） | 命令 | 失败格数 | 期望 | 相符 |
|---|---|---|---|---|---|
| **EXP-1** | tests/test_pdk_chat_session_route_matrix.cpp: `kExpectedDefaultTurnLoop` 由 `false` 改 `true`（仅此一处） | `./build-test/tests/test_pdk_chat_session_route_matrix "[route-matrix]~[default-contract]~[v3]"` | **54** | 54（S1/S2/S3 各 18；S4–S7 0） | ✅ |
| **EXP-2** | include/agenticdsl/pdk/chat_session.h:174 `bool enable_turn_loop = false;` → `= true;`（仅此一处） | `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"` | **36** | 36（S1+S2 各 18；S3–S7 0） | ✅ |
| **EXP-3** | pdk/chat_session/src/chat_session.cpp:167 `a.value("enable_turn_loop", false)` → `true`（仅此一处） | `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"` | **18** | 18（仅 S3） | ✅ |
| **EXP-4a** | pdk/chat_session/src/chat_session.cpp:886 `const bool harness_requested = impl_->agent_cfg.enable_turn_loop;` → `= true;`（仅此一处） | `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"` | **90** | 90（S1/S2/S3/S6/S7；S4/S5 0） | ✅ |
| **EXP-4b** | pdk/chat_session/src/chat_session.cpp:1043 `loop_args["mock_fallback"] = (provider == "mock") ? "true" : "false";` → `= "true";`（仅此一处） | `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"` | **45** | 45（5 形态 × 3 provider × 3 能力位 × 非 mock） | ✅ |

> 除格失败外，`~[v3]` 过滤同时跑 DefaultContract 时：EXP-2 另 +2 条断言失败（S1、S2），EXP-3 另 +1（S3），EXP-4b 另 +1（`unclassified == 0` 计数断言）；EXP-4a 的 DefaultContract 仍绿。
> 表中「失败格数」= `cell_id` 去重计数（判据面），与断言总数分列。

## 恢复核对

```
$ cp ...（三文件从备份恢复）
$ grep -c "EXP-" pdk/chat_session/src/chat_session.cpp tests/test_pdk_chat_session_route_matrix.cpp include/agenticdsl/pdk/chat_session.h
0 / 0 / 0
$ nice -n 10 cmake --build build-test --target test_pdk_chat_session_route_matrix -j"$(build-budget.sh)" && ./build-test/tests/test_pdk_chat_session_route_matrix
===============================================================================
All tests passed (509 assertions in 3 test cases)
```

## EXP-1

**临时改动**: tests/test_pdk_chat_session_route_matrix.cpp: `kExpectedDefaultTurnLoop` 由 `false` 改 `true`（仅此一处）

**命令**: `./build-test/tests/test_pdk_chat_session_route_matrix "[route-matrix]~[default-contract]~[v3]"`

**实测**: 失败格 = **54**（分布：S1/S2/S3 各 18）；期望 = 54（S1/S2/S3 各 18；S4–S7 0）

**复现断言摘要（原输出尾部）**:

```
===============================================================================
test cases:   1 |   0 passed |  1 failed
assertions: 496 | 442 passed | 54 failed

```

**`cell_id` 列表（{len(ids)} 个，去重）**:

```
S1/L1/CapFalse/mock
S1/L1/CapFalse/real
S1/L1/CapMissing/mock
S1/L1/CapMissing/real
S1/L1/CapTrue/mock
S1/L1/CapTrue/real
S1/L3/CapFalse/mock
S1/L3/CapFalse/real
S1/L3/CapMissing/mock
S1/L3/CapMissing/real
S1/L3/CapTrue/mock
S1/L3/CapTrue/real
S1/NoProvider/CapFalse/mock
S1/NoProvider/CapFalse/real
S1/NoProvider/CapMissing/mock
S1/NoProvider/CapMissing/real
S1/NoProvider/CapTrue/mock
S1/NoProvider/CapTrue/real
S2/L1/CapFalse/mock
S2/L1/CapFalse/real
S2/L1/CapMissing/mock
S2/L1/CapMissing/real
S2/L1/CapTrue/mock
S2/L1/CapTrue/real
S2/L3/CapFalse/mock
S2/L3/CapFalse/real
S2/L3/CapMissing/mock
S2/L3/CapMissing/real
S2/L3/CapTrue/mock
S2/L3/CapTrue/real
S2/NoProvider/CapFalse/mock
S2/NoProvider/CapFalse/real
S2/NoProvider/CapMissing/mock
S2/NoProvider/CapMissing/real
S2/NoProvider/CapTrue/mock
S2/NoProvider/CapTrue/real
S3/L1/CapFalse/mock
S3/L1/CapFalse/real
S3/L1/CapMissing/mock
S3/L1/CapMissing/real
S3/L1/CapTrue/mock
S3/L1/CapTrue/real
S3/L3/CapFalse/mock
S3/L3/CapFalse/real
S3/L3/CapMissing/mock
S3/L3/CapMissing/real
S3/L3/CapTrue/mock
S3/L3/CapTrue/real
S3/NoProvider/CapFalse/mock
S3/NoProvider/CapFalse/real
S3/NoProvider/CapMissing/mock
S3/NoProvider/CapMissing/real
S3/NoProvider/CapTrue/mock
S3/NoProvider/CapTrue/real
```

## EXP-2

**临时改动**: include/agenticdsl/pdk/chat_session.h:174 `bool enable_turn_loop = false;` → `= true;`（仅此一处）

**命令**: `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"`

**实测**: 失败格 = **36**（分布：S1+S2 各 18）；期望 = 36（S1+S2 各 18；S3–S7 0）

**复现断言摘要（原输出尾部）**:

```
===============================================================================
test cases:   2 |   0 passed |  2 failed
assertions: 463 | 425 passed | 38 failed

```

**`cell_id` 列表（{len(ids)} 个，去重）**:

```
S1/L1/CapFalse/mock
S1/L1/CapFalse/real
S1/L1/CapMissing/mock
S1/L1/CapMissing/real
S1/L1/CapTrue/mock
S1/L1/CapTrue/real
S1/L3/CapFalse/mock
S1/L3/CapFalse/real
S1/L3/CapMissing/mock
S1/L3/CapMissing/real
S1/L3/CapTrue/mock
S1/L3/CapTrue/real
S1/NoProvider/CapFalse/mock
S1/NoProvider/CapFalse/real
S1/NoProvider/CapMissing/mock
S1/NoProvider/CapMissing/real
S1/NoProvider/CapTrue/mock
S1/NoProvider/CapTrue/real
S2/L1/CapFalse/mock
S2/L1/CapFalse/real
S2/L1/CapMissing/mock
S2/L1/CapMissing/real
S2/L1/CapTrue/mock
S2/L1/CapTrue/real
S2/L3/CapFalse/mock
S2/L3/CapFalse/real
S2/L3/CapMissing/mock
S2/L3/CapMissing/real
S2/L3/CapTrue/mock
S2/L3/CapTrue/real
S2/NoProvider/CapFalse/mock
S2/NoProvider/CapFalse/real
S2/NoProvider/CapMissing/mock
S2/NoProvider/CapMissing/real
S2/NoProvider/CapTrue/mock
S2/NoProvider/CapTrue/real
```

## EXP-3

**临时改动**: pdk/chat_session/src/chat_session.cpp:167 `a.value("enable_turn_loop", false)` → `true`（仅此一处）

**命令**: `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"`

**实测**: 失败格 = **18**（分布：仅 S3）；期望 = 18（仅 S3）

**复现断言摘要（原输出尾部）**:

```
===============================================================================
test cases:   2 |   0 passed |  2 failed
assertions: 481 | 462 passed | 19 failed

```

**`cell_id` 列表（{len(ids)} 个，去重）**:

```
S3/L1/CapFalse/mock
S3/L1/CapFalse/real
S3/L1/CapMissing/mock
S3/L1/CapMissing/real
S3/L1/CapTrue/mock
S3/L1/CapTrue/real
S3/L3/CapFalse/mock
S3/L3/CapFalse/real
S3/L3/CapMissing/mock
S3/L3/CapMissing/real
S3/L3/CapTrue/mock
S3/L3/CapTrue/real
S3/NoProvider/CapFalse/mock
S3/NoProvider/CapFalse/real
S3/NoProvider/CapMissing/mock
S3/NoProvider/CapMissing/real
S3/NoProvider/CapTrue/mock
S3/NoProvider/CapTrue/real
```

## EXP-4a

**临时改动**: pdk/chat_session/src/chat_session.cpp:886 `const bool harness_requested = impl_->agent_cfg.enable_turn_loop;` → `= true;`（仅此一处）

**命令**: `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"`

**实测**: 失败格 = **90**（分布：S1/S2/S3/S6/S7 各 18）；期望 = 90（S1/S2/S3/S6/S7；S4/S5 0）

**复现断言摘要（原输出尾部）**:

```
===============================================================================
test cases:   2 |   1 passed |  1 failed
assertions: 409 | 319 passed | 90 failed

```

**`cell_id` 列表（{len(ids)} 个，去重）**:

```
S1/L1/CapFalse/mock
S1/L1/CapFalse/real
S1/L1/CapMissing/mock
S1/L1/CapMissing/real
S1/L1/CapTrue/mock
S1/L1/CapTrue/real
S1/L3/CapFalse/mock
S1/L3/CapFalse/real
S1/L3/CapMissing/mock
S1/L3/CapMissing/real
S1/L3/CapTrue/mock
S1/L3/CapTrue/real
S1/NoProvider/CapFalse/mock
S1/NoProvider/CapFalse/real
S1/NoProvider/CapMissing/mock
S1/NoProvider/CapMissing/real
S1/NoProvider/CapTrue/mock
S1/NoProvider/CapTrue/real
S2/L1/CapFalse/mock
S2/L1/CapFalse/real
S2/L1/CapMissing/mock
S2/L1/CapMissing/real
S2/L1/CapTrue/mock
S2/L1/CapTrue/real
S2/L3/CapFalse/mock
S2/L3/CapFalse/real
S2/L3/CapMissing/mock
S2/L3/CapMissing/real
S2/L3/CapTrue/mock
S2/L3/CapTrue/real
S2/NoProvider/CapFalse/mock
S2/NoProvider/CapFalse/real
S2/NoProvider/CapMissing/mock
S2/NoProvider/CapMissing/real
S2/NoProvider/CapTrue/mock
S2/NoProvider/CapTrue/real
S3/L1/CapFalse/mock
S3/L1/CapFalse/real
S3/L1/CapMissing/mock
S3/L1/CapMissing/real
S3/L1/CapTrue/mock
S3/L1/CapTrue/real
S3/L3/CapFalse/mock
S3/L3/CapFalse/real
S3/L3/CapMissing/mock
S3/L3/CapMissing/real
S3/L3/CapTrue/mock
S3/L3/CapTrue/real
S3/NoProvider/CapFalse/mock
S3/NoProvider/CapFalse/real
S3/NoProvider/CapMissing/mock
S3/NoProvider/CapMissing/real
S3/NoProvider/CapTrue/mock
S3/NoProvider/CapTrue/real
S6/L1/CapFalse/mock
S6/L1/CapFalse/real
S6/L1/CapMissing/mock
S6/L1/CapMissing/real
S6/L1/CapTrue/mock
S6/L1/CapTrue/real
S6/L3/CapFalse/mock
S6/L3/CapFalse/real
S6/L3/CapMissing/mock
S6/L3/CapMissing/real
S6/L3/CapTrue/mock
S6/L3/CapTrue/real
S6/NoProvider/CapFalse/mock
S6/NoProvider/CapFalse/real
S6/NoProvider/CapMissing/mock
S6/NoProvider/CapMissing/real
S6/NoProvider/CapTrue/mock
S6/NoProvider/CapTrue/real
S7/L1/CapFalse/mock
S7/L1/CapFalse/real
S7/L1/CapMissing/mock
S7/L1/CapMissing/real
S7/L1/CapTrue/mock
S7/L1/CapTrue/real
S7/L3/CapFalse/mock
S7/L3/CapFalse/real
S7/L3/CapMissing/mock
S7/L3/CapMissing/real
S7/L3/CapTrue/mock
S7/L3/CapTrue/real
S7/NoProvider/CapFalse/mock
S7/NoProvider/CapFalse/real
S7/NoProvider/CapMissing/mock
S7/NoProvider/CapMissing/real
S7/NoProvider/CapTrue/mock
S7/NoProvider/CapTrue/real
```

## EXP-4b

**临时改动**: pdk/chat_session/src/chat_session.cpp:1043 `loop_args["mock_fallback"] = (provider == "mock") ? "true" : "false";` → `= "true";`（仅此一处）

**命令**: `./build-test/tests/test_pdk_chat_session_route_matrix "~[v3]"`

**实测**: 失败格 = **45**（分布：S1/S2/S3/S6/S7 各 9）；期望 = 45（5 形态 × 3 provider × 3 能力位 × 非 mock）

**复现断言摘要（原输出尾部）**:

```
===============================================================================
test cases:   2 |   1 passed |  1 failed
assertions: 409 | 318 passed | 91 failed

```

**`cell_id` 列表（{len(ids)} 个，去重）**:

```
S1/L1/CapFalse/real
S1/L1/CapMissing/real
S1/L1/CapTrue/real
S1/L3/CapFalse/real
S1/L3/CapMissing/real
S1/L3/CapTrue/real
S1/NoProvider/CapFalse/real
S1/NoProvider/CapMissing/real
S1/NoProvider/CapTrue/real
S2/L1/CapFalse/real
S2/L1/CapMissing/real
S2/L1/CapTrue/real
S2/L3/CapFalse/real
S2/L3/CapMissing/real
S2/L3/CapTrue/real
S2/NoProvider/CapFalse/real
S2/NoProvider/CapMissing/real
S2/NoProvider/CapTrue/real
S3/L1/CapFalse/real
S3/L1/CapMissing/real
S3/L1/CapTrue/real
S3/L3/CapFalse/real
S3/L3/CapMissing/real
S3/L3/CapTrue/real
S3/NoProvider/CapFalse/real
S3/NoProvider/CapMissing/real
S3/NoProvider/CapTrue/real
S6/L1/CapFalse/real
S6/L1/CapMissing/real
S6/L1/CapTrue/real
S6/L3/CapFalse/real
S6/L3/CapMissing/real
S6/L3/CapTrue/real
S6/NoProvider/CapFalse/real
S6/NoProvider/CapMissing/real
S6/NoProvider/CapTrue/real
S7/L1/CapFalse/real
S7/L1/CapMissing/real
S7/L1/CapTrue/real
S7/L3/CapFalse/real
S7/L3/CapMissing/real
S7/L3/CapTrue/real
S7/NoProvider/CapFalse/real
S7/NoProvider/CapMissing/real
S7/NoProvider/CapTrue/real
```
