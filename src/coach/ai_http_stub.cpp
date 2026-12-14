#include "coach/ai_http_internal.hpp"

namespace mt::coach_http {

StreamResult post_sse_stream(
    const std::string&,
    const std::string&,
    const std::string&,
    const std::atomic<bool>&,
    const std::function<void(const char*, size_t)>&) {
    StreamResult res;
    res.transport_error = "当前平台未实现 AI 教练 HTTP 客户端。";
    return res;
}

std::pair<bool, std::string> test_models_endpoint(
    const std::string&,
    const std::string&) {
    return {false, "当前平台未实现 AI 教练 HTTP 客户端"};
}

} // namespace mt::coach_http
