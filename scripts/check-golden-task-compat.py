#!/usr/bin/env python3
# scripts/check-golden-task-compat.py
# 功能描述：Evidence Gate golden 任务集的**兼容性诊断**（ADR-0074 §D4.1）。
#
# 为什么需要它：ADR-0074 的 task_success 维度依赖 `lib/prompt/golden/*.json` 的
# `validation_rules`，而该字段是 **DSL 旧方言**（`## <domain>.<name>` + 节点字段行）的断言。
# 当前 parser 只认 `# AgenticDSL \`<path>\`` + fenced yaml + BEGIN/END 标记 ⇒ 两套方言不兼容。
# 本脚本把「哪些判据不可达」与「input 是否含推导期望值所需的信息」量化出来，
# 供 ADR / 审计引用；**不是门禁**（现状全量不可达，做成必绿守卫会长期红灯）。
#
# 用法：
#   python3 scripts/check-golden-task-compat.py
#   python3 scripts/check-golden-task-compat.py --responses /tmp/baseline-real.json
#   python3 scripts/check-golden-task-compat.py --strict   # 有问题时 exit 1
import argparse
import collections
import glob
import json
import sys


def rule_body(rule: str) -> str:
    return rule[2:] if len(rule) > 2 and rule[1] == ":" and rule[0] in "PS" else rule


def classify(rule: str) -> str:
    body = rule_body(rule)
    if rule.startswith("P:##") or body.startswith("##"):
        return "old_heading"       # 旧方言节点 heading
    if ":" in body:
        return "field_value"       # 旧方言节点字段行（`k: v`）
    if body == "->":
        return "old_arrow"         # 旧方言边标记
    return "bareword"              # 纯词/值 token


def scalar_values(expected: str) -> list:
    """从旧方言 expected_output 抽「值 token」（丢弃字段名与节点 heading）。"""
    out = []
    for line in (expected or "").splitlines():
        line = line.strip()
        if not line or line.startswith("##") or ":" not in line:
            continue
        value = line.split(":", 1)[1].strip().strip("[]")
        for tok in (t.strip() for t in value.split(",")):
            if len(tok) >= 2:
                out.append(tok)
    return out


def load_tasks(tasks_dir: str) -> dict:
    tasks = {}
    for f in sorted(glob.glob(tasks_dir + "/*.json")):
        d = json.load(open(f, encoding="utf-8"))
        tasks[d["task_id"]] = d
    return tasks


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--tasks-dir", default="lib/prompt/golden")
    ap.add_argument("--responses", default="",
                    help="可选 baseline JSON（measure-baseline.py 产物）；给出则实测命中率")
    ap.add_argument("--strict", action="store_true", help="发现问题时 exit 1")
    args = ap.parse_args()

    tasks = load_tasks(args.tasks_dir)
    if not tasks:
        print(f"ERROR: no golden tasks under {args.tasks_dir}", file=sys.stderr)
        return 2

    # ── 1. 判据分类 ────────────────────────────────────────────────
    cat_rules = collections.Counter()
    cat_tasks = collections.defaultdict(set)
    for tid, t in tasks.items():
        for r in t.get("validation_rules", []):
            c = classify(r)
            cat_rules[c] += 1
            cat_tasks[c].add(tid)

    total_rules = sum(cat_rules.values())
    print("== 1. 判据分类（旧方言占比）==")
    for c in ("old_heading", "field_value", "old_arrow", "bareword"):
        if cat_rules[c]:
            print(f"  {c:12} rules={cat_rules[c]:3d}  tasks={len(cat_tasks[c]):2d}")
    unreachable = cat_rules["old_heading"] + cat_rules["old_arrow"]
    print(f"  → 旧方言专项判据（heading/arrow，当前 parser 输出中不可达）: {unreachable}/{total_rules}")

    # ── 2. input 信息量：判据里的值 token 是否都在 input 中出现 ──────
    #    （旧方言的 expected_output 值 token 抽取已不适用 —— 新方言下那会把
    #      `graph_type` / `subgraph` / `/main/end` 这类结构行也算成"值"。）
    #    判据口径：`S:` 判据去掉结构白名单后，其余 token 必须出现在 input 中，
    #    否则模型无法从任务描述推出该值（= 判据不可达）。
    STRUCT_TOKENS = {"output_keys", "type", "tool_call", "assign", "end"}
    insufficient = []
    total_tokens = 0
    for tid, t in tasks.items():
        toks = [r[2:] for r in t.get("validation_rules", []) if r.startswith("S:")]
        toks = [x for x in toks if x not in STRUCT_TOKENS]
        total_tokens += len(toks)
        missing = [x for x in toks if x not in t.get("input", "")]
        if missing:
            insufficient.append((tid, len(missing), len(toks), missing))

    print()
    print("== 2. input 信息量（判据值 token 是否可从任务描述推出）==")
    print(f"  判据值 token 总数（已排除结构词）: {total_tokens}")
    print(f"  input 完全覆盖判据值 token 的任务: {len(tasks) - len(insufficient)}/{len(tasks)}")
    print(f"  input 覆盖不全的任务: {len(insufficient)}")
    for tid, m, n, miss in sorted(insufficient, key=lambda x: (-x[1], x[0]))[:10]:
        print(f"    {tid:12} 缺 {m}/{n}: {', '.join(miss[:4])}")

    # ── 3. 可选：实测命中率（需要模型原始响应）──────────────────────
    if args.responses:
        try:
            samples = json.load(open(args.responses, encoding="utf-8"))["samples"]
        except Exception as e:  # noqa: BLE001 - 诊断工具，直接报出
            print(f"WARN: cannot read responses: {e}", file=sys.stderr)
            return 2
        has_ok = sum(1 for s in samples if "output_keys" in (s.get("response") or ""))
        print()
        print("== 3. 实测（模型原始响应）==")
        print(f"  样本数: {len(samples)}")
        print(f"  含 output_keys 的样本: {has_ok}/{len(samples)}  "
              f"({has_ok / max(1, len(samples)):.3f})")
        if has_ok == 0:
            print("  → prompt 骨架未要求 output_keys，而 parser 对 tool_call/assign **强制**要求")
            print("    ⇒ 该批输出不可能满足任何字段级判据（task_success 恒 0 的直接原因）")

    # ── 结论 ──────────────────────────────────────────────────────
    problems = unreachable > 0 or len(insufficient) > 0
    print()
    if problems:
        print("结论: golden 任务集的判据是 **DSL 旧方言**，与当前 parser 输出不兼容；")
        print("      仅改 `P:`/`S:` 前缀**不够**（值 token 与 input 信息量同样不足）。")
        print("      详见 docs/audits/2026-12-11-golden-task-compat-diagnosis.md")
        print("      修复路径 A 已于 2026-12-11 落地（见 docs/audits/2026-12-11-execution-baseline-real-v2.md）。")
    else:
        print("结论: 判据与 input 信息量检查通过。")

    return 1 if (args.strict and problems) else 0


if __name__ == "__main__":
    sys.exit(main())
