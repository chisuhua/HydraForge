#!/usr/bin/env bash
set -euo pipefail
# ADR-0096 D4 / AC-E2-7：禁止 pdk_entry.cpp 用 0 伪装不可用（必须显式标注 precision=unavailable）
f="pdk/loop_agent/src/pdk_entry.cpp"
# 允许：同一行或相邻行含 tokens_used_precision=unavailable（显式四态标注）；禁止：裸 0 填充
python3 - "$f" <<'PY'
import re,sys,pathlib
p=pathlib.Path(sys.argv[1])
lines=p.read_text().splitlines()
bad=[]
for i,l in enumerate(lines):
    if re.search(r'"tokens_used"\s*[,=:]\s*0([^0-9]|$)', l):
        ctx = " ".join(lines[i:i+2])
        if 'tokens_used_precision' in ctx and 'unavailable' in ctx:
            continue
        bad.append((i+1,l.strip()))
if bad:
    print("FAIL: hardcoded tokens_used=0 fill found in "+sys.argv[1], file=sys.stderr)
    for ln,s in bad: print(f"{ln}:{s}", file=sys.stderr)
    sys.exit(1)
print("ok")
PY
