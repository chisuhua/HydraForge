# Spec — Phase 4.4：项目级 MCP 配置

## ADDED Requirements

### Requirement: 项目级 MCP 配置 MUST 复用 4.3 的项目根定义

项目级配置文件的路径 MUST 为 `<项目根>/.hydraforge/mcp.json`，其中「项目根」MUST 由
`trust::find_project_root` 决定（最近含 `.git` 的目录）—— MUST NOT 引入第二套项目根定义。

#### Scenario: 项目根唯一

- GIVEN 一个含 `.git` 的目录
- WHEN 解析项目级配置路径
- THEN 路径 MUST 为 `<该目录>/.hydraforge/mcp.json`
- AND MUST NOT 出现第二套「项目根」判定（不同目录层级得出同一结果）

#### Scenario: 无项目根 ⇒ 零影响

- GIVEN 一个不含 `.git` 的目录
- WHEN 宿主尝试加载项目级配置
- THEN MUST NOT 加载任何项目级配置
- AND MUST NOT 产生与**项目级 MCP 配置**相关的告警（没有可谈的项目级配置；
  宿主关于"找不到项目根"的其他 NOTE 不受此条约束）

### Requirement: 项目级配置 MUST 受项目信任门控

宿主 MUST 在加载项目级配置前取得项目信任决策。未经信任的项目，MUST NOT 加载其
`.hydraforge/mcp.json`；该文件**存在**时 MUST 给出可读告警（点名路径与"已忽略"），
且 MUST NOT 解析其内容。

#### Scenario: 未信任 ⇒ 忽略并告警

- GIVEN 一个项目，其 `.hydraforge/mcp.json` 存在
- AND 该项目未被信任
- WHEN 宿主装配 MCP
- THEN 该文件 MUST NOT 被加载
- AND 输出 MUST 含一条点名该路径与"已忽略"的告警
- AND 全局配置 MUST 照常生效（项目级不得影响用户级）

#### Scenario: 未信任 ⇒ 不解析（不产生被审对象的错误信息）

- GIVEN 一个项目未被信任，且其 `.hydraforge/mcp.json` 内容非法
- WHEN 宿主装配 MCP
- THEN 输出 MUST NOT 含该文件的解析错误
- AND MUST 只含"未信任 ⇒ 已忽略"这一类告警

#### Scenario: 已信任 ⇒ 加载

- GIVEN 一个项目，其 `.hydraforge/mcp.json` 存在且内容合法
- AND 该项目已被信任
- WHEN 宿主装配 MCP
- THEN 该文件 MUST 被加载，且其中的 server MUST 进入启动流程

### Requirement: 宿主 MUST 复用同一次信任决策

宿主 MUST 使用其已有的信任决策结果决定是否加载项目级配置，MUST NOT 为此重新发起一次
信任询问或重复持久化一次决策。

#### Scenario: 一次启动至多一次询问

- GIVEN 一个交互式启动（可询问用户）
- WHEN 宿主装配 MCP
- THEN 整个进程 MUST 至多发起一次信任询问
- AND MUST 至多持久化一次信任决策

### Requirement: 全局与项目级配置 MUST 按「项目覆盖同名、异名并集」合并

合并 MUST 以整条 server 定义为单位：同名 server 由项目级定义**整条**取代全局定义
（项目级未写的字段 MUST NOT 从全局继承）；异名 server MUST 全部保留。
合并结果 MUST 按 server 名字典序排列（确定性）。

#### Scenario: 同名 ⇒ 项目级整条覆盖

- GIVEN 全局配置含 server `fs`（`command=A`、带 `args`）
- AND 项目级配置含 server `fs`（`command=B`、无 `args`）
- WHEN 合并
- THEN 结果 MUST 只含一个 `fs`
- AND 其 `command` MUST 为 `B`
- AND 其 `args` MUST 为空（MUST NOT 继承全局的 `args`）

#### Scenario: 异名 ⇒ 并集

- GIVEN 全局配置含 server `api`
- AND 项目级配置含 server `fs`
- WHEN 合并
- THEN 结果 MUST 同时含 `api` 与 `fs`

#### Scenario: 顺序确定

- GIVEN 同一组合并输入
- WHEN 合并两次
- THEN 两次结果的 server 顺序 MUST 相同，且按名字典序

#### Scenario: 被取代的 server MUST 可见

- GIVEN 全局配置含 server `fs`
- AND 项目级配置含同名 server `fs`
- WHEN 宿主合并并装配
- THEN 输出 MUST 含一条点名 `fs` 的诊断，说明该 server 被项目级**整条取代**
- AND 该诊断 MUST 使「用户级被项目级取代」与「用户级本来就没配」在输出上**可区分**

### Requirement: 项目级配置里的相对路径 MUST 按项目根解析

项目级配置中，stdio server 的 `command`（含路径分隔符且非绝对路径）与 `cwd`
（缺省或相对路径）MUST 按项目根解析；绝对路径 MUST 保持不变；不含路径分隔符的
命令名 MUST 保持不变。全局配置的路径解析语义 MUST NOT 改变。

#### Scenario: 相对 command 按项目根解析

- GIVEN 项目根 `/p`，项目级配置含 `command: "./bin/server"`
- WHEN 加载项目级配置
- THEN 该 `command` MUST 解析为 `/p/bin/server`

#### Scenario: cwd 缺省 ⇒ 项目根

- GIVEN 项目根 `/p`，项目级配置含一个 stdio server 且未写 `cwd`
- WHEN 加载项目级配置
- THEN 该 server 的 `cwd` MUST 为 `/p`

#### Scenario: 绝对路径不动

- GIVEN 项目级配置含 `cwd: "/abs/dir"` 与 `command: "/abs/bin/srv"`
- WHEN 加载项目级配置
- THEN 两者 MUST 保持原值

#### Scenario: 项目级相对 command 锚定项目根（与 cwd 无关）

- GIVEN 项目级配置含 `command: "bin/srv"` 与 `cwd: "sub"`
- WHEN 加载项目级配置
- THEN 该 `command` MUST 解析为 `<项目根>/bin/srv`
- AND MUST NOT 随 `cwd` 改变（项目级口径：**command 锚定项目根，cwd 只作用于 server 的工作目录**）
- ⚠️ **与全局口径不同**：全局配置的相对 `command` 由 `execve` 按 **chdir 之后的 cwd** 解析
  （glibc `posix_spawn` 先执行 `addchdir_np` 再 `execve`）⇒ 同一段 JSON 从全局搬到项目级
  可能指向**不同的可执行文件**。

#### Scenario: 全局配置不受影响

- GIVEN 全局配置含相对 `cwd`
- WHEN 加载全局配置
- THEN 其 `cwd` MUST 与 4.1 的行为一致（相对进程 cwd 语义不变）

### Requirement: 项目级配置的失败 MUST 只降级项目级

项目级配置损坏或字段非法时，宿主 MUST 给出可读告警，并 MUST 继续以全局配置装配。
项目级配置 MUST NOT 影响全局配置的生效。

#### Scenario: 项目级损坏 ⇒ 全局照常

- GIVEN 全局配置含一个合法 server
- AND 项目级配置内容非法
- WHEN 宿主装配 MCP
- THEN 输出 MUST 含一条点名项目级配置的可读告警
- AND 全局那个 server MUST 仍然进入启动流程

### Requirement: 项目级配置 MUST 与全局配置共享同一套字段约束

项目级配置 MUST 由与全局配置相同的解析器处理 ⇒ `exposure` 的允许集合、必填字段校验、
版本校验等约束 MUST 与全局配置完全一致。项目级配置 MUST NOT 能表达全局配置表达不了的字段。

#### Scenario: 项目级 exposure 越界 ⇒ 整份拒绝

- GIVEN 项目级配置含 `exposure: "direct"`
- WHEN 加载项目级配置
- THEN 加载 MUST 失败并给出可读原因
- AND MUST NOT 静默改写成别的取值

### Requirement: 项目级 MCP server 的工具名 MUST 与全局一致

项目级 server 的工具 MUST 使用与全局相同的命名规则 `mcp__<server>__<tool>`；
同名 server 被项目级覆盖时，工具名 MUST NOT 发生变化。

#### Scenario: 覆盖不改工具名

- GIVEN 全局配置含 server `fs` 且项目级配置含同名 server `fs`
- WHEN 合并并启动
- THEN 该 server 的工具名 MUST 仍是 `mcp__fs__<tool>` 形态
