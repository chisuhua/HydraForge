# Spec — 请求组装（Phase 2.1）

## ADDED Requirements

### Requirement: system prompt 分段与按名 patch

请求的 system 段 MUST 由**具名分段**组装（`preamble` / `tools` / `rules` / `docs` /
`project_context` / `skills` / `cwd`），渲染顺序 MUST 固定；空分段 MUST NOT 产生空行。
调用方 MUST 能按段名打补丁，且**「保持原样」与「删除该段」必须可区分**。

#### Scenario: 分段按固定顺序渲染并跳过空段

- GIVEN 只填 `preamble` / `rules` / `cwd` 三段
- WHEN 渲染 system prompt
- THEN 输出 MUST 按 `preamble → rules → cwd` 的顺序出现
- AND 段与段之间 MUST 只有一个空行（不得出现连续三个换行）
- AND 未填的分段 MUST NOT 产生任何字符

#### Scenario: patch 的三种语义

- GIVEN 一个已填满七个分段的基准
- WHEN 对某段给出「不指定」/ 空字符串 / 非空字符串
- THEN「不指定」MUST 保持该段原值
- AND 空字符串 MUST 删除该段（渲染时消失）
- AND 非空字符串 MUST 替换该段内容

#### Scenario: 打补丁后渲染与直接构造等价

- GIVEN 同样的七个分段内容
- WHEN 一条路径「先渲染基准再按段逐个替换」，另一条路径「直接构造目标分段」
- THEN 两条路径的渲染结果 MUST 逐字节一致

### Requirement: 上下文文件发现（工作目录 + 祖先链）

系统 MUST 发现并读取上下文文件：从工作目录沿祖先链向上，**每个目录只取一个**文件，
候选顺序 MUST 为 `AGENTS.override.md` → `AGENTS.md` → `AGENTS.MD` → `CLAUDE.md`；
多个目录的结果 MUST 按「外层 → 内层」拼接。祖先链 MUST 止于最近的含 `.git` 的目录；
找不到 `.git` 时 MUST 只用工作目录（不得向文件系统根无界上爬）。
文件不存在或不可读时 MUST 跳过（不得中断会话）。

#### Scenario: 同目录 override 替换 AGENTS.md

- GIVEN 某目录同时存在 `AGENTS.override.md` 与 `AGENTS.md`
- WHEN 发现上下文文件
- THEN 该目录 MUST 只贡献 `AGENTS.override.md` 一条
- AND `AGENTS.md` 的内容 MUST NOT 出现

#### Scenario: override 不影响父目录

- GIVEN 父目录有 `AGENTS.md`，子（工作）目录有 `AGENTS.override.md`
- WHEN 发现上下文文件
- THEN 结果 MUST 同时包含父目录的 `AGENTS.md` 与子目录的 `AGENTS.override.md`
- AND 顺序 MUST 是父目录在前

#### Scenario: 祖先链止于仓库根

- GIVEN 仓库根（含 `.git`）之上还有一层目录含 `AGENTS.md`
- WHEN 在仓库内的工作目录发现上下文文件
- THEN 仓库根之上那份 `AGENTS.md` MUST NOT 被读取

#### Scenario: 关闭上下文文件

- GIVEN 选项指明不读取上下文文件
- WHEN 组装 system prompt
- THEN `rules` 分段 MUST 为空
- AND 工作目录里的 `AGENTS.md` MUST NOT 出现在请求里

### Requirement: SYSTEM.md 替换与 APPEND_SYSTEM.md 追加

工作目录下的 `SYSTEM.md` MUST 替换 `preamble` 分段；`APPEND_SYSTEM.md` MUST 追加到渲染结果的末尾；
二者 MUST 各自独立生效（同时存在时替换与追加都要发生），MUST NOT 互斥或互相合并。

#### Scenario: SYSTEM.md 替换 preamble

- GIVEN 工作目录存在非空 `SYSTEM.md`
- WHEN 组装 system prompt
- THEN 结果的 `preamble` 分段 MUST 等于 `SYSTEM.md` 的内容
- AND 内建 preamble MUST NOT 出现

#### Scenario: APPEND_SYSTEM.md 追加到末尾

- GIVEN 工作目录存在非空 `APPEND_SYSTEM.md`
- WHEN 组装 system prompt
- THEN 渲染结果 MUST 以该文件内容结尾

#### Scenario: 两者同时存在

- GIVEN 同时存在 `SYSTEM.md` 与 `APPEND_SYSTEM.md`
- WHEN 组装 system prompt
- THEN `preamble` MUST 被 `SYSTEM.md` 替换
- AND 结果末尾 MUST 含 `APPEND_SYSTEM.md` 的内容

### Requirement: 上下文文件不受项目信任门控

上下文文件 MUST 不受项目信任门控：未信任的项目里 `AGENTS.md` MUST 仍被注入上下文；
该事实 MUST 在安全文档中写明（含「上下文文件是不可信输入」的风险边界）。

#### Scenario: 无信任门控时上下文文件仍注入

- GIVEN 项目处于未信任状态（当前实现无 trust 门控）
- WHEN 组装 system prompt
- THEN `rules` 分段 MUST 含该项目的 `AGENTS.md` 内容
- AND `docs/security.md` MUST 记录这一例外及其理由

### Requirement: 默认关闭（库侧），入口显式开启

库侧的上下文文件读取开关 MUST 默认关闭，使嵌入方不会在不知情时读取工作目录及其祖先的文件；
命令行入口 MUST 默认开启并提供关闭开关。

#### Scenario: 库侧默认不读

- GIVEN 默认构造的 `AgentConfig`
- WHEN 检查上下文文件开关
- THEN 该开关 MUST 为关闭
- AND 关闭时组装结果 MUST NOT 含任何工作目录文件的内容

#### Scenario: 命令行入口默认读

- GIVEN 命令行入口且未给出关闭开关
- WHEN 构造会话配置
- THEN 上下文文件开关 MUST 为开启
