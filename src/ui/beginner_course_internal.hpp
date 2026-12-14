#pragma once

#include "coach/beginner_course.hpp"

#include <imgui.h>
#include <string>
#include <vector>

namespace mt::ui::course_detail {

ImFont* safe_font(ImFont* f);
void wrapped_text(const std::string& text, ImVec4 color);
void heading(const std::string& text, ImFont* font, ImVec4 color);
bool styled_button(const char* label, ImVec2 size, ImVec4 bg, ImVec4 hov, ImVec4 act, ImVec4 ink);
bool primary_action(const char* label, ImVec2 size = ImVec2(0.0f, 42.0f));
bool secondary_action(const char* label, ImVec2 size = ImVec2(0.0f, 42.0f));

void draw_tile_samples_tray(const char* id_prefix,
                            const std::vector<BeginnerTileSample>& samples,
                            float avail_w,
                            float base_tile_w,
                            float base_tile_h);
void draw_topic(const BeginnerTopic& topic, float gap);

} // namespace mt::ui::course_detail
