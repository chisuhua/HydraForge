# 设计 — Skills frontmatter 规范化

> 决策依据：baseline #57 + Agent Skills 的 frontmatter 约定（`name` / `description` /
> `allowed-tools` / `disable-model-invocation`）。本设计**不反转**任何既有决策。

## D1 — 单一公共解析点

现状：frontmatter 解析有**两份** —— `src/modules/cognitive/skill_compiler.cpp`（取 `name`）
与 `pdk/chat_session/src/request_assembly.cpp`（取 `name` + `description`）⇒ 各自漂移。

本批：新增**公开**头 `include/agenticdsl/skill/skill_frontmatter.h`
（`SkillFrontmatter` + `parse_skill_frontmatter`），`request_assembly.cpp` 改用它并**删掉**
本地那份；`skill_compiler.cpp` 暂不改（它解析的是**编译产物**的 frontmatter，语义不同，
改动会牵动 SkillCompiler 的产物格式 ⇒ 留作后续）。

## D2 — 「未声明」≠「空列表」

`allowed-tools` 缺失 ⇒ 技能**未声明**能力面（`has_allowed_tools == false`）；
显式写成空 ⇒ 「不许用任何工具」。两者语义不同 ⇒ 用 `has_allowed_tools` 区分，
**不**用「列表是否为空」当判据。

## D3 — `disable-model-invocation` ⇒ 不注入

skills 段的渲染（`render_skills_section`）**跳过** `disable_model_invocation == true` 的技能
⇒ 模型看不到它（Pi 的语义）；宿主仍可显式调用该技能（执行路径不受影响）。

## D4 — `allowed-tools` ⇒ 执行期白名单（**不放宽**）

执行侧的越权拒绝**已存在**（`skill_interpreter.cpp` 的 `dispatch_call_tool`：
`allowed_tools` 非空 ⇒ 白名单外的工具返回 `"tool not allowed"`）。缺的只是**数据来源**：
capability 的 `allowed_tools` 过去是**硬编码**的 demo 白名单。

本批：`skill_capability_from_frontmatter(content, base)` ——
**声明则替换** `base.allowed_tools`，**未声明则保留** `base.allowed_tools`
⇒ 技能作者能**收紧**能力面，但**不能放宽**宿主的基线沙箱（安全默认不倒退）。

## D5 — 形状差异（诚实登记）

Agent Skills 的 frontmatter 是 **YAML**；本仓用**行级 `key: value`**（与既有
`skill_compiler.cpp` 同构）⇒ 只支持**顶层标量 / 行内列表**，不支持嵌套结构与
多行 YAML 列表（`allowed-tools:` 写成 YAML 块列表会被当作「未声明」⇒ 能力面退回基线，
**不报错**、**不放宽**）。取舍理由：不引入 YAML 依赖（本仓 vendored 依赖里没有 yaml-cpp
的公开使用面），且能力面收紧是安全方向。
