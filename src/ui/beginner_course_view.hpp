#pragma once

#include <cstddef>
#include <functional>
#include <string>

namespace mt {
class AppController;
}

namespace mt::ui {

void reset_study_guide_view(const AppController& app,
                            const std::string& deck_id,
                            const std::string& jump_to_source_doc = "");
std::size_t deck_lesson_count(const AppController& app, const std::string& deck_id);
std::string deck_lesson_label(const AppController& app, const std::string& deck_id, std::size_t index);
std::size_t beginner_lesson_count(const AppController& app);
void render_study_guide_content(AppController& app,
                                const std::string& deck_id,
                                const std::function<void()>& on_switch_to_srs = {});

} // namespace mt::ui
