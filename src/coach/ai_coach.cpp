#include "coach/ai_coach.hpp"
#include "coach/ai_http_internal.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <sstream>

namespace mt {

using json = nlohmann::json;

AiCoach::~AiCoach() {
    cancel();
}

void AiCoach::cancel() {
    cancel_flag_.store(true);
    if (worker_.joinable()) {
        worker_.join();
    }
    streaming_.store(false);
    cancel_flag_.store(false);
}

void AiCoach::reset() {
    cancel();
    std::lock_guard<std::mutex> lk(mtx_);
    full_messages_.clear();
    visible_messages_.clear();
    stream_buffer_.clear();
    error_msg_.clear();
}

void AiCoach::request_explanation(const AiConfig& cfg, const TableScenario& scenario, const OfflineReview& review) {
    cancel();
    {
        std::lock_guard<std::mutex> lk(mtx_);
        full_messages_ = PromptBuilder::build_initial_messages(scenario, review);
        visible_messages_.clear();
        stream_buffer_.clear();
        error_msg_.clear();
    }
    launch_stream(cfg);
}

void AiCoach::send_followup(const AiConfig& cfg, const std::string& question) {
    if (question.empty()) return;
    cancel();
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (full_messages_.empty()) {
            error_msg_ = "请先请求一次 AI 深度讲解，再针对当前局面追问。";
            return;
        }
        full_messages_.push_back(ChatMessage{"user", question});
        visible_messages_.push_back(ChatMessage{"user", question});
        stream_buffer_.clear();
        error_msg_.clear();
    }
    launch_stream(cfg);
}

AiSessionSnapshot AiCoach::snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    AiSessionSnapshot s;
    s.is_streaming = streaming_.load();
    s.has_error = !error_msg_.empty();
    s.error_message = error_msg_;
    s.visible_history = visible_messages_;
    s.current_stream_buffer = stream_buffer_;
    return s;
}

void AiCoach::launch_stream(const AiConfig& cfg) {
    if (cfg.base_url.empty()) {
        std::lock_guard<std::mutex> lk(mtx_);
        error_msg_ = "尚未配置 AI 接口地址，请按 ESC 打开「设置 -> AI 深度教练」填写。";
        return;
    }
    if (cfg.api_key.empty() && cfg.base_url.find("localhost") == std::string::npos &&
        cfg.base_url.find("127.0.0.1") == std::string::npos) {
        std::lock_guard<std::mutex> lk(mtx_);
        error_msg_ = "尚未配置 API Key（本地 Ollama 除外），请在「设置 -> AI 深度教练」填写后重试。";
        return;
    }

    streaming_.store(true);
    cancel_flag_.store(false);

    worker_ = std::thread([this, cfg]() {
        auto fail = [&](const std::string& msg) {
            std::lock_guard<std::mutex> lk(mtx_);
            error_msg_ = msg;
            streaming_.store(false);
        };

        // Build request payload
        json body;
        body["model"] = cfg.model;
        body["temperature"] = cfg.temperature;
        body["stream"] = true;
        body["messages"] = json::array();
        {
            std::lock_guard<std::mutex> lk(mtx_);
            for (const auto& m : full_messages_) {
                body["messages"].push_back(json{{"role", m.role}, {"content", m.content}});
            }
        }
        const std::string payload = body.dump();

        std::string line_buf;
        auto process_sse_line = [&](const std::string& line) {
            if (line.rfind("data:", 0) != 0) return;
            std::string data = line.substr(5);
            while (!data.empty() && data.front() == ' ') data.erase(0, 1);
            if (data == "[DONE]" || data.empty()) return;
            try {
                auto j = json::parse(data);
                if (j.contains("choices") && !j["choices"].empty()) {
                    const auto& c0 = j["choices"][0];
                    if (c0.contains("delta") && c0["delta"].contains("content") &&
                        c0["delta"]["content"].is_string()) {
                        std::string delta = c0["delta"]["content"].get<std::string>();
                        std::lock_guard<std::mutex> lk(mtx_);
                        stream_buffer_ += delta;
                    }
                }
            } catch (...) {
                // Ignore partial/non-JSON keepalive events
            }
        };

        const auto net_res = coach_http::post_sse_stream(
            cfg.base_url, cfg.api_key, payload, cancel_flag_,
            [&](const char* data, size_t len) {
                line_buf.append(data, len);
                size_t pos = 0;
                while ((pos = line_buf.find('\n')) != std::string::npos) {
                    std::string line = line_buf.substr(0, pos);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    process_sse_line(line);
                    line_buf.erase(0, pos + 1);
                }
            });

        if (!net_res.transport_ok) {
            if (!cancel_flag_.load()) {
                fail(net_res.transport_error.empty()
                         ? "请求发送或接收响应失败，请检查网络与接口地址。"
                         : net_res.transport_error);
            } else {
                streaming_.store(false);
            }
            return;
        }

        if (!line_buf.empty() && net_res.status_code < 400) process_sse_line(line_buf);

        if (net_res.status_code >= 400) {
            fail("AI 接口返回 HTTP " + std::to_string(net_res.status_code) + "：" +
                 net_res.raw_error_body.substr(0, 220));
            return;
        }

        // Commit accumulated assistant message into history
        {
            std::lock_guard<std::mutex> lk(mtx_);
            if (!stream_buffer_.empty()) {
                full_messages_.push_back(ChatMessage{"assistant", stream_buffer_});
                visible_messages_.push_back(ChatMessage{"assistant", stream_buffer_});
                stream_buffer_.clear();
            } else if (!cancel_flag_.load()) {
                error_msg_ = "接口未返回有效文本内容，请确认模型名称与兼容格式。";
            }
        }
        streaming_.store(false);
    });
}

std::pair<bool, std::string> AiCoach::test_connection(const AiConfig& cfg) {
    return coach_http::test_models_endpoint(cfg.base_url, cfg.api_key);
}

} // namespace mt
