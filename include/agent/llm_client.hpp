#pragma once

#include "agent/types.hpp"
#include "agent/key_pool.hpp"
#include <vector>
#include <string>

namespace agent {

class LLMClient {
public:
    LLMClient(ProviderConfig provider, KeyPool& key_pool);

    void set_provider(ProviderConfig provider);
    const ProviderConfig& provider() const { return provider_; }

    // Sends chat completion request with retry/failover across keys in KeyPool.
    Result<LLMResponse> chat_completion(
        const std::vector<Message>& messages,
        bool enable_tools = true,
        int max_retries = 3
    );

private:
    ProviderConfig provider_;
    KeyPool& key_pool_;

    Result<std::string> http_post(
        const std::string& url,
        const std::string& api_key,
        const std::string& body_json
    );
};

} // namespace agent
