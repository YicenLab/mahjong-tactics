#pragma once

#include "ui/layout_context.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

// Shared ImGui layout and drawing primitives across views.
namespace mt::ui::widgets {

inline ImFont* font_or_default(ImFont* font) { return font ? font : ImGui::GetFont(); }
inline ImFont* small_font() { return font_or_default(fonts().small); }
inline ImFont* bold_font() { return font_or_default(fonts().bold); }
inline ImFont* heading_font() { return font_or_default(fonts().heading); }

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

inline float action_height(float preferred = 0.0f) {
    return std::max({preferred, LayoutContext::current().min_tap_target(), ImGui::GetFrameHeight()});
}

inline float button_width(const char* text, float pad = 0.0f) {
    return std::ceil(std::max(LayoutContext::current().min_tap_target(),
        ImGui::CalcTextSize(text, nullptr, true).x + (pad > 0.0f ? pad : 2.0f * ImGui::GetStyle().FramePadding.x)));
}

inline ImVec2 item_end_local() {
    const auto p = ImGui::GetItemRectMax(), o = ImGui::GetWindowPos();
    return {p.x - o.x + ImGui::GetScrollX(), p.y - o.y + ImGui::GetScrollY()};
}

inline bool next_fits(float next_width, float gap = -1.0f) {
    const float g = gap >= 0.0f ? gap : ImGui::GetStyle().ItemSpacing.x;
    const float edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    return ImGui::GetItemRectMax().x + g + next_width <= edge;
}

inline void same_line_if_fits(float next_width, float gap = -1.0f) {
    const float g = gap >= 0.0f ? gap : ImGui::GetStyle().ItemSpacing.x;
    if (next_fits(next_width, g)) ImGui::SameLine(0.0f, g);
}

inline void vertical_gap(float logical_px) {
    ImGui::Dummy(ImVec2(0.0f, logical_px * LayoutContext::current().density));
}

// Auto-height cards have no scroll of their own. Long passages use the parent's reading axis.
inline void begin_card(const char* id, const ImVec4& bg, float pad_x = 12.0f, float pad_y = 10.0f) {
    const float d = LayoutContext::current().density;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x * d, pad_y * d));
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
}

inline void end_card() {
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

inline bool felt_button(const char* label, float w, float h, bool primary = false, bool selected = false) {
    const auto& p = palette();
    ImGui::PushStyleColor(ImGuiCol_Button, primary ? p.accent_primary : selected ? p.sem_accept_bg : p.felt_card_bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, primary ? p.accent_hover : p.felt_card_hover);
    ImGui::PushStyleColor(ImGuiCol_Text, primary ? p.accent_ink : selected ? p.sem_acceptable : p.felt_text_main);
    const bool pressed = accepted_tap(ImGui::Button(label, {w, h}));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopStyleColor(3);
    return pressed;
}

} // namespace mt::ui::widgets
