# Spec — 资源发现目录可扩展（Pi #56）

## ADDED Requirements

### Requirement: 资源发现 MUST 支持宿主追加的目录

资源发现（prompts / skills）MUST 支持**宿主注入的追加目录**；
追加目录 MUST 扫在默认目录（用户级 + 项目级）**之后**
⇒ 同名资源 MUST 以**追加目录**为准。

追加目录 MUST 以**值类型**表达（含资源**类别**），且该类型 MUST 允许**新增类别**
而不需要修改本机制。默认行为（不追加任何目录）MUST 与既有行为**完全一致**。

#### Scenario: 追加目录里的模板被发现

- GIVEN 一个包含 `prompts/x.md` 的自定义目录
- AND 一个带该追加目录的模板发现调用
- WHEN 扫描完成
- THEN 发现结果 MUST 包含名为 `x` 的模板
- AND `/x <参数>` MUST 能展开该模板（正文里的 `$1` 被替换）

#### Scenario: 追加目录与默认目录同名时追加目录胜

- GIVEN 项目级默认目录与追加目录里各有一个 `same.md`
- WHEN 扫描完成
- THEN 同名模板 MUST 取**追加目录**那份

#### Scenario: 不追加目录时行为不变

- GIVEN 一个不带追加目录的发现调用
- WHEN 扫描项目级默认目录
- THEN 结果 MUST 与既有行为**一致**（既有目录仍被扫到）

### Requirement: 追加目录 MUST 可由环境变量提供

宿主 MUST 能从**环境变量**（`HYDRAFORGE_RESOURCE_DIRS`）取得追加目录，
使**用户**只需设置环境变量即可扩展资源目录，**不需要修改任何代码**。

格式 MUST 支持 `kind=path`（按类别）与**裸路径**（作用于全部类别），
并 MUST **忽略**未知类别与空项（不阻断启动）。环境变量名 MUST 有**单一真源**。

#### Scenario: 环境变量被解析成带类别的目录

- GIVEN 环境变量 `HYDRAFORGE_RESOURCE_DIRS=prompts=/opt/prompts:skills=/opt/skills`
- WHEN 解析
- THEN 结果 MUST 含两条目录：一条类别为 prompts、路径 `/opt/prompts`；
  一条类别为 skills、路径 `/opt/skills`

#### Scenario: 未知类别被忽略

- GIVEN 环境变量 `HYDRAFORGE_RESOURCE_DIRS=themes=/opt/themes`
- WHEN 解析
- THEN 结果 MUST 为空（未知类别**忽略**，不报错）

#### Scenario: 未设置环境变量时无追加目录

- GIVEN 环境变量未设置
- WHEN 读取
- THEN 结果 MUST 为空列表
