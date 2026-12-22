#pragma once

#include <string>
#include <vector>
#include <optional>
#include <chrono>
#include <cstdint>

namespace agent {

enum class Role {
    System,
    User,
    Assistant,
    Tool
};

struct ToolCall {
    std::string id;
    std::string name;
    std::string arguments_json;
};

struct Message {
    Role role = Role::User;
    std::string content;
    std::string tool_call_id;
    std::string name;
    std::vector<ToolCall> tool_calls;
};

struct TokenUsage {
    std::uint64_t prompt_tokens = 0;
    std::uint64_t completion_tokens = 0;
    std::uint64_t total_tokens = 0;
    double cost_usd = 0.0;

    void add(const TokenUsage& other) {
        prompt_tokens += other.prompt_tokens;
        completion_tokens += other.completion_tokens;
        total_tokens += other.total_tokens;
        cost_usd += other.cost_usd;
    }
};

struct ProviderConfig {
    std::string name;
    std::string display_name;
    std::string base_url;
    std::string model;
    double input_price_per_1m = 0.0;
    double output_price_per_1m = 0.0;
    std::vector<std::string> keys;
};

struct AuthSession {
    std::string provider = "none"; // "none", "google", "apple"
    std::string email;
    std::string name;
    std::string access_token;
    bool is_signed_in() const {
        return provider != "none" && !email.empty();
    }
};

template <typename T>
struct Result {
    bool ok = false;
    T value{};
    std::string error;
    int status_code = 0;

    static Result<T> success(T val, int code = 200) {
        Result<T> r;
        r.ok = true;
        r.value = std::move(val);
        r.status_code = code;
        return r;
    }

    static Result<T> failure(std::string err, int code = 0) {
        Result<T> r;
        r.ok = false;
        r.error = std::move(err);
        r.status_code = code;
        return r;
    }
};

struct LLMResponse {
    Message message;
    TokenUsage usage;
    std::string finish_reason;
};

} // namespace agent
