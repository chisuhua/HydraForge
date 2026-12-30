# loop-default-path-convergence Specification

## Purpose
TBD - created by archiving change loop-default-path-convergence. Update Purpose after archive.

## Requirements

### Requirement: `enable_turn_loop` 缺省/显式取值 × provider（缺失/L1/L3）× 能力位（缺失/true/false）× mock/real 的路由结果

观测到的路由**必须**落入 4 态之一（`kLegacy` / `kFailFastNoProvider` / `kFailFastCapabilityUnknown` / `kHarnessRun`），且与有效开关值的真值表逐格相等；**不得**只判二态“走 harness 还是 legacy”（`provider=缺失` 与 `能力位缺失` 在两态下均不可判）

#### Scenario: 任一组合

- **WHEN** 126 格路由矩阵用例运行后
- **THEN** 每格归入且仅归入 4 态之一（未归类计数 == 0），且与有效开关值的真值表逐格相等

### Requirement: 缺省格期望

驱动缺省路由的常量**必须**是测试内字面量 `constexpr bool kExpectedDefaultTurnLoop`（阶段 B 前 `false`），**严禁**由 `AgentConfig{}` 或 `ChatConfig::from_json` 结果初始化（否则期望与实参同源退化为恒真式）；并须有独立 DefaultContract 用例对拍生产三处缺省来源（`chat_session.h:174` / `chat_session.cpp:148,157` 绕过 `:167` / `chat_session.cpp:167`）

#### Scenario: 缺省格的期望值判定

- **WHEN** DefaultContract 用例运行时
- **THEN** 常量与三处生产缺省源四处相等（常量为字面量）

### Requirement: 有效开关为 `false` 的 `chat()`

每次调用**必须**产生可断言的弃用信号且 legacy 路径仍可用；信号判据**按有效值是否为 `false`**（不按「调用方是否显式传了 false」，因 D1 `bool` 不区分未设置与显式 false）；有效值为 `true` 时**不得**发该信号

#### Scenario: 有效开关为 `false` 的 `chat()` 调用

- **WHEN** `chat()` 返回并 drain 后
- **THEN** 总线出现弃用信号 1 次且不改 `success`/`error_message`/`error_code`/路由；有效值为 `true` 时 0 次

### Requirement: 阶段 B 翻转

**必须**在**同一 commit** 翻转三处（`chat_session.h:174` + `chat_session.cpp:167` + 测试常量 `kExpectedDefaultTurnLoop`）并回填 V6/V7 证据后才勾 ADR-0095 V1 `[x]`；**不得**在 Gate 3 放行前翻转任一生产默认值

#### Scenario: 默认值翻转动作

- **WHEN** T2 切片提交时
- **THEN** 三处同 commit 一致翻转且 V1 才 `[x]`；T1 的 diff 不含这些默认值
