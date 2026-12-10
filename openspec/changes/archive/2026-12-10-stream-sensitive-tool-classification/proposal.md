# Proposal — 工具「输出敏感性」的可机判来源

> 来源：[`.rddf/improvements/adr-0072-d1-stream-sensitive-tool-optout.md`](../../../.rddf/improvements/adr-0072-d1-stream-sensitive-tool-optout.md)
> 的 **A 部分**（作者 2026-12-10：批准 amendment 并裁定「H 另立提案」，随后指定路线 B→C→A）。
> 父决策：[ADR-0072 v1.1 amendment](../../../docs/adr/adr-0072-amendment-d1-scope.md)（✅ Approved 2026-12-10）§D4。

## Why

**问题**：流式通道**当前零 redaction**（amendment D4，已签批），且已流出不可撤回。
缓解手段有两个方向 —— ①脱敏闸口（`adr-0072-d1-stream-redaction`）、②敏感工具默认关流式（H）。
**两者都卡在同一件事上：没有任何「工具输出是否可能含秘密」的概念。**

现状取证（2026-12-10 实测）：

⚠️ **两个「能产流」的面必须分开**（第一版 proposal 混为一谈，评审否决后订正）：

| 事实 | 证据 |
|---|---|
| **真流式生产者**（contextual handler）只有 **1 个** | `register_tool_function_contextual` 的生产注册点仅 `pdk/shell_tools/src/pdk_entry.cpp:64`（`shell/exec`）；其余是定义 / 转发 / 接口 |
| **V1 切片回放**让**任意**工具都能产出 chunk | `src/modules/executor/node_executor.cpp:256-305`：`stream:true` + sink 非空 ⇒ 工具不产增量时把结果切片 push；生效 spec `openspec/specs/adr-0072-stream-runtime` 明文；既有测试 `tests/test_stream_runtime.cpp:330-349` 实证 |
| `shell/exec` 的输出**完全不可控** | 可执行任意命令 ⇒ `env` / `cat .env` / `cat ~/.ssh/id_rsa` 都会原样进 chunk |
| 现有注解里**没有**「输出敏感性」维度 | `ToolMetadata` 有 `read_only` / `destructive` / `idempotent` / `open_world`（#43）—— 前三个描述**副作用**，`open_world` 描述**交互范围**，都不等于「输出可能含秘密」 |
| 反例：只读工具最可能读秘密 | `shell/env`（`read_only=true`）输出即环境变量；`fs/read`（`ReadOnly`）**今天就能经 V1 回放把文件内容写出** |

⇒ 没有这个来源，闸口无法判断「哪些工具必须过闸」，H 也无法判断「哪些工具该默认关流式」。

## What Changes

1. **`ToolMetadata` 新增「输出敏感性」**（末尾追加，`std::optional<bool>`，未声明 ⇒ 既有行为不变）：
   显式表态「本工具的输出**可能**包含秘密（凭据 / 令牌 / 私钥 / 个人数据）」或「已确认不敏感」。
2. **一个可机判的判定函数**（唯一判定入口）：显式表态优先（true/false 双向）；**未表态 ⇒ 按敏感处理**
   （fail-safe）。不按 `category` / 现有注解推断 —— 那会把 `fs/read` / `shell/env` 这类
   「只读但输出即秘密」的工具静默判成非敏感（见 design D2）。
3. **给已有证据表明输出性质的工具表态**：`shell/exec`（真流式生产者 + 输出不可控）⇒ `true`；
   `shell/env`（read_only 但输出即环境变量）⇒ `true`；`shell/which`（输出只是路径）⇒ `false`。
4. **导出为可查询能力**（供闸口与默认策略共用），并配**守卫**：新增 **contextual 生产者**若未表态
   MUST 被机判点出（否则新工具会静默落进默认侧而没人知道）。

## Out of Scope

- **脱敏闸口本体**（4 个外发面的替换逻辑、单块内可判定契约、fail-closed）→ `adr-0072-d1-stream-redaction`。
- **默认方向裁决**（敏感工具默认关流式 / 允许但强制过闸 / 维持现状 + 审计标注）→ H 提案的 B 部分；
  本 change **只提供判定依据，不改任何运行时默认**（`stream:true` 的行为逐字节不变）。
- **按路径 / 内容判定敏感性**（如「读 `.env` 才算敏感」）→ 属闸口面（路径判据已有 `PathPolicy`，
  内容判据需要新的解析器）；本 change 只做**工具级**声明。
- **MCP 工具的敏感性来源**：MCP 注解（`readOnlyHint` / `destructiveHint` / `openWorldHint`）已映射到
  `ToolMetadata`，本 change **只**按同一兜底规则推导，不新增 MCP 协议字段。

## Acceptance

- [ ] **AC-1** `ToolMetadata` 新增字段（末尾、`std::optional<bool>`、默认未声明）；既有 11+ 个工具注册点
      **零修改**仍编译通过，且 `.read_only` / `.destructive` 等既有注解语义不变。
- [ ] **AC-2** 判定函数是**唯一入口**：给定 `ToolMetadata` 返回「是否敏感 + 判定依据」（依据用于审计，
      不许只返回 bool —— 否则「为什么它被判敏感」不可追溯）。
- [ ] **AC-3** fail-safe 逐格被测试钉住：显式 `true` ⇒ 敏感；显式 `false` ⇒ **非**敏感（唯一放行通道，
      且对 `Execute` 类也有效）；**未声明 ⇒ 敏感（任何 category 都一样）**；没有任何「按注解推断放行」的分支。
- [ ] **AC-4** 三个真实工具有明确表态且被测试按**真实插件元数据**断言：
      `shell/exec` ⇒ 敏感（真流式生产者 + 输出不可控）；`shell/env` ⇒ 敏感（`read_only` 但输出即环境变量）；
      `shell/which` ⇒ **非**敏感（显式 false，输出只是路径）—— 后者同时证明放行通道真实可用。
- [ ] **AC-5** 守卫：新增「**contextual 生产者**但未表态敏感性」的工具 MUST 被机判点出
      （静态脚本 + 括号配对定位 metadata 块；**不得**只靠人工 review，也**不得**只看全文有无该词）。
      ⚠️ 覆盖边界：**V1 切片回放**路径不在本守卫范围（那条外发面归 `adr-0072-d1-stream-redaction`）。
- [ ] **AC-6** **零行为变更**：本 change 不改任何运行时默认 —— `stream: true` 的既有行为、
      既有流式测试（`test_tool_stream_update` 等）全部逐字节不变并通过。
- [ ] **AC-7** PDK 契约面：`execution_policy.h` 属 `PDK_CONTRACT_DEPS` ⇒ `scripts/sync-pdk.sh` 预检通过。
      ⚠️ 「非 BREAKING」的**准确范围**是**源码级**（既有注册点零修改可编译 + in-tree 插件重编一致）；
      **不**主张「任意部署期 stale `.so` 可混跑」—— `ToolMetadata` 按值跨 DSO 传递，追加字段改 `sizeof`，
      而 `abi_version` 拦不住用旧头编译的插件（design D8 详述；这是既有 11 次追加沿用的模式）。
