### AgenticDSL `/__meta__`
```yaml
# --- BEGIN AgenticDSL ---
execution_budget:
  max_nodes: 30
  max_llm_calls: 8
  max_subgraph_depth: 4
  max_duration_sec: 60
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
      task: "decompose a task into a small DAG with the meta-loop"
    next: ["/main/gen"]

  - id: gen
    type: generate_subgraph
    prompt_template: |
      You are designing one workflow step as an AgenticDSL subgraph.
      Task: {{ task }}

      Reply with exactly one AgenticDSL block:
        - a heading line: ### AgenticDSL `/dynamic/<unique-id>`
        - a yaml code fence whose body is delimited by the AgenticDSL BEGIN/END
          comment lines and contains graph_type: subgraph plus a nodes list.

      Use a fresh /dynamic/<unique-id> path each round.
      Reply with plain text (no AgenticDSL heading) when the task is done.
    output_keys: ["generated_path"]
    next: ["/main/end"]

  - id: end
    type: end
# --- END AgenticDSL ---
```
