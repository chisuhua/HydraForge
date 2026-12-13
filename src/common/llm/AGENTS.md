# llm 模块

**Generated:** 2026-05-11

## OVERVIEW
llama.cpp 封装，提供 LLM 生成能力。

## WHERE TO LOOK
| Task | Location |
|------|----------|
| 主适配器 | `llama_adapter.cpp/h` - generate() |
| LLM 工具封装 | `llama_tool.cpp/h` - ILLMTool 实现 |
| 参数结构 | `llm_tool.h` - LLMParams / LLMResult |

## CONFIG (LlamaAdapter::Config)
```cpp
struct Config {
    std::string model_path;
    int n_ctx = 2048;
    int n_threads = 4;
    float temperature = 0.7f;
    float min_p = 0.05f;
    int n_predict = 512;
};
```

## ANTI-PATTERNS
- 不要直接调用 llama C API，使用 LlamaAdapter
- 不要在 generate() 外持有 llama_token 向量（生命周期）

## CLOUD ADAPTER 陷阱（2026-12-13 实测补充）

> 本节记录**已实测**的坑，不是推测。每条都附排障代价 —— 读它能省掉同样的代价。

### 1. `LLMConfig::api_url` 只放 scheme+host，**绝不带 path**

`httplib::Client(scheme_host_port)` 只保留 scheme/host/port，**静默丢弃 URL 的 path 部分**
（`external/cpp-httplib/httplib.h:17078-17115`）。⇒ 全部路径（含 `/v1` 前缀）必须写进
`LLMConfig::api_endpoint`。

- **踩坑实录**：`api_url="https://host/inference/go/openai/v1"` + `api_endpoint="/chat/completions"`
  ⇒ 实际请求 `https://host/chat/completions` ⇒ **HTTP 405**，且**零提示**。识别它花了 3 轮
  （先怀疑网关、再怀疑产品，最后才读 httplib 源码）。
- **现行防护**：`cloud_adapter.cpp::warn_if_api_url_has_path()` 在构造 / `update_config` 时
  WARN；`tests/test_cloud_custom_headers.cpp` 有 3 条守卫锁死该行为（httplib 若改成保留 path
  会变红并提示更新诊断）。
- **历史**：`api_url` 默认值曾是 `"https://api.openai.com/v1"`，靠 `api_endpoint` 默认值也带
  `/v1` 才碰巧正确 —— 隐式巧合，已于 2026-12-13 修正为不带 path。

### 2. 不要往请求头里塞 `Content-Type`

`httplib` 的 `Post(headers, body, content_type)` 会用 `content_type` 参数自己写一条
`Content-Type`。若 `headers` 里再带一条 ⇒ 请求发出**两条**同名头 ⇒ DeepSeek 返回
**HTTP 415** `Expected request with Content-Type: application/json`
（2026-11-28 实测：单条 → 402 能解析 body；两条 → 415）。

`build_headers()` 已显式排除自定义通道里的 `Content-Type`，别绕过去。

### 3. 第三方 OpenAI 兼容网关的额外请求头

有些网关必须带额外头才能放行（例：opencode 网关要求 `x-opencode-session`，缺失 ⇒
**HTTP 400 MissingSessionID**；默认 Python UA ⇒ **Cloudflare 403 code 1010**）。
`LLMConfig::custom_headers` / `custom_headers_env` 是唯一通道（`CloudLLMAdapter` 无
User-Agent 字段）。语义见 `llm_config.h` 的字段注释 + 守卫
`tests/test_cloud_custom_headers.cpp`（7 cases / 22 assertions）。
