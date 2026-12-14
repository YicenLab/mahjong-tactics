#pragma once

#include "app/app_controller.hpp"
#include "ui/layout_context.hpp"
#include "ui/theme.hpp"
#include "ui/ui_state.hpp"
#include "ui/ui_widgets.hpp"

#include <imgui.h>
#include <string>

namespace mt::ui::settings_detail {

ImU32 color(ImVec4 c);
void text(const char* value, ImFont* f, ImVec4 ink);
void heading(const char* label);
void field_label(const char* label);
std::string widget_label(const char* label, float room, const char* stable_id = nullptr);
float natural_button_width(const char* label);
bool action(const char* label, float max_width, float preferred_h = 0.0f, bool fill = false);
void checkbox(const char* label, const char* id, bool& value, float width);

void appearance_tab(AppController& app, float w);
void knowledge_tab(AppController& app, SettingsUiState& st, float w);
void ai_tab(AppController& app, SettingsUiState& st, float w);
void sync_tab(AppController& app, SettingsUiState& st, float w);
void about_update_tab(AppController& app, float w);

} // namespace mt::ui::settings_detail
