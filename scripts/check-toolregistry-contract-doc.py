#!/usr/bin/env python3
"""ToolRegistry 并发契约声明的机械守卫（change 2026-12-05-tool-registry-read-safety，critic R3）。

背景：spec `tool-registry-concurrency` 的 R3 要求「保证的范围与缺口 MUST 写成可核对的声明」。
在写这个脚本之前，那一半**完全靠人读注释** ⇒ 将来有人删掉排除项说明或改成
「ToolRegistry 是线程安全的」这类无限定承诺，不会有任何东西变红。
本脚本把它变成机判项（与本仓 `check-known-defects.py` / `check-httplib-no-follow-location.sh` 同族）。

判据（全部可核对，不做语义猜测）：
  ① 正向：`src/common/tools/registry.h` MUST 含「函数工具面」限定的保证表述 +
     三个排除项（`llm_tools_` / `cost_callback_` / moved-from）+ TOCTOU 声明。
  ② 负向：任何出现「是线程安全的」的行 MUST 同时带**否定标记**
     （MUST NOT / 不是 / 别 / 假话 / 不写 / 不宣称 / 无限定）
     —— 否则就是把它当承诺写在契约上（本仓硬约束 1 明令禁止的措辞）。
     ⚠️ 朴素 grep 会把自己的警告句也判成违规 ⇒ 所以是"行内含否定标记即可"而不是"全文禁词"。
  ③ 结构：`registry.h` MUST NOT 再声明 `tools_` / `tool_metadata_` 成员
     （COW 之后快照是唯一状态源；留着就是第二套真源）。

退出码：0 = 通过；1 = 违规（与 ctest 约定一致）。
自检方式：临时删掉 registry.h 里任一行排除项说明 ⇒ 本脚本 MUST 变红（已实测）。
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = os.path.join(ROOT, "src", "common", "tools", "registry.h")
SOURCE = os.path.join(ROOT, "src", "common", "tools", "registry.cpp")

# ① 正向声明：每项给若干等价候选（改措辞不至于误红，但整条被删会红）
REQUIRED = [
    ("限定保证范围（函数工具面）", [r"函数工具面", r"函数工具表"]),
    ("排除项 1：LLM 工具面", [r"llm_tools_"]),
    ("排除项 1 的方法集合（不能只写 get_llm_params）",
     [r"is_llm_tool\(\).*无锁读|is_llm_tool.*call_llm_tool|全部四个方法|四个方法"]),
    ("排除项 2：cost_callback_", [r"cost_callback_"]),
    ("排除项 3：moved-from（要求是条目本身，不是文中随便提一次）",
     [r"·\s*\*\*moved-from", r"moved-from 实例"]),
    ("TOCTOU / 跨调用不原子声明", [r"TOCTOU", r"跨调用"]),
    ("以 call_tool 结果为准的语义", [r"call_tool 的结果为准", r"以 `call_tool`"]),
]

# ② 否定标记（出现「是线程安全的」时必须至少命中一个）
NEGATION = ["MUST NOT", "不是", "别", "假话", "不写", "不宣称", "无限定", "错误", "禁止"]

# ③ 结构：不应再存在的成员声明
FORBIDDEN_MEMBER = re.compile(r"^\s*std::unordered_map<[^>]*>\s+(tools_|tool_metadata_)\s*;")


def fail(problems):
    print("ERROR: ToolRegistry 并发契约声明守卫未通过：")
    for item in problems:
        print("  - " + item)
    return 1


def main():
    if not os.path.exists(HEADER):
        return fail([f"找不到 {HEADER}（改名了？同步更新本脚本）"])
    text = open(HEADER, encoding="utf-8").read()
    lines = text.splitlines()
    problems = []

    for label, patterns in REQUIRED:
        if not any(re.search(p, text) for p in patterns):
            problems.append(f"缺少声明：{label}（spec R3 要求范围与缺口可核对）")

    for idx, line in enumerate(lines, 1):
        if "是线程安全的" in line and not any(n in line for n in NEGATION):
            problems.append(
                f"registry.h:{idx} 把「是线程安全的」写成无否定标记的承诺 ⇒ 违反硬约束 1："
                f"{line.strip()[:100]}"
            )

    for idx, line in enumerate(lines, 1):
        if FORBIDDEN_MEMBER.match(line):
            problems.append(
                f"registry.h:{idx} 仍存在裸容器成员 {line.strip()[:70]} ⇒ "
                "COW 之后快照是唯一状态源，留第二份真源迟早漂移"
            )

    # 读路径必须真的走快照（防止"注释说 COW、代码还是裸访问"这种注释-实现脱钩）
    if os.path.exists(SOURCE):
        src = open(SOURCE, encoding="utf-8").read()
        if "load_snapshot()" not in src:
            problems.append("registry.cpp 里找不到 load_snapshot() ⇒ 声明与实现已脱钩")

    if problems:
        return fail(problems)

    print("OK: ToolRegistry 并发契约声明完整（范围限定 + 3 个排除项 + TOCTOU + 无无限定承诺）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
