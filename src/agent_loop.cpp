#include "agent/agent_loop.hpp"
#include "agent/tools.hpp"

namespace agent {

AgentLoop::AgentLoop(LLMClient& client, int max_steps)
    : client_(client), max_steps_(max_steps) {
    set_system_prompt(
        "You are Vertex, a concise and capable AI coding assistant running in the user's terminal. "
        "You have access to tools: read_file, write_file, run_shell, and grep. "
        "Use them when needed to inspect or modify the workspace. Always respond in English."
    );
}

void AgentLoop::clear_history() {
    Message sys;
    if (!history_.empty() && history_[0].role == Role::System) {
        sys = history_[0];
        history_.clear();
        history_.push_back(std::move(sys));
    } else {
        history_.clear();
    }
}

void AgentLoop::set_system_prompt(const std::string& prompt) {
    if (!history_.empty() && history_[0].role == Role::System) {
        history_[0].content = prompt;
    } else {
        history_.insert(history_.begin(), Message{Role::System, prompt, "", "", {}});
    }
}

Result<std::string> AgentLoop::run_turn(const std::string& user_input, StepCallback on_step) {
    history_.push_back(Message{Role::User, user_input, "", "", {}});

    for (int step = 0; step < max_steps_; ++step) {
        if (on_step) {
            on_step("Thinking (step " + std::to_string(step + 1) + ")...");
        }

        auto res = client_.chat_completion(history_, true);
        if (!res.ok) {
            return Result<std::string>::failure(res.error, res.status_code);
        }

        total_usage_.add(res.value.usage);
        history_.push_back(res.value.message);

        if (res.value.message.tool_calls.empty()) {
            return Result<std::string>::success(res.value.message.content);
        }

        for (const auto& tc : res.value.message.tool_calls) {
            if (on_step) {
                on_step("Running tool: " + tc.name);
            }
            auto tool_res = Tools::execute_tool_call(tc);
            std::string tool_output = tool_res.ok ? tool_res.value : ("Error: " + tool_res.error);

            Message tool_msg;
            tool_msg.role = Role::Tool;
            tool_msg.tool_call_id = tc.id;
            tool_msg.name = tc.name;
            tool_msg.content = tool_output;
            history_.push_back(std::move(tool_msg));
        }
    }

    return Result<std::string>::failure("Reached maximum agent steps (" + std::to_string(max_steps_) + ").");
}

} // namespace agent
