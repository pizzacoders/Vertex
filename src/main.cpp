#include "agent/types.hpp"
#include "agent/key_pool.hpp"
#include "agent/llm_client.hpp"
#include "agent/agent_loop.hpp"

#include <nlohmann/json.hpp>
#include <iostream>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>
#include <string>
#include <cstdlib>

using json = nlohmann::json;

namespace {

// ANSI color codes for a smooth, modern terminal UI
const std::string RESET   = "\033[0m";
const std::string BOLD    = "\033[1m";
const std::string DIM     = "\033[2m";
const std::string CYAN    = "\033[36m";
const std::string GREEN   = "\033[32m";
const std::string YELLOW  = "\033[33m";
const std::string RED     = "\033[31m";
const std::string MAGENTA = "\033[35m";
const std::string BLUE    = "\033[34m";

struct AppConfig {
    std::string active_provider = "openai";
    agent::AuthSession auth;
    std::vector<agent::ProviderConfig> providers;
};

std::string config_path() {
    return "config/keys.json";
}

AppConfig load_config() {
    AppConfig cfg;
    std::ifstream ifs(config_path());
    if (!ifs.is_open()) {
        return cfg;
    }
    try {
        json j = json::parse(ifs);
        cfg.active_provider = j.value("active_provider", "openai");
        if (j.contains("auth") && j["auth"].is_object()) {
            const auto& a = j["auth"];
            cfg.auth.provider = a.value("provider", "none");
            cfg.auth.email = a.value("email", "");
            cfg.auth.name = a.value("name", "");
            cfg.auth.access_token = a.value("access_token", "");
        }
        if (j.contains("providers") && j["providers"].is_array()) {
            for (const auto& p : j["providers"]) {
                agent::ProviderConfig pc;
                pc.name = p.value("name", "");
                pc.display_name = p.value("display_name", pc.name);
                pc.base_url = p.value("base_url", "");
                pc.model = p.value("model", "");
                pc.input_price_per_1m = p.value("input_price_per_1m", 0.0);
                pc.output_price_per_1m = p.value("output_price_per_1m", 0.0);
                if (p.contains("keys") && p["keys"].is_array()) {
                    for (const auto& k : p["keys"]) {
                        if (k.is_string()) pc.keys.push_back(k.get<std::string>());
                    }
                }
                cfg.providers.push_back(std::move(pc));
            }
        }
    } catch (...) {
        // Fallback to empty config
    }
    return cfg;
}

void save_config(const AppConfig& cfg) {
    json j;
    j["active_provider"] = cfg.active_provider;
    j["auth"] = {
        {"provider", cfg.auth.provider},
        {"email", cfg.auth.email},
        {"name", cfg.auth.name},
        {"access_token", cfg.auth.access_token}
    };
    json arr = json::array();
    for (const auto& p : cfg.providers) {
        arr.push_back({
            {"name", p.name},
            {"display_name", p.display_name},
            {"base_url", p.base_url},
            {"model", p.model},
            {"input_price_per_1m", p.input_price_per_1m},
            {"output_price_per_1m", p.output_price_per_1m},
            {"keys", p.keys}
        });
    }
    j["providers"] = arr;

    std::ofstream ofs(config_path(), std::ios::trunc);
    if (ofs.is_open()) {
        ofs << j.dump(2) << "\n";
    }
}

agent::ProviderConfig* find_provider(AppConfig& cfg, const std::string& name) {
    for (auto& p : cfg.providers) {
        if (p.name == name) return &p;
    }
    return nullptr;
}

void print_banner(const AppConfig& cfg, const agent::TokenUsage& usage) {
    std::cout << CYAN << BOLD << "\n+---------------------------------------\n";
    std::cout << "|                 VERTEX                |\n";
    std::cout << "+---------------------------------------+\n" << RESET;

    std::string auth_str = cfg.auth.is_signed_in()
        ? (GREEN + cfg.auth.name + " (" + cfg.auth.provider + ": " + cfg.auth.email + ")" + RESET)
        : (DIM + std::string("Not signed in (use /login)") + RESET);

    std::cout << "  Account : " << auth_str << "\n";
    std::cout << "  Provider: " << YELLOW << cfg.active_provider << RESET;

    for (const auto& p : cfg.providers) {
        if (p.name == cfg.active_provider) {
            std::cout << DIM << " (" << p.model << " | " << p.keys.size() << " key(s))" << RESET;
            break;
        }
    }
    std::cout << "\n";

    std::ostringstream cost_ss;
    cost_ss << std::fixed << std::setprecision(6) << usage.cost_usd;
    std::cout << "  Usage   : " << MAGENTA << usage.total_tokens << " tokens" << RESET
              << "  |  Est. Cost Owed: " << GREEN << BOLD << "$" << cost_ss.str() << " USD" << RESET << "\n";
    std::cout << DIM << "  Commands: /provider  /addkey  /custom  /login  /logout  /cost  /keys  /clear  /quit\n" << RESET;
    std::cout << CYAN << "----------------------------------------------------------------\n" << RESET;
}

void handle_login(AppConfig& cfg) {
    std::cout << "\n" << BOLD << "Sign in to Vertex:" << RESET << "\n";
    std::cout << "  1) Sign in with Google\n";
    std::cout << "  2) Sign in with Apple\n";
    std::cout << "  3) Cancel\n";
    std::cout << "Select [1-3]: ";
    std::string choice;
    std::getline(std::cin, choice);

    if (choice == "1" || choice == "2") {
        std::string provider = (choice == "1") ? "google" : "apple";
        std::string auth_url = (choice == "1")
            ? "https://accounts.google.com/o/oauth2/v2/auth?response_type=code&scope=openid%20email%20profile"
            : "https://appleid.apple.com/auth/authorize?response_type=code&scope=name%20email";

        std::cout << CYAN << "\nOpening " << (choice == "1" ? "Google" : "Apple") << " sign-in in your browser...\n" << RESET;
        std::cout << DIM << "URL: " << auth_url << "\n" << RESET;
#ifdef __APPLE__
        std::string open_cmd = "open \"" + auth_url + "\" >/dev/null 2>&1 &";
        std::system(open_cmd.c_str());
#endif
        std::cout << "Enter your account email to link session: ";
        std::string email;
        std::getline(std::cin, email);
        if (email.empty()) {
            std::cout << RED << "Sign-in cancelled.\n" << RESET;
            return;
        }
        std::cout << "Enter display name: ";
        std::string name;
        std::getline(std::cin, name);
        if (name.empty()) name = email;

        cfg.auth.provider = provider;
        cfg.auth.email = email;
        cfg.auth.name = name;
        cfg.auth.access_token = "oauth_session_" + provider;
        save_config(cfg);
        std::cout << GREEN << "Signed in as " << name << " (" << provider << ").\n" << RESET;
    }
}

void handle_select_provider(AppConfig& cfg, agent::LLMClient& client, agent::KeyPool& pool) {
    std::cout << "\n" << BOLD << "Available Providers:" << RESET << "\n";
    for (std::size_t i = 0; i < cfg.providers.size(); ++i) {
        const auto& p = cfg.providers[i];
        std::cout << "  " << (i + 1) << ") " << p.display_name
                  << DIM << " [" << p.base_url << " | model: " << p.model << " | keys: " << p.keys.size() << "]" << RESET << "\n";
    }
    std::cout << "Select provider number: ";
    std::string input;
    std::getline(std::cin, input);
    try {
        std::size_t idx = std::stoul(input);
        if (idx >= 1 && idx <= cfg.providers.size()) {
            auto& p = cfg.providers[idx - 1];
            cfg.active_provider = p.name;
            pool.set_keys(p.keys);
            client.set_provider(p);
            save_config(cfg);
            std::cout << GREEN << "Switched to " << p.display_name << ".\n" << RESET;
        } else {
            std::cout << RED << "Invalid selection.\n" << RESET;
        }
    } catch (...) {
        std::cout << RED << "Invalid input.\n" << RESET;
    }
}

void handle_add_key(AppConfig& cfg, agent::LLMClient& client, agent::KeyPool& pool) {
    auto* p = find_provider(cfg, cfg.active_provider);
    if (!p) {
        std::cout << RED << "Active provider not found.\n" << RESET;
        return;
    }
    std::cout << "Enter API key for " << BOLD << p->display_name << RESET << ": ";
    std::string key;
    std::getline(std::cin, key);
    if (key.empty()) {
        std::cout << YELLOW << "No key entered.\n" << RESET;
        return;
    }
    p->keys.push_back(key);
    pool.add_key(key);
    client.set_provider(*p);
    save_config(cfg);
    std::cout << GREEN << "API key added and saved to config/keys.json.\n" << RESET;
}

void handle_custom_provider(AppConfig& cfg, agent::LLMClient& client, agent::KeyPool& pool) {
    agent::ProviderConfig p;
    std::cout << "\n" << BOLD << "Add Custom OpenAI-Compatible Provider:" << RESET << "\n";
    std::cout << "Short ID (e.g. groq, deepseek, mylocal): ";
    std::getline(std::cin, p.name);
    if (p.name.empty()) return;
    p.display_name = p.name;

    std::cout << "Base URL (e.g. https://api.groq.com/openai/v1): ";
    std::getline(std::cin, p.base_url);
    std::cout << "Model name (e.g. llama-3.3-70b-versatile): ";
    std::getline(std::cin, p.model);
    std::cout << "API Key: ";
    std::string key;
    std::getline(std::cin, key);
    if (!key.empty()) p.keys.push_back(key);

    std::cout << "Input price per 1M tokens in USD (default 0): ";
    std::string in_p;
    std::getline(std::cin, in_p);
    if (!in_p.empty()) {
        try { p.input_price_per_1m = std::stod(in_p); } catch (...) {}
    }

    std::cout << "Output price per 1M tokens in USD (default 0): ";
    std::string out_p;
    std::getline(std::cin, out_p);
    if (!out_p.empty()) {
        try { p.output_price_per_1m = std::stod(out_p); } catch (...) {}
    }

    cfg.providers.push_back(p);
    cfg.active_provider = p.name;
    pool.set_keys(p.keys);
    client.set_provider(p);
    save_config(cfg);
    std::cout << GREEN << "Custom provider '" << p.name << "' added and activated!\n" << RESET;
}

} // namespace

int main() {
    AppConfig cfg = load_config();
    agent::ProviderConfig active;
    if (auto* p = find_provider(cfg, cfg.active_provider)) {
        active = *p;
    } else if (!cfg.providers.empty()) {
        active = cfg.providers[0];
        cfg.active_provider = active.name;
    }

    agent::KeyPool key_pool(active.keys);
    agent::LLMClient client(active, key_pool);
    agent::AgentLoop agent_loop(client);

    print_banner(cfg, agent_loop.total_usage());

    std::string line;
    while (true) {
        std::cout << "\n" << BLUE << BOLD << "you > " << RESET;
        if (!std::getline(std::cin, line)) {
            break;
        }
        if (line.empty()) continue;

        if (line == "/quit" || line == "/exit") {
            std::cout << DIM << "Goodbye!\n" << RESET;
            break;
        } else if (line == "/help") {
            print_banner(cfg, agent_loop.total_usage());
        } else if (line == "/login") {
            handle_login(cfg);
        } else if (line == "/logout") {
            cfg.auth = agent::AuthSession{};
            save_config(cfg);
            std::cout << YELLOW << "Signed out.\n" << RESET;
        } else if (line == "/provider") {
            handle_select_provider(cfg, client, key_pool);
        } else if (line == "/addkey") {
            handle_add_key(cfg, client, key_pool);
        } else if (line == "/custom") {
            handle_custom_provider(cfg, client, key_pool);
        } else if (line == "/clear") {
            agent_loop.clear_history();
            std::cout << DIM << "Conversation history cleared.\n" << RESET;
        } else if (line == "/cost") {
            const auto& u = agent_loop.total_usage();
            std::cout << "\n" << BOLD << "Session Token & Cost Summary:" << RESET << "\n";
            std::cout << "  Prompt tokens    : " << u.prompt_tokens << "\n";
            std::cout << "  Completion tokens: " << u.completion_tokens << "\n";
            std::cout << "  Total tokens     : " << u.total_tokens << "\n";
            std::cout << "  Total Cost Owed  : " << GREEN << BOLD << "$" << std::fixed << std::setprecision(6) << u.cost_usd << " USD" << RESET << "\n";
        } else if (line == "/keys") {
            auto metrics = key_pool.get_metrics();
            std::cout << "\n" << BOLD << "Key Pool Metrics (" << cfg.active_provider << "):" << RESET << "\n";
            if (metrics.empty()) {
                std::cout << DIM << "  No keys configured. Use /addkey to add one.\n" << RESET;
            }
            for (const auto& m : metrics) {
                std::cout << "  " << m.key_masked
                          << " | ok: " << GREEN << m.success_count << RESET
                          << " | err: " << RED << m.error_count << RESET
                          << (m.in_cooldown ? (YELLOW + " | COOLDOWN (" + std::to_string(m.cooldown_remaining_sec) + "s)" + RESET) : "")
                          << "\n";
            }
        } else {
            auto res = agent_loop.run_turn(line, [](const std::string& ev) {
                std::cout << DIM << "  [" << ev << "]" << RESET << "\n";
            });
            if (res.ok) {
                std::cout << "\n" << GREEN << BOLD << "vertex > " << RESET << res.value << "\n";
            } else {
                std::cout << "\n" << RED << "Error: " << res.error << RESET << "\n";
            }
            const auto& u = agent_loop.total_usage();
            std::cout << DIM << "  [Tokens: " << u.total_tokens
                      << " | Cost owed: $" << std::fixed << std::setprecision(6) << u.cost_usd << " USD]" << RESET << "\n";
        }
    }

    return 0;
}
