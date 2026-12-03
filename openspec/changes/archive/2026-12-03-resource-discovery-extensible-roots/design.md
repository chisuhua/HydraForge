# 设计 — 资源发现目录可扩展（Pi #56）

## 1. 扫描顺序与优先级（**可预期**是本条的核心）

```
① 用户级默认   ~/.hydraforge/{prompts,skills}      （include_user_scope=false 时跳过）
② 项目级默认   <work_dir>/.hydraforge/{prompts,skills}
③ 追加目录     extra_roots[0..n]（按传入顺序）
   ⇒ 同名时**后者胜**（③ 胜 ② 胜 ①）
```

⇒ 与既有「项目级覆盖用户级」**同向**（越靠后越优先）⇒ 追加目录天然是
「最优先的覆盖层」⇒ 用户可以把项目里的模板**临时**指向别处。

## 2. 环境变量格式

```
HYDRAFORGE_RESOURCE_DIRS=prompts=/opt/prompts:skills=/opt/skills
HYDRAFORGE_RESOURCE_DIRS=/opt/all              ← 裸路径 ⇒ 全部类别
HYDRAFORGE_RESOURCE_DIRS=prompts=/a:themes=/b  ← 未知 kind（themes）⇒ 忽略该项
```

| 设计点 | 理由 |
|--------|------|
| `:` 分隔 | Linux 路径不含 `:`（Windows 盘符 `C:` 是例外 ⇒ 本仓当前只支持 POSIX 路径约定；未来若要 Windows 支持需换分隔符） |
| `kind=path` 显式 + 裸 path 兜底 | 显式给类别更精确；裸 path 让「把所有资源放一个目录」这种常见用法不必写两遍 |
| **未知 kind 忽略**（不报错） | ① 用户拼错不阻断启动；② 未来加类别时旧版本忽略新类别仍能工作 |
| 空项 / 空路径忽略 | 防 `::` / `prompts=` 造成空目录扫描 |

## 3. 为什么「环境变量」由**宿主**读、而不是库函数隐式读

| 方案 | 判定 |
|------|------|
| 库函数内部直接 `getenv` | ❌ **隐式**：调用方无法控制「这次发现要不要读环境」；测试要靠改进程环境（不可并行）；嵌入别人的程序时会在用户不知情时读目录 |
| **宿主读环境 ⇒ 注入 `extra_roots`**（选它） | ✅ 库保持**确定性**（输入决定输出）；宿主（demo）负责把「用户的意图」翻译成显式参数；测试直接构造 `extra_roots`，无需改环境 |

⇒ 即便如此，demo 的**唯一**注入点就是 `resource_roots_from_env()` 一行 ⇒
**用户侧仍是「不改代码」**（只 export 环境变量）。

## 4. 数据流（chat 主路径 + demo 的命令提示路径）

```
HYDRAFORGE_RESOURCE_DIRS
   └─ main.cpp: config.agent.resource_roots = resource_roots_from_env()
        ├─ chat_session.cpp: AssembleOptions.resource_roots  → discover_skills(extra_roots)
        ├─ chat_session.cpp: PromptTemplateOptions.resource_roots → discover_prompt_templates(extra_roots)
        └─ main.cpp（未知命令提示）: PromptTemplateOptions.extra_roots（同一批目录）
```

⚠️ **两处必须同源**：否则「`/x` 被 chat 主路径认得、却被 demo 的命令提示判为未知命令」
⇒ 用户体验自相矛盾。守卫用例覆盖「同一批 roots ⇒ 发现结果一致」。

## 5. 兼容性

| 面 | 影响 |
|----|------|
| `PromptTemplateOptions` / `SkillDiscoveryOptions` / `AssembleOptions` | **additive** 字段（默认空）⇒ 既有调用点（含聚合初始化）**不受影响** |
| `AgentConfig` | **additive** 字段 ⇒ 结构体大小变化（PDK 公开头 ⇒ ABI 面变化，已登记） |
| 发现结果（不给 roots 时） | **逐条不变**（默认目录与扫描顺序未动） |
| `ResourceKind` | **开放枚举**：将来加 `kTheme` 不改本机制 |

## 6. themes 的诚实边界

本仓**没有** theme 的内容格式、消费者或渲染入口（`grep theme` 在 src/include/pdk 零命中）
⇒ 「themes 路径」在 Pi 侧有、在这边**无适用对象**。
按既有口径（#35「`update` 不适用」、#41「codemode 不计」：无适用对象 ⇒ 不造死代码）处理：
**不声称已实现 themes**，但**机制**（kind-可扩展的目录注册表）已备 ⇒ 将来加 themes
只需在 `ResourceKind` 加一项 + 一处扫描函数 + 一个内容格式定义（独立 change）。
