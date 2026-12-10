#pragma once

#include "ui/layout_context.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <string_view>

// Shared drawing helpers for the table, review and associated tools.
namespace mt::ui::review_widgets {

inline ImFont* small_font() { return fonts().small ? fonts().small : ImGui::GetFont(); }
inline ImFont* bold_font() { return fonts().bold ? fonts().bold : ImGui::GetFont(); }

inline void wrapped(const ImVec4& color, std::string_view text) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    // Formatted %s has a temporary buffer limit; KB entries and streamed responses do not.
    const char* first = text.empty() ? "" : text.data();
    ImGui::TextUnformatted(first, first + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

inline void heading(std::string_view text) {
    ImGui::PushFont(bold_font());
    wrapped(palette().ink_primary, text);
    ImGui::PopFont();
}

inline float action_height() {
    return std::max(LayoutContext::current().min_tap_target(), ImGui::GetFrameHeight());
}

} // namespace mt::ui::review_widgets
