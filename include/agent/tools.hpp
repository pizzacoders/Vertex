#pragma once

#include "agent/types.hpp"
#include <string>

namespace agent {

class Tools {
public:
    static Result<std::string> read_file(const std::string& path, int start_line = 1, int end_line = -1);
    static Result<std::string> write_file(const std::string& path, const std::string& content);
    static Result<std::string> run_shell(const std::string& command);
    static Result<std::string> grep(const std::string& pattern, const std::string& path = ".");

    static Result<std::string> execute_tool_call(const ToolCall& call);
};

} // namespace agent
