### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 40
  max_llm_calls: 6
  max_subgraph_depth: 3
  max_duration_sec: 120
# --- END AgenticDSL ---
```

### AgenticDSL `/main`
```yaml
# --- BEGIN AgenticDSL ---
name: meta-loop
version: "0.1.0"
graph_type: subgraph
nodes:
  - id: start
    type: start
    next: [/main/gen]
  - id: gen
    type: generate_subgraph
    prompt_template: |
      Task: {{ user_input }}
      Additional context (JSON): {{ context }}
      Available tools (injected by the engine as JSON: name / description / input_schema):
      {{ available_tools }}
      Remaining budget: {{ remaining_budget }}
      Reply with exactly one AgenticDSL markdown block and nothing else.
      The block's heading line must be: ### AgenticDSL `/dynamic/meta_step`
      Below the heading, wrap the body in a yaml code fence (triple backticks,
      optionally followed by yaml). The body must start with the comment line
      # --- BEGIN AgenticDSL --- and end with the matching END comment
      (the same comment line with BEGIN replaced by END).
      Inside the body emit graph_type: subgraph and nodes whose paths are under
      /dynamic/meta_step/** (reachable from /dynamic/meta_step/start), using only
      tools listed in Available tools above.
      Reply with plain text (no AgenticDSL heading) when the task is done.
    output_keys: ["paths"]
    next: [/main/end]
  - id: end
    type: end
    termination_mode: hard
# --- END AgenticDSL ---
```
