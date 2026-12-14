#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>

namespace mt::coach_http {

struct StreamResult {
    int status_code = 0;
    bool transport_ok = false;
    std::string transport_error;
    std::string raw_error_body;
};

StreamResult post_sse_stream(
    const std::string& base_url,
    const std::string& api_key,
    const std::string& payload_json,
    const std::atomic<bool>& cancel_flag,
    const std::function<void(const char*, size_t)>& on_chunk);

std::pair<bool, std::string> test_models_endpoint(
    const std::string& base_url,
    const std::string& api_key);

} // namespace mt::coach_http
