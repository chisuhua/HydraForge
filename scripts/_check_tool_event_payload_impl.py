#!/usr/bin/env python3
"""scripts/_check_tool_event_payload_impl.py — payload 形状守卫的实现与突变体注入

被 `scripts/check-tool-event-payload.sh` 调用（不做独立入口语义）。

用法：
  python3 _check_tool_event_payload_impl.py <otel.cpp>            → 打印结论码
  python3 _check_tool_event_payload_impl.py --mutate-agent <file> → 注入突变体 1
  python3 _check_tool_event_payload_impl.py --mutate-otel  <file> → 注入突变体 2

结论码：OK / NO_SPLIT / NO_BLOCK / ARGS_IN_TOOL_BLOCK / NO_META_READ / NO_OTHER_FAMILY_READ
"""
import pathlib
import sys

TOOL_BLOCK_MARKER = "is_tool_execution"
META_READ = 'payload.meta["session_id"]'
ARGS_READ = 'payload.data["session_id"]'


def _tool_block(src: str):
    """取出 `if (is_tool_execution) { ... }` 的块内容；取不到返回 None。"""
    if TOOL_BLOCK_MARKER not in src:
        return None
    i = src.index(TOOL_BLOCK_MARKER)
    j = src.find("{", i)
    if j < 0:
        return None
    depth = 0
    for k in range(j, len(src)):
        if src[k] == "{":
            depth += 1
        elif src[k] == "}":
            depth -= 1
            if depth == 0:
                return src[j : k + 1]
    return None


def classify(path: str) -> str:
    src = pathlib.Path(path).read_text(encoding="utf-8")
    block = _tool_block(src)
    if block is None:
        if TOOL_BLOCK_MARKER not in src:
            return "NO_SPLIT"
        return "NO_BLOCK"
    if ARGS_READ in block:
        return "ARGS_IN_TOOL_BLOCK"
    if META_READ not in block:
        return "NO_META_READ"
    if ARGS_READ not in src:
        return "NO_OTHER_FAMILY_READ"
    return "OK"


def mutate_agent(path: str) -> None:
    """突变体 1：把 agent 回路的 session_id 从 meta 放回 args。"""
    p = pathlib.Path(path)
    s = p.read_text(encoding="utf-8")
    old = '  if (!session_id.empty()) session_meta = nlohmann::json{{"session_id", session_id}};'
    new = '  if (!session_id.empty()) args["session_id"] = session_id;  # MUTANT: 放回 args'
    assert old in s, "mutate_agent: anchor missing"
    p.write_text(s.replace(old, new, 1), encoding="utf-8")


def mutate_otel(path: str) -> None:
    """突变体 2：在 tool.execution.* 分支**块内**把 meta 读取换成 args 读取（= 保留回退）。"""
    p = pathlib.Path(path)
    s = p.read_text(encoding="utf-8")
    block = _tool_block(s)
    assert block is not None, "mutate_otel: branch not found"
    mutated = block.replace(META_READ, ARGS_READ)
    assert mutated != block, "mutate_otel: meta read not found in block"
    j = s.index("{", s.index(TOOL_BLOCK_MARKER))
    p.write_text(s[:j] + mutated + s[j + len(block) :], encoding="utf-8")


def main() -> int:
    if len(sys.argv) < 2:
        print("UNKNOWN")
        return 2
    mode, path = sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else ""
    if not mode.startswith("--"):
        # 直接给文件路径 ⇒ 分类模式
        print(classify(mode))
        return 0
    if mode == "--mutate-agent":
        mutate_agent(path)
        return 0
    if mode == "--mutate-otel":
        mutate_otel(path)
        return 0
    print(classify(path))
    return 0


if __name__ == "__main__":
    sys.exit(main())
