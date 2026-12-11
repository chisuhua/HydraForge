#!/usr/bin/env python3
# scripts/measure-baseline.py
# Phase 7a baseline retest measurement entry (per OpenSpec phase-7a-baseline-retest-v2)
# Decision 7: --concurrency N (default 3) parallel model calls
# Decision 8: baseline.json schema aligned with tools/baseline/measure_prompt_baseline.py
# Metis H6: fixtures 独立 (scripts/fixtures/baseline_responses.json), 不反向依赖测试

import argparse
import concurrent.futures
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
import uuid
from datetime import datetime, timezone
from pathlib import Path


def load_golden_tasks(tasks_dir: Path) -> list:
    """加载 lib/prompt/golden/*.json 任务列表 (per Oracle B1 修复, 复用既有 JSON)"""
    tasks = []
    for f in sorted(tasks_dir.glob("*.json")):
        with open(f, "r", encoding="utf-8") as fp:
            tasks.append({"task_id": f.stem, "data": json.load(fp)})
    return tasks


def load_mock_responses(fixtures_path: Path) -> dict:
    """加载确定性 mock 响应 fixture (per Metis H6)"""
    if not fixtures_path.exists():
        return {}
    with open(fixtures_path, "r", encoding="utf-8") as fp:
        return json.load(fp)


def mock_call_model(model: str, task_id: str, fixtures: dict) -> dict:
    """mock mode: 从 fixtures 读取确定性响应; real mode: 暂为 stub (per Metis F4)"""
    key = f"{model}:{task_id}"
    if key in fixtures:
        return fixtures[key]
    # 默认 mock: 95% parse_valid + 80% L1/L2/L3 (覆盖 PASS 场景)
    return {
        "response": f"mock response for {key}",
        "parse_valid": True,
        "task_success": {"L1": True, "L2": True, "L3": True},
    }


# ── real mode: OpenAI-compatible client（change 2026-12-10-evidence-gate-real-3model-baseline）──
#
# 两个必需的请求头（2026-12-10 实测，缺任一即失败）：
#   · User-Agent 必须**不是** Python 默认 UA —— 否则 Cloudflare 回 403 error code 1010
#   · x-opencode-session —— 否则 400 {"type":"MissingSessionID"}
EVAL_BASE_URL = os.environ.get("EVAL_BASE_URL", "https://opencode.ai/inference/go/openai/v1").rstrip("/")
EVAL_KEY_ENV = "OPENCODE_GO_KEY"
EVAL_TIMEOUT = float(os.environ.get("EVAL_TIMEOUT", "120"))
EVAL_MAX_TOKENS = int(os.environ.get("EVAL_MAX_TOKENS", "3000"))

# AgenticDSL 的合法节点类型（NodeType 枚举）。写进 prompt 是为了让「格式正确但 type 无效」
# 不被误记成模型能力问题 —— 那是 prompt 没给约束。
VALID_NODE_TYPES = [
    "start", "end", "assign", "dsl_call", "tool_call", "resource",
    "fork", "join", "generate_subgraph", "assert", "yield",
]

# ── prompt 版本 → 模板（ADR-0074 D3：prompt 版本是被测变量，换版本 = 换被测对象）──
#  · `format-only`：2026-12-10 baseline 用的版本（只约束结构行，**不给节点字段**）
#  · `v1_schema`  ：2026-12-11 起（补每类节点的必需字段清单 + 要求把任务参数写进 arguments）
PROMPT_TEMPLATE_FORMAT_ONLY = """你是 AgenticDSL 生成器。你的输出**必须**逐字包含下面 5 个结构行，缺一行即视为无效：

  第 1 行（fenced block **之外**）：# AgenticDSL `/main`
  然后是 fenced yaml 块，块内第 1 行： # --- BEGIN AgenticDSL ---
  块内：graph_type: subgraph 与 nodes: 列表
  块内**最后一行**： # --- END AgenticDSL ---
  最后关闭 fenced 块

完整骨架（把 `<...>` 换成实际内容，其余**逐字保留**）：

# AgenticDSL `/main`

```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - id: <节点名>
    type: <类型>
    next: ["/main/end"]
  - id: end_node
    type: end
# --- END AgenticDSL ---
```

约束：
- `type` MUST 取自：{types}
- 至少 2 个节点（含一个 `end`）
- 除上述骨架外不要输出任何文字、解释或额外段落

任务：{task}"""

PROMPT_TEMPLATE_SCHEMA = """你是 AgenticDSL 生成器。输出必须严格是下述结构，**逐字保留**结构行：

# AgenticDSL `/main`

```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - id: <节点名>
    type: <类型>
    next: ["/main/end"]
  - id: end_node
    type: end
# --- END AgenticDSL ---
```

各节点类型的**必需字段**：
- tool_call: `tool`、`arguments`、`output_keys`
- assign: `assign`
- assert: `condition`
- resource: `resource_type`、`uri`
- dsl_call / llm_call: `prompt_template`、`output_keys`
- generate_subgraph: `prompt_template`、`output_keys`
- fork: `branches`
- join: `wait_for`
- start / end / yield: 无

约束：
- `type` MUST 取自：{types}
- 至少 2 个节点（含一个 `end`）
- tool_call **必须**写 `output_keys`
- 把任务里出现的**具体参数值**（数字、路径、模型名、标识符）逐字写进 `arguments`
- 只输出上述内容，不要解释

任务：{task}"""

PROMPT_TEMPLATES = {
    "format-only": PROMPT_TEMPLATE_FORMAT_ONLY,
    "v1_schema": PROMPT_TEMPLATE_SCHEMA,
}


def _http_chat(model: str, content: str) -> dict:
    """单次 /chat/completions 调用。返回 {text, usage, error}（**不抛** —— 调用方要分类）。"""
    key = os.environ.get(EVAL_KEY_ENV)
    if not key:
        return {"text": "", "usage": {}, "error": f"missing_env:{EVAL_KEY_ENV}"}
    body = json.dumps({
        "model": model,
        "messages": [{"role": "user", "content": content}],
        "temperature": 0,  # 可复现；⚠️ 推理模型不保证完全确定 ⇒ 结论里要写明「单次采样」
        "max_tokens": EVAL_MAX_TOKENS,
    }).encode()
    req = urllib.request.Request(
        EVAL_BASE_URL + "/chat/completions", data=body,
        headers={
            "Authorization": f"Bearer {key}",
            "Content-Type": "application/json",
            "User-Agent": "opencode/1.0",              # 必需（见上）
            "x-opencode-session": str(uuid.uuid4()),   # 必需（见上）
        })
    last = ""
    for attempt in range(3):  # 只对 429/5xx/超时重试；4xx 配置类错误不重试
        try:
            with urllib.request.urlopen(req, timeout=EVAL_TIMEOUT) as r:
                d = json.load(r)
            msg = (d.get("choices") or [{}])[0].get("message") or {}
            return {"text": msg.get("content") or "", "usage": d.get("usage") or {}, "error": ""}
        except urllib.error.HTTPError as e:
            body_txt = e.read()[:200].decode(errors="replace")
            last = f"http_{e.code}:{body_txt}"
            if e.code == 429 or e.code >= 500:
                time.sleep(1 + attempt)
                continue
            return {"text": "", "usage": {}, "error": last}
        except Exception as e:  # 超时 / 网络
            last = f"{type(e).__name__}:{e}"
            time.sleep(1 + attempt)
    return {"text": "", "usage": {}, "error": last}


def call_model_real(model: str, task: dict, prompt_version: str) -> dict:
    """real mode：一次调用。返回 {response, api_error, usage}（判定在后续阶段做）。"""
    tpl = PROMPT_TEMPLATES.get(prompt_version)
    if tpl is None:
        # 不静默降级：未知版本意味着"以为测了 A 实际测了 B"
        raise ValueError(
            f"unknown prompt version '{prompt_version}', known: {sorted(PROMPT_TEMPLATES)}")
    content = tpl.format(
        types=", ".join(f"`{t}`" for t in VALID_NODE_TYPES),
        task=task["data"].get("input", ""),
    )
    r = _http_chat(model, content)
    return {"response": r["text"], "api_error": r["error"], "usage": r["usage"]}


def measure_sample(model: str, task: dict, dimension: str, prompt_version: str,
                   mode: str, fixtures: dict) -> dict:
    """测量单个 (model, task, dimension, prompt_version) 样本"""
    if mode == "mock":
        result = mock_call_model(model, task["task_id"], fixtures)
        return {
            "model": model,
            "task_id": task["task_id"],
            "difficulty": str(task["data"].get("difficulty", "L1")).upper(),
            "dimension": dimension,
            "prompt_version": prompt_version,
            "parse_valid": result.get("parse_valid", False),
            "task_success": result.get("task_success", {}),
            "response": result.get("response", ""),
        }

    # real mode：只取原始响应；parse_valid / task_success 在批量阶段统一判定
    # （必须先有全部文本才能一次性交给 parse_valid_probe，避免每样本起进程）
    r = call_model_real(model, task, prompt_version)
    return {
        "model": model,
        "task_id": task["task_id"],
        "dimension": dimension,
        "prompt_version": prompt_version,
        "parse_valid": False,          # 占位，批量阶段覆盖
        "task_success": {"L1": False, "L2": False, "L3": False},
        "response": r["response"],
        "api_error": r.get("api_error", ""),
        "usage": r.get("usage", {}),
        "failure_class": "pending",
    }


def _probe_binary() -> Path:
    """定位 parse_valid_probe（构建目录可配）"""
    candidates = [
        Path(os.environ.get("EVAL_PROBE_BIN", "")) if os.environ.get("EVAL_PROBE_BIN") else None,
        Path("build-test/tests/parse_valid_probe"),
        Path("build/tests/parse_valid_probe"),
        Path(__file__).resolve().parent.parent / "build-test/tests/parse_valid_probe",
    ]
    for c in candidates:
        if c and c.exists():
            return c
    raise FileNotFoundError(
        "parse_valid_probe not found — build it first: "
        "cmake --build build-test --target parse_valid_probe")


def judge_parse_valid(samples: list) -> None:
    """批量调 parse_valid_probe（用项目自己的 MarkdownParser）填 parse_valid"""
    todo = [s for s in samples if not s.get("api_error")]
    if not todo:
        return
    probe = _probe_binary()
    payload = "".join(
        json.dumps({"id": f"{i}", "text": s["response"]}, ensure_ascii=False) + "\n"
        for i, s in enumerate(todo))
    out = subprocess.run([str(probe)], input=payload, capture_output=True, text=True, timeout=600)
    if out.returncode != 0:
        raise RuntimeError(f"parse_valid_probe failed rc={out.returncode}: {out.stderr[:300]}")
    verdicts = {}
    for line in out.stdout.splitlines():
        if not line.strip():
            continue
        d = json.loads(line)
        verdicts[d["id"]] = d
    for i, s in enumerate(todo):
        v = verdicts.get(str(i), {})
        s["parse_valid"] = bool(v.get("parse_valid"))
        s["parse_error"] = v.get("error", "")
        s["node_count"] = v.get("node_count", 0)


def check_validation_rules(text: str, rules: list) -> tuple:
    """`P:` = 必须出现的结构标记；`S:` = 必须包含的子串。返回 (ok, missing)"""
    missing = []
    for r in rules:
        if r[:2] in ("P:", "S:") and r[2:] not in text:
            missing.append(r)
    return (not missing), missing


def judge_task_success(samples: list, tasks_by_id: dict) -> None:
    """按 golden task 的 validation_rules 判 task_success（按 difficulty 分组 L1/L2/L3）"""
    for s in samples:
        t = tasks_by_id.get(s["task_id"])
        if not t:
            continue
        ok, missing = check_validation_rules(s["response"], t.get("validation_rules", []))
        lvl = str(t.get("difficulty", "L1")).upper()
        s["task_success"] = {"L1": False, "L2": False, "L3": False}
        if lvl in s["task_success"]:
            s["task_success"][lvl] = ok
        s["difficulty"] = lvl          # 聚合按难度分档时要用（分母必须是**该档**样本数）
        s["rules_missing"] = missing


def classify_failures(samples: list) -> None:
    """三类分开计数：api_error / parse_error / rules_missing（**不得**合并）"""
    for s in samples:
        if s.get("api_error"):
            s["failure_class"] = "api_error"
        elif not s.get("parse_valid"):
            s["failure_class"] = "parse_error"
        elif not any(s.get("task_success", {}).values()):
            s["failure_class"] = "rules_missing"
        else:
            s["failure_class"] = "ok"


def aggregate_results(samples: list, models: list) -> dict:
    """聚合 samples → baseline.json (per Decision 8 schema 对齐)"""
    n = len(samples)
    parse_valid_count = sum(1 for s in samples if s["parse_valid"])
    parse_valid = parse_valid_count / n if n > 0 else 0.0

    # per-model task_success L1/L2/L3 平均
    llms_stats = {}
    for model in models:
        model_samples = [s for s in samples if s["model"] == model]
        if not model_samples:
            llms_stats[model] = {"parse_valid": 0.0, "task_success": {"L1": 0.0, "L2": 0.0, "L3": 0.0}}
            continue
        mpv = sum(1 for s in model_samples if s["parse_valid"]) / len(model_samples)
        # ⚠️ 分母必须是**该难度档**的样本数（此前除以全部样本数 ⇒ L1/L2/L3 被整体压低，
        #    例如 16 个 L1 任务全过仍只显示 16/54 = 0.296。2026-12-11 发现并修复。）
        def _rate(lvl: str) -> float:
            subset = [s for s in model_samples if s.get("difficulty") == lvl]
            if not subset:
                return 0.0
            return sum(1 for s in subset if s.get("task_success", {}).get(lvl, False)) / len(subset)

        ml1, ml2, ml3 = _rate("L1"), _rate("L2"), _rate("L3")
        llms_stats[model] = {
            "parse_valid": mpv,
            "task_success": {"L1": ml1, "L2": ml2, "L3": ml3},
        }

    # 3-model avg
    avg_parse = sum(s["parse_valid"] for s in llms_stats.values()) / len(llms_stats) if llms_stats else 0.0
    avg_l1 = sum(s["task_success"]["L1"] for s in llms_stats.values()) / len(llms_stats) if llms_stats else 0.0
    avg_l2 = sum(s["task_success"]["L2"] for s in llms_stats.values()) / len(llms_stats) if llms_stats else 0.0
    avg_l3 = sum(s["task_success"]["L3"] for s in llms_stats.values()) / len(llms_stats) if llms_stats else 0.0

    # ⚠️ 口径：api_error 样本**不进** parse_valid 的分母（否则网络抖动会被读成模型能力）
    judged = [s for s in samples if not s.get("api_error")]
    api_err = len(samples) - len(judged)
    if judged:
        parse_valid = sum(1 for s in judged if s["parse_valid"]) / len(judged)
    cost_tokens = {"prompt": 0, "completion": 0}
    for s in samples:
        u = s.get("usage") or {}
        cost_tokens["prompt"] += int(u.get("prompt_tokens", 0) or 0)
        cost_tokens["completion"] += int(u.get("completion_tokens", 0) or 0)

    return {
        "baseline_id": f"baseline-real-{datetime.now(timezone.utc).strftime('%Y-%m-%d')}",
        "api_errors": api_err,
        "judged_samples": len(judged),
        "cost_tokens": cost_tokens,
        "endpoint": EVAL_BASE_URL,
        "key_env": EVAL_KEY_ENV,
        "golden_tasks": len(set(s["task_id"] for s in samples)),
        "mock_mode": False,  # 由调用方覆盖 (mock mode 设为 true)
        "llms": llms_stats,  # per Decision 8: 复用字段 llms (非 models)
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "summary": {
            "samples": n,
            "avg_parse_valid": avg_parse,
            "avg_task_success": {"L1": avg_l1, "L2": avg_l2, "L3": avg_l3},
        },
    }


def check_env(models: list, mode: str) -> int:
    """per spec: --check-env 模式验证 API 可达性（每模型一次最小请求）"""
    if mode == "mock":
        print(f"[check-env] mock mode, skipping API reachability for {models}")
        return 0
    print(f"[check-env] real mode: {len(models)} models @ {EVAL_BASE_URL} (key env: {EVAL_KEY_ENV})")
    bad = 0
    for m in models:
        r = _http_chat(m, "reply exactly: OK")
        if r["error"]:
            print(f"  ✗ {m}: {r['error']}")
            bad += 1
        else:
            print(f"  ✓ {m}: {r['text'].strip()[:20]!r}")
    if bad:
        print(f"[check-env] {bad}/{len(models)} unreachable", file=sys.stderr)
        return 1
    print("[check-env] all reachable")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Phase 7a baseline measurement (per ADR-0074 D5 v2 semantics)"
    )
    parser.add_argument("--models", help="CSV of model names")
    parser.add_argument("--mode", choices=["real", "mock"], default="mock",
                        help="real | mock (default: mock)")
    parser.add_argument("--prompts", help="CSV of prompt versions (known: format-only,v1_schema)")
    parser.add_argument("--dimensions", help="CSV of eval dimensions (e.g. structured,tool_call,error_recovery,long_context)")
    parser.add_argument("--tasks-dir", type=Path,
                        help="Directory of golden task JSONs (default: lib/prompt/golden/)")
    parser.add_argument("--output", type=Path, help="Output JSON file path")
    parser.add_argument("--concurrency", type=int, default=3,
                        help="Parallel model call count (default: 3 per Decision 7)")
    parser.add_argument("--check-env", action="store_true",
                        help="Check model API reachability and exit")
    parser.add_argument("--fixtures", type=Path,
                        default=Path(__file__).parent / "fixtures" / "baseline_responses.json",
                        help="Mock fixtures path (per Metis H6)")
    args = parser.parse_args()

    # --check-env 模式
    if args.check_env:
        if not args.models:
            print("ERROR: --models required for --check-env", file=sys.stderr)
            return 2
        models = [m.strip() for m in args.models.split(",")]
        return check_env(models, args.mode)

    # 必填参数校验
    if not all([args.models, args.tasks_dir, args.output]):
        print("ERROR: --models, --tasks-dir, --output required (or use --check-env)", file=sys.stderr)
        return 2

    models = [m.strip() for m in args.models.split(",")]
    dimensions = [d.strip() for d in (args.dimensions or "structured,tool_call,error_recovery,long_context").split(",")]
    prompt_versions = [p.strip() for p in (args.prompts or "v1_schema").split(",")]
    unknown = [p for p in prompt_versions if p not in PROMPT_TEMPLATES]
    if unknown:
        print(f"ERROR: unknown prompt version(s): {unknown}; known: {sorted(PROMPT_TEMPLATES)}",
              file=sys.stderr)
        return 2

    # 加载 golden tasks
    if not args.tasks_dir.exists():
        print(f"ERROR: tasks dir not found: {args.tasks_dir}", file=sys.stderr)
        return 2
    tasks = load_golden_tasks(args.tasks_dir)
    if not tasks:
        print(f"ERROR: no golden tasks found in {args.tasks_dir}", file=sys.stderr)
        return 2

    # 加载 fixtures (mock mode)
    fixtures = {}
    if args.mode == "mock":
        fixtures = load_mock_responses(args.fixtures)

    # 生成 samples
    samples = []
    jobs = []
    if args.mode == "mock":
        for model in models:
            for task in tasks:
                for dim in dimensions:
                    for pv in prompt_versions:
                        jobs.append((model, task, dim, pv))
    else:
        # real 模式：每 (model, task) **只调用一次** —— `call_model_real` 不接 dimension/prompt，
        # 按 dim×pv 展开会产生 N 倍冗余请求（默认 4×3=12 倍）。dimension/prompt 降为**标签**，
        # 覆盖面收窄的事实必须写进决议（design D5）。
        for model in models:
            for task in tasks:
                jobs.append((model, task, dimensions[0], prompt_versions[0]))

    # Decision 7: concurrent model calls
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.concurrency) as executor:
        future_to_job = {
            executor.submit(measure_sample, model, task, dim, pv, args.mode, fixtures): (model, task, dim, pv)
            for (model, task, dim, pv) in jobs
        }
        for future in concurrent.futures.as_completed(future_to_job):
            try:
                samples.append(future.result())
            except Exception as exc:
                model, task, dim, pv = future_to_job[future]
                samples.append({
                    "model": model,
                    "task_id": task["task_id"],
                    "dimension": dim,
                    "prompt_version": pv,
                    "parse_valid": False,
                    "task_success": {"L1": False, "L2": False, "L3": False},
                    "error": str(exc),
                })

    # real 模式：批量判定（parse_valid 用项目自己的 parser；task_success 按 validation_rules）
    if args.mode == "real":
        tasks_by_id = {t["task_id"]: t["data"] for t in tasks}
        judge_parse_valid(samples)
        judge_task_success(samples, tasks_by_id)
        classify_failures(samples)
        api_errors = sum(1 for x in samples if x.get("api_error"))
        if api_errors:
            print(f"[measure-baseline] WARNING: {api_errors} api_error sample(s) — "
                  f"they are NOT counted as parse failures (see failure_class)", file=sys.stderr)

    # 聚合 + 输出 (per Decision 8 schema)
    output = aggregate_results(samples, models)
    output["mock_mode"] = (args.mode == "mock")
    output["samples"] = samples  # 全量 samples (供 evidence-gate 决策)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with open(args.output, "w", encoding="utf-8") as fp:
        json.dump(output, fp, indent=2, ensure_ascii=False)

    # 摘要打印
    s = output["summary"]
    print(f"[measure-baseline] samples={s['samples']} avg_parse={s['avg_parse_valid']:.3f} "
          f"L1={s['avg_task_success']['L1']:.3f} L2={s['avg_task_success']['L2']:.3f} "
          f"L3={s['avg_task_success']['L3']:.3f} → {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
