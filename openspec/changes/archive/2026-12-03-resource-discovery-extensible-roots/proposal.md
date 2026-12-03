# 提案 — 资源发现目录可扩展（Pi #56 / 3.2b）

## Why

baseline #56「资源发现可扩展（skills/prompts/themes 路径）」= **🟡**：
「`PluginConfig` 支持 so/skill/dsl/wasm，**无资源目录约定**」。

现状：资源目录是**硬编码**的两级约定
（`<home>/.hydraforge/{prompts,skills}` + `<work_dir>/.hydraforge/{prompts,skills}`）
⇒ 宿主 / 插件**无法**把资源放到别处；用户想加一个模板目录**只能改代码**。

roadmap 3.2b 的定性：「`skills/` 与 `prompts/` 的**固定**目录约定已在 2.1 尾巴落地
⇒ 本条是**把目录列表变成可扩展**，不是从零建」。

## What Changes

1. **公共约定**（新公开头 `include/agenticdsl/pdk/resource_roots.h`，**header-only**）：
   - `ResourceKind`（`kPrompt` / `kSkill`；**开放枚举** ⇒ 新类别不需要改机制）
   - `ResourceRoot{kind, path}`
   - `parse_resource_roots(value)`：解析 `kind=path`（`:` 分隔）；**裸路径** ⇒ 作用于全部类别；
     **未知 kind ⇒ 忽略**（容忍拼写错误与未来新增类别）
   - `resource_roots_from_env()`：从**环境变量** `HYDRAFORGE_RESOURCE_DIRS` 取追加目录
2. **发现函数支持追加目录**：`PromptTemplateOptions` / `SkillDiscoveryOptions` /
   `AssembleOptions` 各增 `extra_roots`（**additive**，默认空 ⇒ 行为不变）；
   追加目录扫在默认目录**之后** ⇒ **同名时追加目录胜**（与「项目级覆盖用户级」同向）。
3. **宿主接线**：`AgentConfig` 增 `resource_roots`；demo `main.cpp` 用
   `resource_roots_from_env()` 填充 ⇒ **用户只 export 环境变量即可扩展目录，不改代码**。
   demo 的「未知命令」提示路径也用**同一批目录**（否则与 chat 主路径不一致）。
4. **默认行为不变**：不设环境变量时，发现范围与改动前**完全一致**。

## Acceptance

- [x] 环境变量 `HYDRAFORGE_RESOURCE_DIRS` 可解析：`kind=path` / 裸 path / 未知 kind 忽略。
- [x] **AC 正例**：新增 `prompts/x.md` 到自定义目录 ⇒ 模板命令可用（**不改代码**）。
      守卫：单测（追加目录被扫到 + 模板可展开）+ **真实进程 e2e**
      （`HYDRAFORGE_RESOURCE_DIRS=prompts=… ./pdk_chat_demo --mock --mode rpc` ⇒
      `/rev src/a.cpp alice` 展开为「审查目标: src/a.cpp / 作者: alice」）。
- [x] 追加目录与默认目录**同名**时，追加目录胜（优先级可预期）。
- [x] skills 目录同样可扩展。
- [x] 默认发现行为不变（不给追加目录 ⇒ 与改动前一致）。
- [x] 守卫 `examples/pdk_chat_demo/tests/test_resource_roots.cpp`（6 例 / 24 断言）。
- [x] 门禁 core **304/304** + examples **44/44**。

## Capabilities

- agent-extensions：资源（prompts / skills）的发现目录**可扩展** ⇒ 宿主、插件、
  用户都能把资源放到约定之外的位置，且**用户侧不需要改代码**。

## Impact

- 受影响文件：
  `include/agenticdsl/pdk/resource_roots.h`（**新增**，公共 header-only）、
  `include/agenticdsl/pdk/chat_session.h`（`AgentConfig::resource_roots`，**additive**）、
  `pdk/chat_session/src/request_assembly.{h,cpp}`（发现函数 + 选项字段，**additive**）、
  `pdk/chat_session/src/chat_session.cpp`（把 config 的目录透传到发现层）、
  `examples/pdk_chat_demo/main.cpp`（宿主接线）、
  `examples/pdk_chat_demo/tests/test_resource_roots.cpp`（**新增**）+
  `examples/pdk_chat_demo/tests/CMakeLists.txt`（注册）。
- ⚠️ **themes 未实现**：本仓**没有** theme 的内容格式与消费者 ⇒ 该类别**不存在**
  （机制已 kind-可扩展 ⇒ 将来加类别只需加一项枚举 + 一处扫描函数）。
  按 #35 / #41 同口径（无适用对象 ⇒ 不适用，不造死代码）处理，**不声称已实现 themes**。
- 关联：baseline #56；`.rddf/improvements/coding-agent-extension-surface.md` 3.2b；
  ADR-0021 §7（PDK 双仓同步：新增 PDK 公开头 ⇒ `scripts/sync-pdk.sh`；**push 需用户确认**）。
