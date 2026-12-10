# evidence-gate-baseline Specification

## Purpose

把 Evidence Gate 的**真实模型测量**固化成可复现的契约：模型调用必须走 OpenAI-compatible 端点且可配、
`parse_valid` 必须由**项目自己的 parser** 判定、三类失败（解析 / 规则 / 调用）必须分开计数、
结论必须带差异解释与成本。

**为什么需要这份契约**：这份能力此前**从未真实执行过**（客户端是 stub、判定器从未落地），
而它又决定 ADR-0072 D2 的走向 —— 没有「测量本身可信」的契约，任何结论都不可复核。

**三条不可省略的约束**：
1. `parse_valid` **不得**用正则/启发式近似（否则测的是近似器，不是产品能否解析）。
2. `api_error` **不得**并入 `parse_valid=false`（否则一次网络抖动会被读成模型能力差）。
3. 测量结果**必须**记录 prompt 版本/口径 —— 换 prompt 就是换被测对象，数字不可跨 prompt 比较。

> 决策来源：change `2026-12-10-evidence-gate-real-3model-baseline`（归档 2026-12-10）；
> 上游 ADR-0074 §决策 D4/D5。

## Requirements

### Requirement: 真实模型测量 MUST 用 OpenAI-compatible 端点且可配

`scripts/measure-baseline.py` 的 real 模式 MUST 通过 OpenAI-compatible `/chat/completions` 调用模型；
endpoint / key env 名 / 超时 MUST 可配置（env 优先于默认）。
请求 MUST 携带非默认 `User-Agent` 与 `x-opencode-session` 头（缺任一即被服务端拒绝）。

MUST NOT 把 4xx 配置/权限错误静默计入 `parse_valid=false`。

#### Scenario: 可达性可判

- GIVEN 配好 endpoint 与 key
- WHEN 运行 `--check-env`
- THEN 每个模型 MUST 得到明确的「可达 / 不可达 + 原因」；任一不可达 MUST 非零退出

#### Scenario: 配置错误不被当成能力结论

- GIVEN 某个模型返回 403（权限/区域）
- WHEN 跑测量
- THEN 该失败 MUST 计入 `api_error`，MUST NOT 计入 `parse_valid=false`

### Requirement: `parse_valid` MUST 由项目自己的 parser 判定

`parse_valid` MUST 用 `MarkdownParser` 判定「LLM 输出能否解析为 ParsedGraph」，
MUST NOT 用正则或启发式近似替代。

#### Scenario: 判定器与 parser 行为一致

- GIVEN 四类文本：语法错误 / 空串 / 合法但空图 / 合法完整图
- WHEN 分别经 helper 与直接调用 `MarkdownParser`
- THEN 两者的 `parse_valid` 判定 MUST 完全一致

### Requirement: `parse_valid` 与 `task_success` MUST 分开判定

解析成功但任务要求（`P:` 结构标记 / `S:` 子串）未满足时，MUST 记为 `task_success=false`，
MUST NOT 因此把 `parse_valid` 记为 false。

#### Scenario: 解析成功但漏结构标记

- GIVEN 模型输出能被解析为图，但缺少 `P:` 声明的结构标记
- WHEN 判定
- THEN `parse_valid` MUST 为 true，`task_success` MUST 为 false

### Requirement: 三类失败 MUST 分开计数

`parse_error` / `rules_missing` / `api_error` MUST 分别计数并出现在产物中。

#### Scenario: 网络抖动不被读成模型能力

- GIVEN 一次运行中有 N 次调用因超时失败
- WHEN 汇总
- THEN 它们 MUST 计入 `api_errors`，`parse_valid` 的分母 MUST 采用与分母定义一致的样本集
  （口径 MUST 在决议里写明）

### Requirement: 决议 MUST 含差异解释与成本

决议文档 MUST 写明 `mock_mode: false`、样本量、每模型指标、token 成本、以及**与历史 mock
（parse_valid 0.8824）的差异**；差异超过 5 个百分点时 MUST 分析原因，MUST NOT 只报数字。

#### Scenario: 差异有解释

- GIVEN 真实测量得到的 parse_valid 与 0.8824 相差 > 5 个百分点
- WHEN 阅读决议
- THEN MUST 能读到原因分析（模型差异 / prompt 差异 / 判定口径差异 / 样本量）

### Requirement: 密钥 MUST NOT 泄漏到日志或产物

运行日志与 baseline 产物 MUST 只记录「key 来自哪个环境变量」，MUST NOT 记录 key 值。

#### Scenario: 产物不含密钥

- GIVEN 一次完整运行
- WHEN 检查 baseline 与日志
- THEN MUST NOT 出现 key 值本身
