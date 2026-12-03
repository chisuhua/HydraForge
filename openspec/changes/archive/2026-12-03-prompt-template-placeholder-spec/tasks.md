# 任务 — prompt 模板占位符规范（3.2b / #58）

## 1. 公共实现

- [x] 1.1 新增 `include/agenticdsl/pdk/prompt_template.h`（**header-only**，无链接依赖）：
      `TemplateArgs` + `parse_template_args` + `expand_template_placeholders` +
      `has_template_placeholder`
- [x] 1.2 占位符形态：`$N`（多位）/ `$@` / `${N}` / `${N:-default}` / `$$` / 未知原样保留
- [x] 1.3 引号切分：`"…"` / `'…'` / `\` 转义 / 空引号 / 未闭合引号

## 2. 接线与历史兼容

- [x] 2.1 `request_assembly.cpp::expand_prompt_template` 改用公共实现
- [x] 2.2 `$ARGUMENTS` = 原始串、**仅首个**替换（历史语义不变）
- [x] 2.3 正文**无任何占位符** ⇒ 参数追加到末尾（Pi #12 原语义不变）
- [x] 2.4 ⚠️ **有意的行为变化**：正文含 `$1` 时不再追加参数（= #58 的新语义；
      仓内无既有 `.hydraforge/prompts/` 模板 ⇒ 无实际影响）

## 3. 守卫与门禁

- [x] 3.1 新增 `examples/pdk_chat_demo/tests/test_prompt_template.cpp`（10 例 / 43 断言）
      + CMake 注册（`add_executable` + `add_test` 两处）
- [x] 3.2 **既有** core 守卫 `tests/test_pdk_chat_session_request_assembly.cpp`
      （`$ARGUMENTS` + 无占位符追加 + 未命中 nullopt）⇒ **零回归的独立证据**
- [x] 3.3 core `ctest -LE must_realllm -j2 -E test_skill_interpreter` ⇒ **304/304 PASS**
- [x] 3.4 examples `ctest -LE must_realllm` ⇒ **43/43 PASS**
- [x] 3.5 `openspec validate --strict` valid

## 4. 遗留（**不是本 change 的任务**）

> ⚠️ 「可扩展目录来源」属 **#56** 的范围（`discover_prompt_templates` 的目录可扩展）；
> 本 change 的展开入口本来就接受外部传入的模板表 ⇒ 换目录来源不需要改展开逻辑。
