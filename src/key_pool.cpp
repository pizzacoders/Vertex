#include "agent/key_pool.hpp"
#include <algorithm>

namespace agent {

KeyPool::KeyPool(std::vector<std::string> keys, int cooldown_seconds)
    : cooldown_seconds_(cooldown_seconds) {
    set_keys(std::move(keys));
}

void KeyPool::set_keys(std::vector<std::string> keys) {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
    for (auto& k : keys) {
        if (!k.empty()) {
            entries_.push_back(KeyEntry{std::move(k), 0, 0, {}});
        }
    }
    next_index_ = 0;
}

void KeyPool::add_key(const std::string& key) {
    if (key.empty()) return;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& e : entries_) {
        if (e.key == key) return;
    }
    entries_.push_back(KeyEntry{key, 0, 0, {}});
}

std::size_t KeyPool::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_.size();
}

std::optional<std::string> KeyPool::acquire_key() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (entries_.empty()) {
        return std::nullopt;
    }

    const auto now = std::chrono::steady_clock::now();
    const std::size_t n = entries_.size();

    for (std::size_t i = 0; i < n; ++i) {
        std::size_t idx = (next_index_ + i) % n;
        if (entries_[idx].cooldown_until <= now) {
            next_index_ = (idx + 1) % n;
            return entries_[idx].key;
        }
    }

    // All keys are in cooldown
    return std::nullopt;
}

void KeyPool::report_success(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& e : entries_) {
        if (e.key == key) {
            e.success_count++;
            e.cooldown_until = std::chrono::steady_clock::time_point{};
            break;
        }
    }
}

void KeyPool::report_failure(const std::string& key, bool trigger_cooldown) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    for (auto& e : entries_) {
        if (e.key == key) {
            e.error_count++;
            if (trigger_cooldown) {
                e.cooldown_until = now + std::chrono::seconds(cooldown_seconds_);
            }
            break;
        }
    }
}

std::vector<KeyMetrics> KeyPool::get_metrics() const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    std::vector<KeyMetrics> out;
    out.reserve(entries_.size());

    for (const auto& e : entries_) {
        bool cooling = e.cooldown_until > now;
        long long rem = 0;
        if (cooling) {
            rem = std::chrono::duration_cast<std::chrono::seconds>(e.cooldown_until - now).count();
        }
        out.push_back(KeyMetrics{
            mask_key(e.key),
            e.success_count,
            e.error_count,
            cooling,
            rem
        });
    }
    return out;
}

std::string KeyPool::mask_key(const std::string& key) {
    if (key.size() <= 8) {
        return std::string(key.size(), '*');
    }
    return key.substr(0, 4) + "..." + key.substr(key.size() - 4);
}

} // namespace agent
