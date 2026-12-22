#pragma once

#include "agent/types.hpp"
#include "agent/llm_client.hpp"
#include <vector>
#include <string>
#include <functional>

namespace agent {

class AgentLoop {
public:
    using StepCallback = std::function<void(const std::string& event)>;

    explicit AgentLoop(LLMClient& client, int max_steps = 12);

    void clear_history();
    void set_system_prompt(const std::string& prompt);
    const TokenUsage& total_usage() const { return total_usage_; }
    const std::vector<Message>& history() const { return history_; }

    Result<std::string> run_turn(const std::string& user_input, StepCallback on_step = nullptr);

private:
    LLMClient& client_;
    int max_steps_;
    std::vector<Message> history_;
    TokenUsage total_usage_;
};

} // namespace agent
