# 提案 — Agent Skills frontmatter 规范化（Pi #57 / 3.2c）

## Why

baseline #57「技能只注入 name/description/path，全文按需加载」：

- 「启动只注入 name/description/path」**已在 Phase 2.1 尾巴落地**（`request_assembly.cpp` 的
  `<available_skills>` 段）；
- 但 **frontmatter 只解析了两个键**（`name` / `description`）⇒ Agent Skills 生态的
  `allowed-tools`（技能**能用哪些工具**）与 `disable-model-invocation`（技能**是否对模型可见**）
  被**静默忽略**：
  - `allowed-tools` 缺失 ⇒ 技能实际调用的是**硬编码**的白名单
    （`skill_interpreter.h` 的 `default_skill_capability()`），技能作者无法声明自己的能力面；
  - `disable-model-invocation` 缺失 ⇒ 该技能**照样注入**模型的 skills 段（模型能看见本该隐藏的技能）。

## What Changes

1. **公共 frontmatter 解析点**（新公开头 `include/agenticdsl/skill/skill_frontmatter.h`）：
   四键 `name` / `description` / `allowed-tools` / `disable-model-invocation`；
   行级 `key: value`（与 `skill_compiler.cpp` 的既有解析同构，**不引入 YAML 依赖**）；
   `allowed-tools` 接受 `a, b` 与 `[a, b]` 两种写法；**「未声明」≠「空列表」**
   （前者 = 不限制，后者 = 不许用任何工具）。
2. **`disable-model-invocation: true`** ⇒ 该技能**不注入** `<available_skills>` 段
   （模型看不见；仍可被宿主显式调用）。
3. **`allowed-tools` ⇒ 执行期白名单**：技能的 capability 由其 frontmatter 派生
   （`skill_capability_from_frontmatter`）：**声明则替换**、**未声明则保留基线白名单**
   （⇒ **不放宽**既有沙箱）。执行侧的越权拒绝已在
   `skill_interpreter.cpp` 的 `dispatch_call_tool`（`allowed_tools` 白名单检查）。
4. **消除重复解析**：`request_assembly.cpp` 里那份只取两键的本地 `parse_frontmatter` 删除，
   改用公共解析点（**单一实现**）。

## Acceptance

- [x] 四键被解析（`name` / `description` / `allowed-tools` / `disable-model-invocation`）。
- [x] `allowed-tools` 两种写法都认；**未声明 ≠ 空列表**。
- [x] `disable-model-invocation: true` ⇒ 不进 `<available_skills>` 段。
- [x] `allowed-tools` ⇒ capability 的 `allowed_tools`；未声明 ⇒ 保留基线（不放宽）。
- [x] 守卫 `examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp`（5 例 / 23 断言）。
- [x] 门禁 core **302/302** + examples **41/41**。

## Capabilities

- agent-extensions：技能**能声明**自己的能力面与可见性；模型可见面由 frontmatter 决定。

## Impact

- 受影响文件：`include/agenticdsl/skill/skill_frontmatter.h`（新增）、
  `include/agenticdsl/skill/skill_interpreter.h`（capability 派生 helper）、
  `pdk/chat_session/src/request_assembly.{h,cpp}`（公共解析 + 隐藏技能）、
  `examples/pdk_chat_demo/main.cpp`（`.skill.md` 执行路径按 frontmatter 派生 capability）、
  `examples/pdk_chat_demo/tests/test_skill_frontmatter.cpp`（新增）+ `tests/CMakeLists.txt`。
- 关联：baseline #57；`.rddf/improvements/coding-agent-extension-surface.md` 3.2c 段。
