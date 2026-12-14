#include "ui/puzzle_bank_view.hpp"
#include "ui/theme.hpp"
#include "ui/layout_context.hpp"
#include "ui/ui_state.hpp"
#include "ui/ui_widgets.hpp"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <string>
#include <vector>

namespace mt::ui {

namespace {

inline ImFont* safe_font(ImFont* f) { return widgets::font_or_default(f); }

struct FilterSpec {
    PuzzleFilter filter;
    const char* label;
};

constexpr FilterSpec kFilterSpecs[] = {
    {PuzzleFilter::All,          "全部"},
    {PuzzleFilter::Unpassed,     "未通关"},
    {PuzzleFilter::Failed,       "错题"},
    {PuzzleFilter::TenpaiSelect, "听牌选叫"},
    {PuzzleFilter::OneShanten,   "一向听拆搭"},
    {PuzzleFilter::MultiShanten, "多向听理牌"}
};

std::string puzzle_metadata(const CuratedPuzzle& puzzle, bool show_void) {
    std::string meta = puzzle.category;
    if (!puzzle.topic_tag.empty()) meta += " · " + puzzle.topic_tag;
    if (show_void && puzzle.void_suit != Suit::None) meta += "（缺" + suit_to_zh(puzzle.void_suit) + "）";
    return meta;
}

bool draw_puzzle_level_card(
    const CuratedPuzzle& puzzle,
    int visible_num,
    const PuzzleProgress& prog,
    const std::string& meta,
    float width,
    float height) {
    const auto& pal = palette();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();

    const std::string btn_id = "##puzzle_lvl_" + puzzle.id;
    bool clicked = accepted_tap(ImGui::InvisibleButton(btn_id.c_str(), ImVec2(width, height), ImGuiButtonFlags_EnableNav));
    if (!ImGui::IsItemVisible()) return clicked; // Reserve the off-screen card, but don't emit its artwork.
    bool hovered = ImGui::IsItemHovered();
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

    // Status visual tokens
    const char* status_lbl = "未作答";
    ImVec4 status_col = pal.ink_secondary;
    ImVec4 card_tint = hovered ? pal.card_hover : pal.card_bg;
    ImVec4 border_col = hovered ? pal.felt_border_active : pal.hairline;

    if (prog.needs_retry()) {
        status_lbl = "需重练";
        status_col = pal.sem_danger;
        border_col = hovered ? pal.sem_danger : pal.sem_danger_bg;
    } else if (prog.optimal_passed) {
        status_lbl = "最优";
        status_col = pal.sem_optimal;
        if (!hovered) border_col = ImVec4(pal.sem_optimal.x, pal.sem_optimal.y, pal.sem_optimal.z, 0.48f);
    } else if (prog.passed) {
        status_lbl = "通过";
        status_col = pal.sem_acceptable;
        if (!hovered) border_col = ImVec4(pal.sem_acceptable.x, pal.sem_acceptable.y, pal.sem_acceptable.z, 0.48f);
    }

    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + height), ImGui::ColorConvertFloat4ToU32(card_tint), 10.0f);
    dl->AddRect(p, ImVec2(p.x + width, p.y + height), ImGui::ColorConvertFloat4ToU32(border_col), 10.0f, 0,
                hovered ? 1.6f : 1.0f);

    ImFont* bf = safe_font(fonts().bold);
    ImFont* sf = safe_font(fonts().small);

    dl->PushClipRect(p, ImVec2(p.x + width - 6.0f, p.y + height - 4.0f), true);

    char num_buf[32];
    std::snprintf(num_buf, sizeof(num_buf), "第 %d 关", visible_num);
    dl->AddText(bf, bf->FontSize, ImVec2(p.x + 12.0f, p.y + 10.0f),
                ImGui::ColorConvertFloat4ToU32(pal.ink_primary), num_buf);

    // Top-right status pill
    {
        float bfs = sf->FontSize * 0.86f;
        ImVec2 ts = sf->CalcTextSizeA(bfs, FLT_MAX, 0.0f, status_lbl);
        float pw = ts.x + 12.0f;
        float ph = ts.y + 5.0f;
        ImVec2 bp(p.x + width - pw - 10.0f, p.y + 9.0f);
        ImVec4 bg = status_col;
        bg.w = 0.18f;
        dl->AddRectFilled(bp, ImVec2(bp.x + pw, bp.y + ph), ImGui::ColorConvertFloat4ToU32(bg), ph * 0.5f);
        dl->AddText(sf, bfs, ImVec2(bp.x + 6.0f, bp.y + 2.5f),
                    ImGui::ColorConvertFloat4ToU32(status_col), status_lbl);
    }

    // Metadata and hand codes may wrap independently at larger text sizes.
    const float text_w = std::max(1.0f, width - 24.0f);
    const float hand_h = sf->CalcTextSizeA(sf->FontSize * 0.88f, FLT_MAX, text_w, puzzle.hand_code.c_str()).y;
    dl->AddText(sf, sf->FontSize * 0.92f, ImVec2(p.x + 12.0f, p.y + 14.0f + bf->FontSize),
                ImGui::ColorConvertFloat4ToU32(pal.accent_primary), meta.c_str(), nullptr, text_w);
    dl->AddText(sf, sf->FontSize * 0.88f, ImVec2(p.x + 12.0f, p.y + height - hand_h - 10.0f),
                ImGui::ColorConvertFloat4ToU32(pal.ink_secondary), puzzle.hand_code.c_str(), nullptr, text_w);

    dl->PopClipRect();
    return clicked;
}

} // namespace

void render_puzzle_bank_view(AppController& app) {
    const auto& pal = palette();
    const auto& layout = LayoutContext::current();
    const float tap = layout.min_tap_target();
    const float s = ui_scale();
    ImFont* hf = safe_font(fonts().heading);
    ImFont* bf = safe_font(fonts().bold);
    ImFont* pf = safe_font(fonts().body);
    ImFont* sf = safe_font(fonts().small);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 win_pos = ImGui::GetWindowPos();
    ImVec2 win_size = ImGui::GetWindowSize();
    dl->AddRectFilled(win_pos, ImVec2(win_pos.x + win_size.x, win_pos.y + win_size.y),
                      ImGui::ColorConvertFloat4ToU32(pal.drawer_bg));

    const float pad_x = std::clamp(win_size.x * 0.03f, 14.0f, 32.0f);
    ImGui::SetCursorPos(ImVec2(pad_x, 16.0f));
    const float content_w = std::max(1.0f, win_size.x - pad_x * 2.0f);

    // 1. Header row: back button + title + ruleset badge
    {
        float pw = std::max(104.0f, sf->FontSize * 6.5f);
        float ph = std::max({34.0f, sf->FontSize * 2.0f, tap});
        ImVec2 p = ImGui::GetCursorScreenPos();
        if (accepted_tap(ImGui::InvisibleButton("##puzzle_back_lobby", ImVec2(pw, ph)))) {
            app.set_scene(AppScene::HomeLobby);
        }
        bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddRectFilled(p, ImVec2(p.x + pw, p.y + ph),
                          ImGui::ColorConvertFloat4ToU32(hov ? pal.card_hover : pal.card_bg), ph * 0.5f);
        dl->AddRect(p, ImVec2(p.x + pw, p.y + ph), ImGui::ColorConvertFloat4ToU32(pal.hairline), ph * 0.5f);
        ImU32 ic = ImGui::ColorConvertFloat4ToU32(hov ? pal.ink_primary : pal.ink_secondary);
        draw_icon_back(dl, ImVec2(p.x + 17.0f, p.y + ph * 0.5f), 10.5f, ic);
        dl->AddText(sf, sf->FontSize, ImVec2(p.x + 31.0f, p.y + (ph - sf->FontSize) * 0.5f), ic, "返回大厅");

        const float gear_x = win_size.x - pad_x - tap;
        ImGui::SetCursorPos(ImVec2(gear_x, 16.0f));
        const auto gp = ImGui::GetCursorScreenPos();
        if (accepted_tap(ImGui::InvisibleButton("##puzzle_settings", {tap, tap}))) ui_state_for(app).overlays.settings_open = true;
        draw_icon_gear(dl, {gp.x + tap * 0.5f, gp.y + tap * 0.5f}, 7.5f,
                       ImGui::ColorConvertFloat4ToU32(pal.ink_secondary));

        const float title_w = hf->CalcTextSizeA(hf->FontSize, FLT_MAX, 0, "题库闯关").x;
        const bool inline_title = pad_x + pw + 14.0f + title_w + 8.0f <= gear_x;
        const float title_x = inline_title ? pad_x + pw + 14.0f : pad_x;
        const float title_y = inline_title ? 16.0f + (ph - hf->FontSize) * 0.5f : 16.0f + ph + 8.0f;
        ImGui::SetCursorPos({title_x, title_y});
        ImGui::PushFont(hf);
        ImGui::TextColored(pal.ink_primary, "题库闯关");
        ImGui::PopFont();

        const auto& repo = app.puzzle_repo();
        const PuzzleStats st = repo.compute_stats();
        const std::string rs_short = app.active_ruleset() ? app.active_ruleset()->short_name() : "四川麻将";
        const std::string rs_id = app.active_ruleset() ? app.active_ruleset()->id() : "sichuan";
        char scope_buf[96];
        std::snprintf(scope_buf, sizeof(scope_buf), "%s · %d 题", rs_short.c_str(), st.total);
        const float scope_w = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0, scope_buf).x + 24.0f;
        if (title_x + title_w + 12.0f + scope_w <= (inline_title ? gear_x : win_size.x - pad_x)) {
            ImGui::SameLine(0.0f, 12.0f);
            draw_pill_badge(scope_buf, rs_id == "sichuan" ? pal.kb_personal : pal.kb_general, 0.18f);
        }

        // Progress and actions share a row only if both fit at the current font size.
        ImGui::SetCursorPos({pad_x, std::max(16.0f + ph, title_y + hf->FontSize) + 10.0f});
        const float action_btn_h = std::max({36.0f, pf->FontSize * 2.1f, tap});
        char retry_lbl[64], prog_buf[128];
        std::snprintf(retry_lbl, sizeof(retry_lbl), "重刷错题 (%d)", st.wrong_pending);
        std::snprintf(prog_buf, sizeof(prog_buf), "已通关 %d / %d（最优 %d · 错题 %d）",
                      st.passed, st.total, st.optimal_passed, st.wrong_pending);
        const float inner_w = std::max(1.0f, content_w - 32.0f);
        const float btn1_w = std::min(inner_w, std::max(108.0f, ImGui::CalcTextSize("继续闯关").x + 28.0f));
        const float btn2_w = std::min(inner_w, std::max(118.0f, ImGui::CalcTextSize(retry_lbl).x + 28.0f));
        const float text_w = bf->CalcTextSizeA(bf->FontSize, FLT_MAX, 0, prog_buf).x;
        const bool compact_stack = content_w < 540.0f * layout.density || text_w + btn1_w + btn2_w + 42.0f > inner_w;
        const bool wrap_buttons = btn1_w + btn2_w + 10.0f > inner_w;
        const float text_h = bf->CalcTextSizeA(bf->FontSize, FLT_MAX, inner_w, prog_buf).y;
        const float summary_h = compact_stack ? 49.0f + text_h + action_btn_h +
                                   (wrap_buttons ? action_btn_h + 8.0f : 0.0f) : 78.0f * s;
        ImVec2 sum_p = ImGui::GetCursorScreenPos();
        dl->AddRectFilled(sum_p, ImVec2(sum_p.x + content_w, sum_p.y + summary_h),
                          ImGui::ColorConvertFloat4ToU32(pal.card_bg), 12.0f);
        dl->AddRect(sum_p, ImVec2(sum_p.x + content_w, sum_p.y + summary_h),
                    ImGui::ColorConvertFloat4ToU32(pal.hairline), 12.0f);
        const float btns_x = compact_stack ? sum_p.x + 16.0f : sum_p.x + content_w - btn1_w - btn2_w - 28.0f;
        dl->PushClipRect(sum_p, ImVec2(sum_p.x + content_w - 8.0f, sum_p.y + summary_h), true);
        dl->AddText(bf, bf->FontSize, ImVec2(sum_p.x + 16.0f, sum_p.y + 13.0f),
                    ImGui::ColorConvertFloat4ToU32(pal.ink_primary), prog_buf, nullptr, inner_w);

        const float bar_w = compact_stack
            ? (content_w - 32.0f)
            : std::max(80.0f, btns_x - sum_p.x - 34.0f);
        const float bar_x = sum_p.x + 16.0f;
        const float bar_y = sum_p.y + 20.0f + text_h;
        const float bar_h = 7.0f;
        dl->AddRectFilled(ImVec2(bar_x, bar_y), ImVec2(bar_x + bar_w, bar_y + bar_h),
                          ImGui::ColorConvertFloat4ToU32(pal.rail_bg), bar_h * 0.5f);
        if (st.total > 0 && st.passed > 0) {
            float ratio = std::clamp(static_cast<float>(st.passed) / static_cast<float>(st.total), 0.0f, 1.0f);
            dl->AddRectFilled(ImVec2(bar_x, bar_y), ImVec2(bar_x + std::max(bar_h, bar_w * ratio), bar_y + bar_h),
                              ImGui::ColorConvertFloat4ToU32(pal.sem_optimal), bar_h * 0.5f);
        }
        dl->PopClipRect();

        const float btns_y = compact_stack
            ? (bar_y + bar_h + 12.0f)
            : (sum_p.y + (summary_h - action_btn_h) * 0.5f);

        ImGui::SetCursorScreenPos(ImVec2(btns_x, btns_y));
        ImGui::PushStyleColor(ImGuiCol_Button, pal.accent_primary);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.accent_hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.accent_active);
        ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_ink);
        if (accepted_tap(ImGui::Button("继续闯关##puzzle_continue", ImVec2(btn1_w, action_btn_h)))) {
            auto rec = repo.first_recommended_puzzle(false);
            if (rec.has_value()) app.start_puzzle_level(rec->id, false);
        }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::PopStyleColor(4);

        ImGui::SetCursorScreenPos(wrap_buttons ? ImVec2(btns_x, btns_y + action_btn_h + 8.0f)
                                               : ImVec2(btns_x + btn1_w + 10.0f, btns_y));
        const bool has_wrong = st.wrong_pending > 0;
        if (!has_wrong) ImGui::BeginDisabled();
        if (accepted_tap(ImGui::Button((std::string(retry_lbl) + "##puzzle_retry_wrong").c_str(), ImVec2(btn2_w, action_btn_h)))) {
            auto rec = repo.first_recommended_puzzle(true);
            if (rec.has_value()) app.start_puzzle_level(rec->id, true);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && has_wrong) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (!has_wrong) ImGui::EndDisabled();

        ImGui::SetCursorScreenPos(ImVec2(sum_p.x, sum_p.y + summary_h + 10.0f));
    }

    auto& bank_ui = ui_state_for(app).puzzle_bank;

    // 3. Wrapping category/status filter chips
    {
        float cursor_x = pad_x;
        float cursor_y = ImGui::GetCursorPosY();
        const float row_h = std::max(tap, sf->FontSize * 1.85f);
        const float gap_x = 8.0f;
        const float gap_y = 6.0f;
        const float max_x = pad_x + content_w;
        ImGui::PushFont(sf);
        for (const auto& spec : kFilterSpecs) {
            const float chip_w = std::max(64.0f, ImGui::CalcTextSize(spec.label).x + 2.0f * ImGui::GetStyle().FramePadding.x);
            if (cursor_x > pad_x && cursor_x + chip_w > max_x) {
                cursor_x = pad_x;
                cursor_y += row_h + gap_y;
            }
            ImGui::SetCursorPos(ImVec2(cursor_x, cursor_y));
            const bool active = (bank_ui.selected_filter == spec.filter);
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button, pal.accent_primary);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.accent_hover);
                ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_ink);
            } else {
                ImGui::PushStyleColor(ImGuiCol_Button, pal.card_bg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.card_hover);
                ImGui::PushStyleColor(ImGuiCol_Text, pal.ink_primary);
            }
            const std::string cid = std::string(spec.label) + "##puzzle_filter_" + std::to_string(static_cast<int>(spec.filter));
            if (accepted_tap(ImGui::Button(cid.c_str(), ImVec2(chip_w, row_h)))) {
                bank_ui.selected_filter = spec.filter;
            }
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::PopStyleColor(3);
            cursor_x += chip_w + gap_x;
        }
        ImGui::PopFont();
        ImGui::SetCursorPos(ImVec2(pad_x, cursor_y + row_h + 10.0f));
    }

    // 4. Scrollable responsive grid of levels
    const auto visible_items = app.puzzle_repo().list_visible(bank_ui.selected_filter);
    const float scroll_h = std::max(1.0f, win_size.y - ImGui::GetCursorPosY() - 14.0f);
    ImGui::SetCursorPosX(pad_x);
    ImGui::BeginChild("##puzzle_grid_scroll", ImVec2(content_w, scroll_h), false,
                      ImGuiWindowFlags_AlwaysVerticalScrollbar);
    {
        if (visible_items.empty()) {
            ImGui::Dummy(ImVec2(0.0f, 18.0f));
            ImGui::TextColored(pal.ink_secondary, "当前筛选条件下暂无题卡。");
        } else {
            const float avail_grid_w = std::max(1.0f, ImGui::GetContentRegionAvail().x - 2.0f);
            const float gap = 10.0f;
            const float min_card_w = std::max(168.0f, sf->FontSize * 11.2f);
            int cols = std::max(1, static_cast<int>((avail_grid_w + gap) / (min_card_w + gap)));
            if (layout.viewport == ViewportClass::MediumTablet) cols = std::min(2, cols);
            if (layout.viewport == ViewportClass::CompactPortrait) cols = 1;
            const float card_w = (avail_grid_w - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
            const float min_card_h = std::max(84.0f, bf->FontSize + sf->FontSize * 2.4f + 34.0f);
            const bool show_void_badge =
                !app.active_ruleset() || app.active_ruleset()->id() == "sichuan";
            const float wrap = std::max(1.0f, card_w - 24.0f);
            std::vector<std::string> labels;
            labels.reserve(cols);
            for (size_t row = 0; row < visible_items.size(); row += cols) {
                labels.clear();
                float height = min_card_h;
                for (size_t i = row; i < std::min(visible_items.size(), row + cols); ++i) {
                    const auto& item = *visible_items[i];
                    labels.push_back(puzzle_metadata(item, show_void_badge));
                    const float meta_h = sf->CalcTextSizeA(sf->FontSize * 0.92f, FLT_MAX, wrap, labels.back().c_str()).y;
                    const float hand_h = sf->CalcTextSizeA(sf->FontSize * 0.88f, FLT_MAX, wrap, item.hand_code.c_str()).y;
                    height = std::max(height, 32.0f + bf->FontSize + meta_h + hand_h);
                }
                for (size_t col = 0; col < labels.size(); ++col) {
                    if (col) ImGui::SameLine(0.0f, gap);
                    const auto& item = *visible_items[row + col];
                    const int index = bank_ui.selected_filter == PuzzleFilter::All ? static_cast<int>(row + col + 1)
                                                                           : app.puzzle_repo().visible_index_of(item.id);
                    if (draw_puzzle_level_card(item, index > 0 ? index : item.source_id,
                                               app.puzzle_repo().get_progress(item.id), labels[col], card_w, height))
                        app.start_puzzle_level(item.id, bank_ui.selected_filter == PuzzleFilter::Failed);
                }
            }
        }
    }
    ImGui::EndChild();
}

} // namespace mt::ui
