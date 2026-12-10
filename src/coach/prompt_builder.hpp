#pragma once

#include "coach/offline_coach.hpp"
#include "core/situation.hpp"

#include <string>
#include <vector>

namespace mt {

struct ChatMessage {
    std::string role; // "system", "user", "assistant"
    std::string content;
};

class PromptBuilder {
public:
    // Builds anti-hallucination system + initial user prompt locking offline math as Ground Truth.
    static std::vector<ChatMessage> build_initial_messages(
        const TableScenario& scenario,
        const OfflineReview& review);
};

} // namespace mt
