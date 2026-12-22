#include "agent/tools.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <cstdio>
#include <array>
#include <algorithm>

namespace agent {

using json = nlohmann::json;
namespace fs = std::filesystem;

Result<std::string> Tools::read_file(const std::string& path, int start_line, int end_line) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return Result<std::string>::failure("Cannot open file: " + path);
    }

    std::ostringstream oss;
    std::string line;
    int current = 1;
    while (std::getline(ifs, line)) {
        if (current >= start_line && (end_line < 0 || current <= end_line)) {
            oss << current << ": " << line << "\n";
        }
        if (end_line > 0 && current > end_line) break;
        current++;
    }
    return Result<std::string>::success(oss.str());
}

Result<std::string> Tools::write_file(const std::string& path, const std::string& content) {
    try {
        fs::path p(path);
        if (p.has_parent_path()) {
            fs::create_directories(p.parent_path());
        }
        std::ofstream ofs(path, std::ios::trunc);
        if (!ofs.is_open()) {
            return Result<std::string>::failure("Cannot write file: " + path);
        }
        ofs << content;
        return Result<std::string>::success("Successfully wrote " + std::to_string(content.size()) + " bytes to " + path);
    } catch (const std::exception& e) {
        return Result<std::string>::failure(std::string("write_file error: ") + e.what());
    }
}

Result<std::string> Tools::run_shell(const std::string& command) {
    // Basic safety guard against catastrophic commands
    if (command.find("rm -rf /") != std::string::npos || command.find("mkfs") != std::string::npos) {
        return Result<std::string>::failure("Blocked potentially destructive command.");
    }

    std::string full_cmd = command + " 2>&1";
    FILE* pipe = popen(full_cmd.c_str(), "r");
    if (!pipe) {
        return Result<std::string>::failure("Failed to spawn shell command.");
    }

    std::array<char, 4096> buffer{};
    std::string output;
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        output += buffer.data();
        if (output.size() > 32768) {
            output += "\n... [output truncated at 32KB] ...";
            break;
        }
    }

    int rc = pclose(pipe);
    int exit_code = WEXITSTATUS(rc);
    if (exit_code != 0) {
        return Result<std::string>::success(
            "Exit code: " + std::to_string(exit_code) + "\n" + output,
            exit_code
        );
    }
    return Result<std::string>::success(output.empty() ? "(no output)" : output, 0);
}

Result<std::string> Tools::grep(const std::string& pattern, const std::string& path) {
    std::string cmd = "grep -rn --exclude-dir=build --exclude-dir=.git \"" + pattern + "\" \"" + path + "\" | head -n 50";
    return run_shell(cmd);
}

Result<std::string> Tools::execute_tool_call(const ToolCall& call) {
    try {
        json args = json::parse(call.arguments_json.empty() ? "{}" : call.arguments_json);
        if (call.name == "read_file") {
            std::string path = args.value("path", "");
            int start = args.value("start_line", 1);
            int end = args.value("end_line", -1);
            return read_file(path, start, end);
        }
        if (call.name == "write_file") {
            std::string path = args.value("path", "");
            std::string content = args.value("content", "");
            return write_file(path, content);
        }
        if (call.name == "run_shell") {
            std::string cmd = args.value("command", "");
            return run_shell(cmd);
        }
        if (call.name == "grep") {
            std::string pattern = args.value("pattern", "");
            std::string path = args.value("path", ".");
            return grep(pattern, path);
        }
        return Result<std::string>::failure("Unknown tool: " + call.name);
    } catch (const std::exception& e) {
        return Result<std::string>::failure(std::string("Invalid tool arguments: ") + e.what());
    }
}

} // namespace agent
