#include "agent/llm_client.hpp"
#include <nlohmann/json.hpp>
#include <curl/curl.h>
#include <stdexcept>

namespace agent {

using json = nlohmann::json;

namespace {

size_t write_callback(void* contents, size_t size, size_t nmemb, void* userp) {
    auto* str = static_cast<std::string*>(userp);
    str->append(static_cast<char*>(contents), size * nmemb);
    return size * nmemb;
}

std::string role_to_string(Role r) {
    switch (r) {
        case Role::System: return "system";
        case Role::User: return "user";
        case Role::Assistant: return "assistant";
        case Role::Tool: return "tool";
    }
    return "user";
}

json build_tools_schema() {
    return json::array({
        {
            {"type", "function"},
            {"function", {
                {"name", "read_file"},
                {"description", "Read the contents of a file from disk."},
                {"parameters", {
                    {"type", "object"},
                    {"properties", {
                        {"path", {{"type", "string"}, {"description", "Path to the file"}}},
                        {"start_line", {{"type", "integer"}, {"description", "Optional 1-based start line"}}},
                        {"end_line", {{"type", "integer"}, {"description", "Optional 1-based end line"}}}
                    }},
                    {"required", json::array({"path"})}
                }}
            }}
        },
        {
            {"type", "function"},
            {"function", {
                {"name", "write_file"},
                {"description", "Write or overwrite a file on disk."},
                {"parameters", {
                    {"type", "object"},
                    {"properties", {
                        {"path", {{"type", "string"}, {"description", "Path to the file"}}},
                        {"content", {{"type", "string"}, {"description", "Full content to write"}}}
                    }},
                    {"required", json::array({"path", "content"})}
                }}
            }}
        },
        {
            {"type", "function"},
            {"function", {
                {"name", "run_shell"},
                {"description", "Execute a shell command in the workspace."},
                {"parameters", {
                    {"type", "object"},
                    {"properties", {
                        {"command", {{"type", "string"}, {"description", "Shell command to execute"}}}
                    }},
                    {"required", json::array({"command"})}
                }}
            }}
        },
        {
            {"type", "function"},
            {"function", {
                {"name", "grep"},
                {"description", "Search for a text pattern in files."},
                {"parameters", {
                    {"type", "object"},
                    {"properties", {
                        {"pattern", {{"type", "string"}, {"description", "Text or regex pattern"}}},
                        {"path", {{"type", "string"}, {"description", "Directory or file path (default: .)"}}}
                    }},
                    {"required", json::array({"pattern"})}
                }}
            }}
        }
    });
}

} // namespace

LLMClient::LLMClient(ProviderConfig provider, KeyPool& key_pool)
    : provider_(std::move(provider)), key_pool_(key_pool) {}

void LLMClient::set_provider(ProviderConfig provider) {
    provider_ = std::move(provider);
}

Result<std::string> LLMClient::http_post(
    const std::string& url,
    const std::string& api_key,
    const std::string& body_json
) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        return Result<std::string>::failure("Failed to initialize libcurl", 0);
    }

    std::string response_body;
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    if (!api_key.empty()) {
        std::string auth = "Authorization: Bearer " + api_key;
        headers = curl_slist_append(headers, auth.c_str());
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body_json.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body_json.size()));
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 60L);

    CURLcode res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (res != CURLE_OK) {
        return Result<std::string>::failure(
            std::string("CURL error: ") + curl_easy_strerror(res),
            static_cast<int>(http_code)
        );
    }

    if (http_code < 200 || http_code >= 300) {
        return Result<std::string>::failure(
            "HTTP " + std::to_string(http_code) + ": " + response_body,
            static_cast<int>(http_code)
        );
    }

    return Result<std::string>::success(std::move(response_body), static_cast<int>(http_code));
}

Result<LLMResponse> LLMClient::chat_completion(
    const std::vector<Message>& messages,
    bool enable_tools,
    int max_retries
) {
    if (provider_.base_url.empty()) {
        return Result<LLMResponse>::failure("Provider base_url is empty");
    }

    std::string url = provider_.base_url;
    if (url.back() == '/') url.pop_back();
    url += "/chat/completions";

    json req_messages = json::array();
    for (const auto& m : messages) {
        json jm;
        jm["role"] = role_to_string(m.role);
        if (!m.content.empty() || m.tool_calls.empty()) {
            jm["content"] = m.content;
        }
        if (m.role == Role::Tool && !m.tool_call_id.empty()) {
            jm["tool_call_id"] = m.tool_call_id;
        }
        if (!m.name.empty()) {
            jm["name"] = m.name;
        }
        if (!m.tool_calls.empty()) {
            json tcs = json::array();
            for (const auto& tc : m.tool_calls) {
                tcs.push_back({
                    {"id", tc.id},
                    {"type", "function"},
                    {"function", {
                        {"name", tc.name},
                        {"arguments", tc.arguments_json}
                    }}
                });
            }
            jm["tool_calls"] = tcs;
        }
        req_messages.push_back(jm);
    }

    json payload = {
        {"model", provider_.model},
        {"messages", req_messages}
    };
    if (enable_tools) {
        payload["tools"] = build_tools_schema();
    }

    std::string body = payload.dump();
    std::string last_error = "No API keys available in pool";

    int attempts = std::max(1, max_retries);
    for (int attempt = 0; attempt < attempts; ++attempt) {
        auto key_opt = key_pool_.acquire_key();
        if (!key_opt.has_value()) {
            return Result<LLMResponse>::failure("All API keys are in cooldown or missing. Add a key in Settings.");
        }
        const std::string& key = *key_opt;

        auto http_res = http_post(url, key, body);
        if (!http_res.ok) {
            last_error = http_res.error;
            bool cooldown = (http_res.status_code == 429 || http_res.status_code >= 500 || http_res.status_code == 401);
            key_pool_.report_failure(key, cooldown);
            continue;
        }

        key_pool_.report_success(key);

        try {
            json resp = json::parse(http_res.value);
            LLMResponse out;

            if (resp.contains("usage") && resp["usage"].is_object()) {
                const auto& u = resp["usage"];
                out.usage.prompt_tokens = u.value("prompt_tokens", 0ULL);
                out.usage.completion_tokens = u.value("completion_tokens", 0ULL);
                out.usage.total_tokens = u.value("total_tokens", out.usage.prompt_tokens + out.usage.completion_tokens);

                double in_cost = (static_cast<double>(out.usage.prompt_tokens) / 1'000'000.0) * provider_.input_price_per_1m;
                double out_cost = (static_cast<double>(out.usage.completion_tokens) / 1'000'000.0) * provider_.output_price_per_1m;
                out.usage.cost_usd = in_cost + out_cost;
            }

            if (!resp.contains("choices") || !resp["choices"].is_array() || resp["choices"].empty()) {
                return Result<LLMResponse>::failure("Invalid LLM response: missing choices");
            }

            const auto& choice = resp["choices"][0];
            out.finish_reason = choice.value("finish_reason", "");
            const auto& msg = choice["message"];

            out.message.role = Role::Assistant;
            if (msg.contains("content") && msg["content"].is_string()) {
                out.message.content = msg["content"].get<std::string>();
            }
            if (msg.contains("tool_calls") && msg["tool_calls"].is_array()) {
                for (const auto& tc : msg["tool_calls"]) {
                    ToolCall call;
                    call.id = tc.value("id", "");
                    if (tc.contains("function")) {
                        call.name = tc["function"].value("name", "");
                        call.arguments_json = tc["function"].value("arguments", "{}");
                    }
                    out.message.tool_calls.push_back(std::move(call));
                }
            }

            return Result<LLMResponse>::success(std::move(out), http_res.status_code);
        } catch (const std::exception& e) {
            return Result<LLMResponse>::failure(std::string("JSON parse error: ") + e.what());
        }
    }

    return Result<LLMResponse>::failure("Request failed after retries: " + last_error);
}

} // namespace agent
