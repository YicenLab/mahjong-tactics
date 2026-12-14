#include "ui/table_internal.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <cmath>

namespace mt::ui::table_detail {

using widgets::small_font;

void mark_stage_content(TableUiState& state, float top_outset) {
    auto lo = ImGui::GetItemRectMin();
    lo.y -= top_outset;
    state.over_stage_content |= ImGui::IsMouseHoveringRect(lo, ImGui::GetItemRectMax());
}

void center_line(TableUiState& state, const std::string& text, float width, const ImVec4& color) {
    const auto sz = ImGui::CalcTextSize(text.c_str(), nullptr, false, width);
    const float x = ImGui::GetCursorPosX();
    ImGui::SetCursorPosX(x + std::max(0.0f, (width - sz.x) * 0.5f));
    ImGui::PushTextWrapPos(x + width);
    ImGui::TextColored(color, "%s", text.c_str());
    mark_stage_content(state);
    ImGui::PopTextWrapPos();
}

std::string meld_summary(const std::vector<Meld>& melds) {
    std::string text;
    for (const auto& meld : melds) {
        if (!text.empty()) text += " · ";
        text += (meld.type == MeldType::AnGang ? "暗杠" : meld.type == MeldType::MingGang ? "明杠" : "碰") + tile_to_zh(meld.base_tile);
    }
    return text;
}

HandRows hand_rows(float room, bool drawn, bool annotated, bool compact_readonly) {
    const auto& c = LayoutContext::current();
    const float d = c.density;
    if (compact_readonly) {
        if (room >= 440.0f * d) {
            const float gap = 2.0f * d;
            const float drawn_gap = (drawn ? 7.0f : 2.0f) * d;
            const float w = std::clamp((room - 13.0f * gap - (drawn_gap - gap)) / 14.0f, 1.0f, 38.0f * d);
            return {w, w * 1.41f, gap, drawn_gap, 22.0f * d, 14};
        }
        const float gap = 3.0f * d;
        const float drawn_gap = (drawn ? 7.0f : 3.0f) * d;
        const float min_w = 28.0f * d;
        const int cols = std::clamp(static_cast<int>((room + gap - (drawn_gap - gap)) / (min_w + gap)), 1, 7);
        const float eff_drawn_gap = cols == 1 ? gap : drawn_gap;
        const float w = std::clamp((room - (cols - 1) * gap - (eff_drawn_gap - gap)) / cols, 1.0f, 38.0f * d);
        return {w, w * 1.41f, gap, eff_drawn_gap, 22.0f * d, cols};
    }
    const bool portrait = c.viewport == ViewportClass::CompactPortrait;
    const float gap = (portrait ? 4.0f : 3.0f) * d;
    float drawn_gap = (drawn ? (portrait ? 8.0f : 13.0f) : gap / d) * d;
    const float min = c.pointer == PointerMode::Touch ? c.min_tap_target() : 36.0f * d;
    int cols = portrait ? 7 : 14;
    const float target = (portrait ? 50.0f : 58.0f) * d;
    // Only exceptionally narrow work areas (or an unusually large DPI inset) need a third row.
    if (portrait) cols = std::clamp(static_cast<int>((room + gap - (drawn_gap - gap)) / (min + gap)), 1, cols);
    if (cols == 1) drawn_gap = gap;
    const float w = std::clamp((room - (cols - 1) * gap - (drawn_gap - gap)) / cols, 1.0f, target);
    return {w, w * 1.41f, gap, drawn_gap, (annotated ? 30.0f : 14.0f) * d, cols};
}

UkeireTrayMetrics measure_ukeire_tray(float width, float pad, bool text_only, bool compact_tray, int tile_count) {
    const float d = LayoutContext::current().density;
    auto* sf = small_font();
    const float tray_w = std::max(1.0f, std::min(width - 2.0f * pad, compact_tray ? 520.0f * d : 780.0f * d));
    const float pad_x = std::min(compact_tray ? 10.0f * d : 14.0f * d, tray_w * 0.1f);
    const float pad_y = compact_tray ? 6.0f * d : 9.0f * d;
    const float inner_w = std::max(1.0f, tray_w - 2.0f * pad_x);
    const float target_tw = compact_tray ? 28.0f * d : 38.0f * d;
    const float gap = (compact_tray ? 4.0f : 6.0f) * d;
    const float sub_h = std::clamp(sf->FontSize * 0.82f, 12.0f, 16.0f) + 4.0f * d;

    int show = 0;
    float tw = target_tw;
    if (!text_only && tile_count > 0) {
        const int capped = std::min(12, tile_count);
        const int cols = std::max(1, static_cast<int>((inner_w + gap) / (target_tw + gap)));
        if (capped <= cols) {
            show = capped;
        } else {
            const float fit_tw = (inner_w - (capped - 1) * gap) / static_cast<float>(capped);
            if (fit_tw >= 22.0f * d) {
                tw = std::min(target_tw, fit_tw);
                show = capped;
            } else {
                show = std::min(12, cols);
                tw = std::min(target_tw, inner_w);
            }
        }
    }

    const float spacing_y = ImGui::GetStyle().ItemSpacing.y;
    float est_h = 2.0f * pad_y + sf->FontSize;
    if (show > 0) est_h += spacing_y + tw * 1.4f + spacing_y + sub_h;
    return {tray_w, pad_x, pad_y, tw, gap, sub_h, est_h, show};
}

void ukeire_preview(TableUiState& state, const DiscardCandidate& candidate, float width, float pad, bool text_only, bool compact_tray) {
    const auto& p = palette();
    const float d = LayoutContext::current().density;
    const auto m = measure_ukeire_tray(width, pad, text_only, compact_tray, static_cast<int>(candidate.ukeire.tiles.size()));
    ImGui::SetCursorPosX((width - m.tray_w) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {m.pad_x, m.pad_y});
    ImGui::BeginChild("##ukeire_tray", {m.tray_w, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PushFont(small_font());
    const float inner_w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const std::string label = "切 " + tile_to_zh(candidate.tile) + " · 进张 " + std::to_string(candidate.ukeire.ukeire_kinds) +
                              " 门 / " + std::to_string(candidate.ukeire.remaining_count) + " 张";
    center_line(state, label, inner_w, p.accent_primary);
    ImGui::PopFont();
    if (m.show > 0) {
        const float row_w = m.show * m.tw + (m.show - 1) * m.gap;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (inner_w - row_w) * 0.5f));
        for (int i = 0; i < m.show; ++i) {
            if (i) ImGui::SameLine(0.0f, m.gap);
            const auto& wait = candidate.ukeire.tiles[i];
            TileVisualOptions tile;
            tile.width = m.tw;
            tile.height = m.tw * 1.4f;
            tile.badge = wait.is_good_shape ? TileBadge::GoodShape : TileBadge::None;
            tile.sub_label = "x" + std::to_string(wait.remaining);
            draw_tile_widget(("uk_prev_" + std::to_string(i)).c_str(), wait.tile, tile);
            mark_stage_content(state);
        }
        ImGui::Dummy({0.0f, m.sub_h});
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    mark_stage_content(state, 2.0f * d);
}

float landscape_review_width(ImVec2 total, float density) {
    constexpr float kQuestionMinWidth = 280.0f;
    const float side_w = std::min(total.x, std::max(340.0f * density, total.x * 0.52f));
    // Use a single pane if the leftover space cannot show a usable question.
    return total.x - side_w < kQuestionMinWidth * density ? total.x : side_w;
}

} // namespace mt::ui::table_detail
