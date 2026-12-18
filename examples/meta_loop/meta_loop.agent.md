### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 30
  max_llm_calls: 8
  max_subgraph_depth: 4
  max_duration_sec: 120
# --- END AgenticDSL ---
```

### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
graph_type: subgraph
nodes:
  - id: start
    type: start
    next: ["/main/plan"]

  - id: plan
    type: assign
    assign:
      task: "call calculate(a=2, b=3, op=+) and emit a subgraph that calls it"
    next: ["/main/gen"]

  - id: gen
    type: generate_subgraph
    prompt_template: |
      Task: {{ task }}
      Available tools (hand-written list; the engine does not inject a tool schema yet):
        - calculate: evaluates a op b, where op is one of + - * /.
          arguments: a (number string), b (number string), op (operator string).
      Reply with exactly one AgenticDSL markdown block and nothing else.
      The block's heading line must be: ### AgenticDSL `/dynamic/llm_step`
      Below the heading, wrap the body in a yaml code fence (triple backticks,
      optionally followed by yaml). The body must start with the comment line
      # --- BEGIN AgenticDSL --- and end with the matching END comment
      (the same comment line with BEGIN replaced by END).
      Inside the body emit:
        graph_type: subgraph
        nodes:
          - {id: start, type: start, next: ["/dynamic/llm_step/calc"]}
          - {id: calc, type: tool_call, tool: calculate, arguments: {a: "2", b: "3", op: "+"}, output_keys: ["sum"], next: ["/dynamic/llm_step/done"]}
          - {id: done, type: assign, assign: {llm_generated: "yes"}}
      The calculate call must compute 2 + 3 and write its result to the key `sum`.
      Do not use any other tool and do not add other node types.
      Reply with plain text (no AgenticDSL heading) when the task is done.
    output_keys: ["generated_path"]
    next: ["/main/end"]

  - id: end
    type: end
# --- END AgenticDSL ---
```
