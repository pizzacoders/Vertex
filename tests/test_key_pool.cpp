#include "agent/key_pool.hpp"
#include <cassert>
#include <iostream>

int main() {
    agent::KeyPool pool({"sk-key1-12345678", "sk-key2-87654321"}, 60);
    assert(pool.size() == 2);

    // Round-robin selection
    auto k1 = pool.acquire_key();
    auto k2 = pool.acquire_key();
    assert(k1.has_value() && k2.has_value());
    assert(*k1 != *k2);

    // Put k1 in cooldown
    pool.report_failure(*k1, true);
    auto k3 = pool.acquire_key();
    assert(k3.has_value() && *k3 == *k2);

    // Put k2 in cooldown too -> no keys available
    pool.report_failure(*k2, true);
    auto k4 = pool.acquire_key();
    assert(!k4.has_value());

    // Report success on k1 -> clears cooldown
    pool.report_success(*k1);
    auto k5 = pool.acquire_key();
    assert(k5.has_value() && *k5 == *k1);

    auto metrics = pool.get_metrics();
    assert(metrics.size() == 2);

    std::cout << "All KeyPool unit tests passed!\n";
    return 0;
}
