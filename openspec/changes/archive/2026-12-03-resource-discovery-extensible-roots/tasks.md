# 任务 — 资源发现目录可扩展（3.2b / #56）

## 1. 公共约定

- [x] 1.1 新增 `include/agenticdsl/pdk/resource_roots.h`（**header-only**）：
      `ResourceKind`（开放枚举）/ `ResourceRoot` / `parse_resource_roots` /
      `resource_roots_from_env` / `kResourceRootsEnvVar`（**单一真源**）
- [x] 1.2 环境变量格式：`kind=path`（`:` 分隔）/ 裸 path（全部类别）/ 未知 kind 忽略 / 空项忽略

## 2. 发现层与宿主接线

- [x] 2.1 `PromptTemplateOptions` / `SkillDiscoveryOptions` / `AssembleOptions`
      各增 `extra_roots`（**additive**，默认空 ⇒ 行为不变）
- [x] 2.2 `discover_prompt_templates` / `discover_skills` 扫追加目录
      （**在默认目录之后** ⇒ 同名时追加目录胜）
- [x] 2.3 `AgentConfig` 增 `resource_roots`；`chat_session.cpp` 两处组装点透传
- [x] 2.4 demo `main.cpp`：用 `resource_roots_from_env()` 填充
      + 「未知命令」提示路径用**同一批**目录（避免与 chat 主路径不一致）

## 3. 守卫与门禁

- [x] 3.1 新增 `examples/pdk_chat_demo/tests/test_resource_roots.cpp`（6 例 / 24 断言）
      + CMake 注册（`add_executable` + `add_test` 两处）
- [x] 3.2 **真实进程 e2e**（AC 正例，不改代码）：
      `HYDRAFORGE_RESOURCE_DIRS=prompts=<tmp>/prompts ./pdk_chat_demo --mock --mode rpc`
      ⇒ `/rev src/a.cpp alice` 展开为「审查目标: src/a.cpp / 作者: alice」
- [x] 3.3 core `ctest -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **304/304 PASS**
- [x] 3.4 examples `ctest -LE must_realllm` ⇒ **44/44 PASS**
- [x] 3.5 `openspec validate --strict` valid

## 4. 遗留（**不是本 change 的任务**）

> ⚠️ **themes**：本仓没有 theme 的内容格式与消费者 ⇒ 该类别**不存在**
> （按 #35 / #41 同口径：无适用对象 ⇒ 不造死代码）。机制已 kind-可扩展 ⇒
> 将来加 themes 只需「枚举加一项 + 一处扫描函数 + 一个内容格式定义」（独立 change）。
