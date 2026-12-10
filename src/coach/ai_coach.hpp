#pragma once

#include "coach/prompt_builder.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mt {

struct AiConfig {
    std::string base_url = "https://api.deepseek.com/v1";
    std::string api_key;
    std::string model = "deepseek-chat";
    double temperature = 0.3;
};

struct AiSessionSnapshot {
    bool is_streaming = false;
    bool has_error = false;
    std::string error_message;
    std::vector<ChatMessage> visible_history; // user follow-ups + assistant replies (excludes system & giant ground-truth prompt)
    std::string current_stream_buffer;
};

class AiCoach {
public:
    AiCoach() = default;
    ~AiCoach();

    AiCoach(const AiCoach&) = delete;
    AiCoach& operator=(const AiCoach&) = delete;

    // Resets conversation state when moving to a new puzzle.
    void reset();

    // Cancels any active streaming request cleanly.
    void cancel();

    // Starts initial AI explanation for current scenario + offline review (async SSE streaming).
    void request_explanation(const AiConfig& cfg, const TableScenario& scenario, const OfflineReview& review);

    // Sends a multi-turn follow-up question on the current scenario.
    void send_followup(const AiConfig& cfg, const std::string& question);

    // Quick connectivity check (runs synchronously or fast check; safe on background).
    static std::pair<bool, std::string> test_connection(const AiConfig& cfg);

    // Thread-safe snapshot for UI rendering.
    AiSessionSnapshot snapshot() const;
    bool is_streaming() const { return streaming_.load(); }

private:
    void launch_stream(const AiConfig& cfg);

    mutable std::mutex mtx_;
    std::vector<ChatMessage> full_messages_;
    std::vector<ChatMessage> visible_messages_;
    std::string stream_buffer_;
    std::string error_msg_;
    std::atomic<bool> streaming_{false};
    std::atomic<bool> cancel_flag_{false};
    std::thread worker_;
};

} // namespace mt
