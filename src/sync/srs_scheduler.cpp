#include "sync/srs_scheduler.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace mt {

int64_t now_epoch_seconds() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

ReviewProgress SrsScheduler::apply_review(const ReviewProgress& current, ReviewGrade grade, int64_t now_sec) {
    if (now_sec <= 0) now_sec = now_epoch_seconds();
    ReviewProgress next = current;
    int q = static_cast<int>(grade);

    if (q < 3) {
        // Forgot: reset repetition streak, schedule quick re-review in 10 minutes
        next.repetitions = 0;
        next.interval_days = 0;
        next.wrong_count++;
        next.next_review_at = now_sec + 600;
    } else {
        next.correct_count++;
        if (next.repetitions == 0) {
            next.interval_days = (grade == ReviewGrade::Easy) ? 4 : 1;
        } else if (next.repetitions == 1) {
            next.interval_days = (grade == ReviewGrade::Hard) ? 3 : ((grade == ReviewGrade::Easy) ? 8 : 6);
        } else {
            double mult = next.ease_factor;
            if (grade == ReviewGrade::Hard) mult *= 0.8;
            if (grade == ReviewGrade::Easy) mult *= 1.3;
            next.interval_days = std::max(1, static_cast<int>(std::lround(next.interval_days * mult)));
        }
        next.repetitions++;
        next.next_review_at = now_sec + static_cast<int64_t>(next.interval_days) * 86400;
    }

    // SM-2 ease factor update
    double ef = next.ease_factor + (0.1 - (5 - q) * (0.08 + (5 - q) * 0.02));
    next.ease_factor = std::max(1.3, ef);

    next.last_reviewed_at = now_sec;
    next.updated_at = now_sec;
    next.revision++;
    next.dirty = true;
    return next;
}

std::string SrsScheduler::preview_interval_label(const ReviewProgress& current, ReviewGrade grade) {
    auto sim = apply_review(current, grade, 1000000);
    if (sim.interval_days <= 0) return "10分钟";
    return std::to_string(sim.interval_days) + "天";
}

bool SrsScheduler::is_due(const ReviewProgress& progress, int64_t now_sec) {
    if (now_sec <= 0) now_sec = now_epoch_seconds();
    return progress.next_review_at <= now_sec;
}

} // namespace mt
