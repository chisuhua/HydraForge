# docs-code-alignment

**Capability**: `docs-code-alignment`
**关联审计**: 2026-06-09 全项目文档/代码对齐性审计
**关联代码**: `src/common/llm/llm_config.h` (单一真理源)
**首次引入**: [docs-code-alignment-fixes](../../changes/archive/2026-06-09-docs-code-alignment-fixes/) 变更

## Purpose

为项目建立"文档/代码对齐审计 + 修复"的标准工作流,通过 OpenSpec change 进行可追踪的
任务管理。本 spec 定义该工作流的契约:任何后续审计修复须复用同一 change 命名
约定与 artifact 结构。

## Requirements

### Requirement: max-tokens-default-consistency

`LLMConfig::max_tokens` 默认值 MUST 与 `src/common/llm/llm_config.h` 一致(2048)。

#### Scenario: 文档中提及 `max_tokens` 默认值

- **WHEN** 任何文档(散文式 `docs/**/*.md` 或 `AGENTS.md`)声明 `max_tokens` 默认值
- **THEN** 必须与 `src/common/llm/llm_config.h:49` 一致
- **AND** 注释必须包含 "Track 0.1 M1.3" 引用,避免后续误改

### Requirement: registry-default-sentinel-from-config

`registry.cpp` 默认值 sentinel MUST 从 `LLMConfig{}` 默认值读取,不得硬编码 512。

#### Scenario: 用户显式传入与新默认值不同的值

- **WHEN** 用户在 DSL 节点中写 `llm_params: { max_tokens: 100 }`
- **THEN** `merged_params.max_tokens` 必须为 100
- **AND** 不被 `default_params` 中的 2048 覆盖

#### Scenario: 用户省略 `max_tokens` 字段

- **WHEN** 用户在 DSL 节点中省略 `llm_params.max_tokens`
- **THEN** `merged_params.max_tokens` 必须保留 `default_params.max_tokens` 的值

### Requirement: adr-status-accuracy

ADR 状态标签 MUST 从代码 grep 结果派生,不得与代码实际实施情况矛盾。状态表 MUST 反映代码 grep 的真实结果。

#### Scenario: ADR 标记 ✅ 已批准

- **WHEN** ADR 文档主张某个组件已实施
- **THEN** 代码中必须存在该组件的核心类型/类(grep 命中)
- **AND** 必须至少有 1 个使用点(callers_of 关系)

#### Scenario: ADR 实际未实施

- **WHEN** ADR 文档主张实施但代码 0 命中
- **THEN** `docs/README.md` 必须从 ✅ 降级为 ❌ 未实施
- **AND** 必须在 commit message 或 proposal 中说明降级理由

### Requirement: agents-md-module-list-accuracy

根 `AGENTS.md` 模块清单 MUST 与 `src/modules/` 下 `CMakeLists.txt` 子目录数一致。

#### Scenario: 新增模块

- **WHEN** 在 `src/modules/<name>/` 下新建 `CMakeLists.txt`
- **THEN** 根 `AGENTS.md` "STRUCUTRE" 段必须同步添加该模块
- **AND** 在根 `CMakeLists.txt` 添加 `add_subdirectory` 调用

#### Scenario: 移除模块

- **WHEN** 在 `src/modules/<name>/` 下删除 `CMakeLists.txt`
- **THEN** 根 `AGENTS.md` "STRUCUTRE" 段必须同步移除
- **AND** 在根 `CMakeLists.txt` 移除 `add_subdirectory` 调用

### Requirement: lib-stdlib-directory-accuracy

`lib/` 标准库子目录清单 MUST 与 `lib/` 实际存在的子目录一致。

#### Scenario: 新增 `lib/<category>/` 子目录

- **WHEN** 在 `lib/<category>/` 下新增 .md 文件
- **THEN** 根 `AGENTS.md` "STRUCUTRE" 段必须在 `lib/` 行下添加该子目录
- **AND** `docs/adr/agenticdsl/README.md` (如相关)必须同步添加分类说明
