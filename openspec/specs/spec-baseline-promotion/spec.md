# spec-baseline-promotion Specification

## Purpose
TBD - created by archiving change 2026-12-09-spec-baseline-promotion. Update Purpose after archive.

## Requirements

### Requirement: 归档 change 的 spec delta MUST 提升为生效 spec

`openspec/changes/archive/<change>/specs/<capability>/spec.md` 存在时，
`openspec/specs/<capability>/spec.md` MUST 存在，且 MUST 是**生效态**而非 delta 原样：

- MUST 含 `## Purpose` 与 `## Requirements` 两个顶层节
- MUST NOT 含 `## ADDED Requirements` / `## MODIFIED Requirements` /
  `## REMOVED Requirements` / `## RENAMED Requirements` 等 delta 专属节
- MUST 被 git 跟踪（原文「生效 spec」若只存在于工作区，不可作为评审论据）

**理由**：delta 是「变更描述」，生效态是「当前权威契约」；两者结构不同（见 design D1 的结构对照）。
把 delta 当生效态引用，等于用「改了什么」冒充「现在是什么」。

#### Scenario: 新 ship 的能力有生效 spec

- GIVEN 一个 change 已 ship 且归档，其 delta 声明了 `## ADDED Requirements`
- WHEN 在 `openspec/specs/` 下查该 capability
- THEN MUST 存在 `<capability>/spec.md`
- AND 其顶层节 MUST 是 `## Purpose` + `## Requirements`
- AND `git ls-files openspec/specs | grep -c <capability>` MUST ≥ 1

#### Scenario: delta 被手抄进 specs 时判为不合法

- GIVEN 有人把归档 delta 直接复制为 `openspec/specs/<capability>/spec.md`
- WHEN 校验该文件
- THEN 因含 `## ADDED Requirements` 而 MUST 判定为**不合法**
- AND 处置 MUST 是改走 `openspec archive` 重新合并，MUST NOT 手工改写该文件让它「看起来合法」

### Requirement: 提升动作 MUST 由 `openspec archive` 执行

归档动作 MUST 使用 `openspec archive`（它会更新 main specs），MUST NOT 用手工 `git mv` 替代。

**豁免**：`--skip-specs` 仅允许用于**无 spec delta** 的 change（基础设施 / 纯文档）。
若 change 带 spec delta 却用了 `--skip-specs`，MUST 在 proposal 里写明「该能力无生效 spec」并说明理由。

#### Scenario: 归档时自动产出生效 spec

- GIVEN 一个带 spec delta 的 change 已通过 `openspec validate --strict`
- WHEN 执行 `openspec archive <change> --yes`
- THEN `openspec/specs/<capability>/spec.md` MUST 被创建或更新
- AND 该改动 MUST 与归档在**同一个 commit** 里（不得漂到后续 commit）

#### Scenario: 带 delta 却用 `--skip-specs` 时必须有书面理由

- GIVEN 一个 change 带 spec delta
- WHEN 归档时使用 `--skip-specs`
- THEN proposal MUST 含「该能力无生效 spec」+ 理由
- AND 否则该归档 MUST 判定为不合规

### Requirement: 引用 spec 作论据前 MUST 先验证基线存在

任何评审论据（ADR / change / critic 报告）若声称「spec 已规定 X」，
MUST 先执行 `git ls-files openspec/specs | grep -c <capability>` 并确认 **≥ 1**。

- 结果为 0 ⇒ 该能力 MUST 被视为「无生效 spec」
- 对无生效 spec 的能力，新 change MUST 只能写 `## ADDED Requirements`
  ⇒ MUST NOT 写 `## MODIFIED Requirements`（基线不存在时 MODIFIED 的语义无从定义）

#### Scenario: 无基线时写 MODIFIED 被拒

- GIVEN capability `X` 在 `git ls-files openspec/specs` 的命中数为 0
- WHEN 新 change 对 `X` 写 `## MODIFIED Requirements`
- THEN 该 change MUST 被判定为不合规（基线缺失）
- AND 处置 MUST 是改写为 `## ADDED Requirements` 或先回填 `X` 的生效 spec

#### Scenario: 论据引用了不存在的 spec

- GIVEN 某评审报告声称「`X` 的 spec 已锁死某行为」
- WHEN 复核者跑 `git ls-files openspec/specs | grep -c X` 得到 0
- THEN 该论据 MUST 被标为**伪前提**并从结论中剔除（不得继续作为判据）

### Requirement: 历史缺口 MUST 显式登记，不得一刀切报红

未回填的历史 capability MUST 进显式豁免清单（`tools/spec_baseline_allowlist.txt`），
每条 MUST 含 `<capability> <归档 change> <原因>`。

守卫 MUST 每次输出固定打印「豁免 N 项 / 未豁免缺口 M 项」，使豁免规模**可见**。

**理由**：一刀切要求 281 个历史 delta 全部回填会让守卫首次运行即 281 条红
⇒ 守卫会被禁用（本仓已有长期带噪声的守卫先例）。守卫的价值是**阻止新增漂移**。

#### Scenario: 新增 capability 未提升时报错

- GIVEN capability `Y` 不在豁免清单里
- WHEN 守卫检查发现 `openspec/specs/Y/` 不存在
- THEN 守卫 MUST exit 非零并点名 `Y`
- AND 报错文案 MUST 指向「新增能力必须走 `openspec archive`」

#### Scenario: 豁免规模可见

- GIVEN 豁免清单有 N 条、实际缺口 M 条
- WHEN 守卫运行（即使全绿）
- THEN 输出 MUST 同时打印 N 与 M
- AND MUST NOT 只打印「通过」而不暴露豁免规模

#### Scenario: 豁免清单被清空时守卫必须报红

- GIVEN 豁免清单被清空
- WHEN 守卫运行
- THEN MUST 报出 > 0 项缺口（否则守卫是空断言）
