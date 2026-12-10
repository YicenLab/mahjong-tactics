#pragma once

#include "sync/memory_models.hpp"

#include <string>

namespace mt {

class SrsScheduler {
public:
    // Applies standard SM-2 algorithm and updates interval, ease factor, next_review_at, revision & dirty flag.
    static ReviewProgress apply_review(const ReviewProgress& current, ReviewGrade grade, int64_t now_sec = 0);

    // Previews next interval label (e.g. "10分钟", "1天", "6天") for UI grading buttons.
    static std::string preview_interval_label(const ReviewProgress& current, ReviewGrade grade);

    static bool is_due(const ReviewProgress& progress, int64_t now_sec = 0);
};

} // namespace mt
