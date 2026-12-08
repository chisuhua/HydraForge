# Proposal — Phase 4.4：项目级 MCP 配置

## Why

Phase 4.1（`2026-12-05-phase4-mcp-client`）落地了 MCP client 的**全局配置那一段**
（`~/.hydraforge/mcp.json` + 两种 transport + 握手/版本协商 + `tools/list` + 命名 + 注册进宿主
`IToolRegistry` + 启动期并发拉取）。它**没有**做项目级配置，因此 baseline **#42 只记 🟡**。

项目级配置这一段被**刻意留到 4.4**，理由是它依赖**项目信任**：未经信任的项目提供的配置
不应该被宿主加载。Phase 4.3（`2026-12-07-phase4-session-ux-trust`，2026-12-08 归档）已经把
信任判定落地了（`src/common/trust/`：决策顺序 / 落盘 / 插件与资源门控）⇒ **4.4 的依赖已满足**。

不做 4.4 的代价（可点名）：
- 用户无法把「这个项目专属的 MCP server」写进项目里随仓库走 ⇒ 每次换机器都要重抄一遍
  `~/.hydraforge/mcp.json`；
- baseline #42 永远停在 🟡 ⇒ **Phase 4 出口的 O1 门（≥60）差 1**（当前 O1 59）。

## What Changes

1. **项目级配置文件**：`<项目根>/.hydraforge/mcp.json`（项目根 = `trust::find_project_root`
   定义的「最近含 `.git` 的目录」—— 与 4.3 **同一口径**，不引入第二套项目根定义）。
2. **信任门控**：项目**未被信任** ⇒ 项目级配置**不加载**（并且响亮告警，不静默忽略）；
   项目**已信任** ⇒ 加载。
3. **合并规则**：全局 + 项目级；**同名 server 由项目级整条覆盖**（不是字段级 merge），
   异名并集；输出按 server 名字典序（确定性）。
4. **相对路径基准**：项目级配置里的相对路径按**项目根**解析（`command` / `cwd`）⇒
   项目配置自包含、换机器 clone 即可用；**全局配置行为逐字节不变**。
5. **分层**：core 只提供「找路径 / 解析 / 归一 / 合并」；**「信不信任」是宿主的权限边界**，
   core 不读 `trust.json`、不做信任决策。

## Acceptance Criteria

> 逐条**带证据**才勾（沿用 4.1 / 4.3 的纪律）。无证据的 AC 一律不勾。

- [ ] **AC-1 合并规则可测**：同名 server ⇒ 项目级整条覆盖（断言 `command` / `exposure` 取项目级）；
      异名 ⇒ 并集；输出顺序按 server 名字典序（重复执行结果一致）；
      **被取代的 server 名必须可见**（合并报告被取代的名字 ⇒ 宿主点名打印）。
- [ ] **AC-2 项目配置路径**：`<project_root>/.hydraforge/mcp.json`（断言函数返回值 == 该路径）。
- [ ] **AC-3 相对路径按项目根解析**：`command` 含 `/` 且非绝对 ⇒ 解析到 `<root>/…`；
      `cwd` 缺省 ⇒ `<root>`；`cwd` 为相对路径 ⇒ `<root>/…`；绝对路径原样不动。
- [ ] **AC-4 未信任 ⇒ 项目配置不生效 + 有告警**（**真进程** e2e：项目内有
      `.git/` + `.hydraforge/mcp.json` ⇒ 未信任时假 server **未被拉起**，且输出含告警）。
- [ ] **AC-5 已信任 ⇒ 项目配置生效**（真进程 e2e：`--trust=trusted` ⇒ 假 server **被拉起**
      （`initialize` 出现在 server 侧原始字节日志里）且工具注册成功）。
- [ ] **AC-6 项目配置损坏只降级项目级**：项目级 JSON 非法 ⇒ 告警 + **全局配置照常生效**
      （不得因项目级坏掉而拖垮全局）。
- [ ] **AC-7 不二次询问用户**：宿主复用 4.3 的**同一次**信任决策（不重跑
      `resolve_project_trust`）⇒ 一次启动至多一次信任询问 / 一次落盘。
- [ ] **AC-8 全局路径零回归**：4.1 的 8 个 MCP binary 全绿 + 全量 ctest `drop_ratio = 0%`
      （全局配置的解析/合并/工具名逐字节不变）。

## Out of Scope

- **不造新导出面**、不改 MCP 协议、不改工具命名契约（`mcp__<server>__<tool>` 不变）。
- **不做 `/mcp` 斜杠命令**（属 K 组 #72 的 UX 面，未排期）。
- **不引入 server 级 `trusted` 标记**（ADR-0092 §D 已判 ⏸ 暂不：信任声明的传播模型未定）。
- **不改全局配置的失败语义**（文件不存在 = 零影响；损坏 = 可读拒绝）。
- **不重做 MCP client**（4.1 已 ship）。
- **不做 ADR-0092 组 B 的 B1/B2**（注册元数据传递 + 无 coordinator 直调 fail-closed）——
  4.3 已显式把这两条划到范围外（`archive/2026-12-07-phase4-session-ux-trust/specs/.../spec.md:166`），
  本 change 不夹带 ⇒ 单独立项。
