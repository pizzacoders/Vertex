#pragma once

#include <string>
#include <vector>
#include <mutex>
#include <chrono>
#include <optional>
#include <cstddef>

namespace agent {

struct KeyMetrics {
    std::string key_masked;
    std::size_t success_count = 0;
    std::size_t error_count = 0;
    bool in_cooldown = false;
    long long cooldown_remaining_sec = 0;
};

class KeyPool {
public:
    explicit KeyPool(std::vector<std::string> keys = {}, int cooldown_seconds = 60);

    void set_keys(std::vector<std::string> keys);
    void add_key(const std::string& key);
    std::size_t size() const;

    // Thread-safe round-robin selection skipping keys in cooldown.
    // Returns std::nullopt if no keys are available.
    std::optional<std::string> acquire_key();

    // Mark a key as succeeded (resets consecutive errors).
    void report_success(const std::string& key);

    // Mark a key as failed (increments error count, puts in cooldown if rate-limited/server error).
    void report_failure(const std::string& key, bool trigger_cooldown = true);

    std::vector<KeyMetrics> get_metrics() const;

private:
    struct KeyEntry {
        std::string key;
        std::size_t success_count = 0;
        std::size_t error_count = 0;
        std::chrono::steady_clock::time_point cooldown_until{};
    };

    static std::string mask_key(const std::string& key);

    mutable std::mutex mutex_;
    std::vector<KeyEntry> entries_;
    std::size_t next_index_ = 0;
    int cooldown_seconds_ = 60;
};

} // namespace agent
