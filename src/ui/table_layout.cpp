#include "ui/table_internal.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <cmath>

namespace mt::ui::table_detail {

using widgets::small_font;

namespace {

struct WaitTileFit {
    int show = 0;
    float tw = 0.0f;
    float overflow_w = 0.0f;
};

WaitTileFit fit_wait_tiles(float avail_w, float target_tw, float min_tw, float gap, int tile_count, float badge_w) {
    if (tile_count <= 0 || avail_w < min_tw) return {0, target_tw, 0.0f};
    const int cols = std::max(1, static_cast<int>((avail_w + gap) / (target_tw + gap)));
    if (tile_count <= cols) return {tile_count, target_tw, 0.0f};
    const float fit_tw = (avail_w - (tile_count - 1) * gap) / static_cast<float>(tile_count);
    if (fit_tw >= min_tw) return {tile_count, std::min(target_tw, fit_tw), 0.0f};

    // Reserve room for a +N overflow badge when wait tiles must be truncated.
    if (badge_w > 0.0f && avail_w >= min_tw + gap + badge_w) {
        const float tiles_room = avail_w - gap - badge_w;
        const int max_cols = std::max(1, static_cast<int>((tiles_room + gap) / (min_tw + gap)));
        const int show = std::min(tile_count - 1, max_cols);
        const float tw = std::clamp((tiles_room - (show - 1) * gap) / static_cast<float>(show), min_tw, target_tw);
        return {show, tw, badge_w};
    }
    return {std::min(tile_count, cols), std::min(target_tw, avail_w), 0.0f};
}

} // namespace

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
        if (room >= 500.0f * d) {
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
        const float w = std::clamp((room - (cols - 1) * gap - (eff_drawn_gap - gap)) / cols, 1.0f, 42.0f * d);
        return {w, w * 1.41f, gap, eff_drawn_gap, 22.0f * d, cols};
    }
    const bool portrait = c.viewport == ViewportClass::CompactPortrait;
    const bool roomy_wide = !portrait && room >= 920.0f * d;
    const float gap = (portrait || roomy_wide ? 4.0f : 3.0f) * d;
    float drawn_gap = (drawn ? (portrait ? 8.0f : 13.0f) : gap / d) * d;
    const float min = c.pointer == PointerMode::Touch ? c.min_tap_target() : 36.0f * d;
    int cols = portrait ? 7 : 14;
    const float target = (portrait ? 50.0f : (roomy_wide ? 62.0f : 58.0f)) * d;
    // Only exceptionally narrow work areas (or an unusually large DPI inset) need a third row.
    if (portrait) cols = std::clamp(static_cast<int>((room + gap - (drawn_gap - gap)) / (min + gap)), 1, cols);
    if (cols == 1) drawn_gap = gap;
    const float w = std::clamp((room - (cols - 1) * gap - (drawn_gap - gap)) / cols, 1.0f, target);
    return {w, w * 1.41f, gap, drawn_gap, (annotated ? 30.0f : 14.0f) * d, cols};
}

void fit_compact_rows(HandRows& rows, size_t count, float avail_h, float min_w, float density) {
    if (avail_h > 0.0f && rows.height(count) <= avail_h) return;
    rows.row_gap = std::min(rows.row_gap, 18.0f * density);
    if (avail_h <= 0.0f) {
        rows.w = std::min(rows.w, min_w);
        rows.h = rows.w * 1.41f;
        return;
    }
    const int row_count = std::max(1, (static_cast<int>(count) + rows.cols - 1) / rows.cols);
    const float max_tile_h = (avail_h - (row_count - 1) * rows.row_gap) / static_cast<float>(row_count);
    const float max_tile_w = max_tile_h / 1.41f;
    if (max_tile_w < rows.w) {
        rows.w = std::max(min_w, max_tile_w);
        rows.h = rows.w * 1.41f;
    }
}

std::string ukeire_tray_label(const DiscardCandidate& candidate, bool inline_mode) {
    if (inline_mode) {
        return "切 " + tile_to_zh(candidate.tile) + " · 进张 " +
               std::to_string(candidate.ukeire.ukeire_kinds) + "门/" +
               std::to_string(candidate.ukeire.remaining_count) + "张";
    }
    return "切 " + tile_to_zh(candidate.tile) + " · 进张 " +
           std::to_string(candidate.ukeire.ukeire_kinds) + " 门 / " +
           std::to_string(candidate.ukeire.remaining_count) + " 张";
}

UkeireTrayMetrics measure_ukeire_tray(float width, float pad, UkeireTrayMode mode, bool compact_tray, int tile_count,
                                      float align_w, const char* label) {
    const float d = LayoutContext::current().density;
    auto* sf = small_font();
    const float max_w = std::max(compact_tray ? 520.0f * d : 780.0f * d, align_w);
    const float tray_w = std::max(1.0f, std::min(width - 2.0f * pad, max_w));
    const char* badge_sample = tile_count >= 10 ? "+12" : "+9";
    const float badge_w = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, badge_sample).x + 10.0f * d;
    if (mode == UkeireTrayMode::Inline) {
        const float pad_x = std::min(10.0f * d, tray_w * 0.08f);
        const float pad_y = 4.0f * d;
        const float inner_w = std::max(1.0f, tray_w - 2.0f * pad_x);
        const float label_gap = 10.0f * d;
        const char* sample = label ? label : "切 七万 · 进张 14门/43张";
        const float lw = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, sample).x;
        const float tiles_avail = inner_w - lw - label_gap;
        const float target_tw = (compact_tray ? 22.0f : 30.0f) * d;
        const float gap = (compact_tray ? 3.0f : 5.0f) * d;
        const float sub_h = compact_tray
            ? std::clamp(sf->FontSize * 0.78f, 11.0f, 14.0f) + 2.0f * d
            : std::clamp(sf->FontSize * 0.82f, 12.0f, 16.0f) + 4.0f * d;
        const auto fit = fit_wait_tiles(tiles_avail, target_tw, 20.0f * d, gap, tile_count, badge_w);
        const float spacing_y = 2.0f * d;
        const float est_h = fit.show > 0
            ? (2.0f * pad_y + fit.tw * 1.4f + spacing_y + sub_h)
            : (2.0f * pad_y + sf->FontSize);
        return {tray_w, pad_x, pad_y, fit.tw, gap, sub_h, est_h, lw, fit.show, fit.show > 0, fit.overflow_w};
    }

    const bool text_only = (mode == UkeireTrayMode::TextOnly);
    const bool wide_tray = !compact_tray && tray_w >= 840.0f * d;
    const float pad_x = std::min((compact_tray ? 10.0f : (wide_tray ? 18.0f : 14.0f)) * d, tray_w * 0.1f);
    const float pad_y = (compact_tray ? 5.0f : (wide_tray ? 11.0f : 9.0f)) * d;
    const float inner_w = std::max(1.0f, tray_w - 2.0f * pad_x);
    const float target_tw = (compact_tray ? 26.0f : (wide_tray ? 42.0f : 38.0f)) * d;
    const float gap = (compact_tray ? 4.0f : (wide_tray ? 7.0f : 6.0f)) * d;
    const float sub_h = compact_tray
        ? std::clamp(sf->FontSize * 0.78f, 11.0f, 14.0f) + 2.0f * d
        : std::clamp(sf->FontSize * 0.82f, 12.0f, 16.0f) + 4.0f * d;

    const auto fit = text_only ? WaitTileFit{0, target_tw, 0.0f}
                               : fit_wait_tiles(inner_w, target_tw, 22.0f * d, gap, tile_count, badge_w);

    const float spacing_y = compact_tray ? 3.0f * d : ImGui::GetStyle().ItemSpacing.y;
    const float header_gap = (!compact_tray && fit.show > 0) ? 3.0f * d : 0.0f;
    float est_h = 2.0f * pad_y + sf->FontSize;
    if (fit.show > 0) est_h += header_gap + spacing_y + fit.tw * 1.4f + spacing_y + sub_h;
    return {tray_w, pad_x, pad_y, fit.tw, gap, sub_h, est_h, 0.0f, fit.show, false, fit.overflow_w};
}

UkeireTrayMode pick_ukeire_tray_mode(float width, float pad, float avail_h, bool compact_tray,
                                     const DiscardCandidate& candidate, float align_w) {
    const int n = static_cast<int>(candidate.ukeire.tiles.size());
    const std::string stacked_lbl = ukeire_tray_label(candidate, false);
    if (measure_ukeire_tray(width, pad, UkeireTrayMode::Stacked, compact_tray, n, align_w, stacked_lbl.c_str()).est_h <= avail_h) {
        return UkeireTrayMode::Stacked;
    }
    const std::string inline_lbl = ukeire_tray_label(candidate, true);
    const auto inline_m = measure_ukeire_tray(width, pad, UkeireTrayMode::Inline, compact_tray, n, align_w, inline_lbl.c_str());
    if (inline_m.show > 0 && inline_m.est_h <= avail_h) {
        return UkeireTrayMode::Inline;
    }
    return UkeireTrayMode::TextOnly;
}

void ukeire_preview(TableUiState& state, const DiscardCandidate& candidate, float width, float pad,
                    UkeireTrayMode mode, bool compact_tray, float align_w) {
    const auto& p = palette();
    const float d = LayoutContext::current().density;
    const std::string label = ukeire_tray_label(candidate, mode == UkeireTrayMode::Inline);
    const auto m = measure_ukeire_tray(width, pad, mode, compact_tray,
                                       static_cast<int>(candidate.ukeire.tiles.size()), align_w, label.c_str());
    const bool tight_spacing = m.inline_mode || compact_tray;
    ImGui::SetCursorPosX((width - m.tray_w) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {m.pad_x, m.pad_y});
    ImGui::BeginChild("##ukeire_tray", {m.tray_w, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (tight_spacing) ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {m.gap, m.inline_mode ? 2.0f * d : 3.0f * d});
    auto* sf = small_font();
    ImGui::PushFont(sf);
    const float inner_w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const int hidden = static_cast<int>(candidate.ukeire.tiles.size()) - m.show;
    const bool show_overflow = hidden > 0 && m.overflow_w > 0.0f;
    auto draw_wait_tiles = [&]() {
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
        if (show_overflow) {
            ImGui::SameLine(0.0f, m.gap);
            const float bh = m.tw * 1.4f;
            const ImVec2 bp = ImGui::GetCursorScreenPos();
            auto* dl = ImGui::GetWindowDrawList();
            const ImVec2 b_end(bp.x + m.overflow_w, bp.y + bh);
            dl->AddRectFilled(bp, b_end, ImGui::GetColorU32(p.felt_card_bg), 5.0f * d);
            dl->AddRect(bp, b_end, ImGui::GetColorU32(p.felt_border), 5.0f * d);
            const std::string badge = "+" + std::to_string(hidden);
            ImGui::PushFont(sf);
            const ImVec2 bsz = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, badge.c_str());
            ImGui::SetCursorScreenPos(ImVec2(bp.x + (m.overflow_w - bsz.x) * 0.5f, bp.y + (bh - bsz.y) * 0.5f));
            ImGui::TextColored(p.accent_primary, "%s", badge.c_str());
            ImGui::PopFont();
            ImGui::SetCursorScreenPos(bp);
            ImGui::Dummy({m.overflow_w, bh});
            mark_stage_content(state);
        }
        ImGui::Dummy({0.0f, m.sub_h});
    };
    const float overflow_extra = show_overflow ? (m.gap + m.overflow_w) : 0.0f;
    if (m.inline_mode && m.show > 0) {
        const float label_gap = 10.0f * d;
        const float row_w = m.show * m.tw + (m.show - 1) * m.gap + overflow_extra;
        const float group_w = m.label_w + label_gap + row_w;
        const float start_x = ImGui::GetCursorPosX() + std::max(0.0f, (inner_w - group_w) * 0.5f);
        const float start_y = ImGui::GetCursorPosY();
        ImGui::SetCursorPos({start_x, start_y + std::max(0.0f, (m.tw * 1.4f - sf->FontSize) * 0.5f)});
        ImGui::TextColored(p.accent_primary, "%s", label.c_str());
        mark_stage_content(state);
        ImGui::PopFont();
        ImGui::SetCursorPos({start_x + m.label_w + label_gap, start_y});
        draw_wait_tiles();
    } else {
        center_line(state, label, inner_w, p.accent_primary);
        ImGui::PopFont();
        if (m.show > 0) {
            if (!compact_tray) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f * d);
            const float row_w = m.show * m.tw + (m.show - 1) * m.gap + overflow_extra;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (inner_w - row_w) * 0.5f));
            draw_wait_tiles();
        }
    }
    if (tight_spacing) ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleColor();
    const ImVec2 win_min = ImGui::GetWindowPos();
    const ImVec2 win_max(win_min.x + ImGui::GetWindowSize().x, win_min.y + ImGui::GetWindowSize().y);
    const ImVec2 tray_min = ImGui::GetItemRectMin();
    const ImVec2 tray_max = ImGui::GetItemRectMax();
    const bool tray_fully_visible = tray_min.y >= win_min.y - 1.0f && tray_max.y <= win_max.y + 1.0f;
    int positive_waits = 0;
    for (const auto& wait : candidate.ukeire.tiles) {
        if (wait.remaining > 0) ++positive_waits;
    }
    if (tray_fully_visible && m.show > 0 && m.show >= positive_waits &&
        m.show >= static_cast<int>(candidate.ukeire.tiles.size())) {
        state.stage_ukeire_tiles_shown_for = candidate.tile;
    }
    mark_stage_content(state, 2.0f * d);
}

CompactReviewPlan solve_compact_review_layout(float width, float pad, float avail_h, size_t tile_count, bool drawn,
                                              const DiscardCandidate* preview_cand, float density) {
    const float room = std::max(1.0f, width - 2.0f * pad);
    const float min_single_w = 24.0f * density;

    HandRows single_row{};
    {
        const float gap = 2.0f * density;
        const float drawn_gap = (drawn ? 7.0f : 2.0f) * density;
        const float w = std::min((room - 13.0f * gap - (drawn_gap - gap)) / 14.0f, 38.0f * density);
        single_row = {w, w * 1.41f, gap, drawn_gap, 22.0f * density, 14};
    }

    HandRows two_row{};
    {
        const float gap = 3.0f * density;
        const float drawn_gap = (drawn ? 7.0f : 3.0f) * density;
        const float min_w = 28.0f * density;
        const int cols = std::clamp(static_cast<int>((room + gap - (drawn_gap - gap)) / (min_w + gap)), 1, 7);
        const float eff_drawn_gap = cols == 1 ? gap : drawn_gap;
        const float w = std::clamp((room - (cols - 1) * gap - (eff_drawn_gap - gap)) / cols, 1.0f, 42.0f * density);
        two_row = {w, w * 1.41f, gap, eff_drawn_gap, 22.0f * density, cols};
    }

    std::vector<HandRows> candidates;
    if (single_row.w >= min_single_w) candidates.push_back(single_row);
    candidates.push_back(two_row);

    auto pick_wider = [](const CompactReviewPlan& a, const CompactReviewPlan& b) {
        return b.rows.w > a.rows.w ? b : a;
    };

    if (!preview_cand) {
        CompactReviewPlan best;
        bool has_best = false;
        for (auto cand : candidates) {
            fit_compact_rows(cand, tile_count, avail_h, 22.0f * density, density);
            CompactReviewPlan plan{cand, UkeireTrayMode::TextOnly, {}, 0.0f};
            best = has_best ? pick_wider(best, plan) : plan;
            has_best = true;
        }
        return best;
    }

    // Tier 1: full stacked visual wait tray + unclipped hand tiles
    const float usable_h = std::max(1.0f, avail_h - 2.0f * density);
    {
        const std::string stacked_lbl = ukeire_tray_label(*preview_cand, false);
        const auto stacked_m = measure_ukeire_tray(width, pad, UkeireTrayMode::Stacked, true,
                                                   static_cast<int>(preview_cand->ukeire.tiles.size()), 0.0f, stacked_lbl.c_str());
        CompactReviewPlan best;
        bool found = false;
        for (auto cand : candidates) {
            float gap = 24.0f * density;
            if (stacked_m.est_h + gap + cand.height(tile_count) > usable_h) {
                gap = 20.0f * density;
                fit_compact_rows(cand, tile_count, usable_h - stacked_m.est_h - gap, 26.0f * density, density);
            }
            if (cand.w >= min_single_w && stacked_m.est_h + gap + cand.height(tile_count) <= usable_h) {
                CompactReviewPlan plan{cand, UkeireTrayMode::Stacked, stacked_m, gap};
                best = found ? pick_wider(best, plan) : plan;
                found = true;
            }
        }
        if (found) return best;
    }

    // Tier 2: compact single-row inline visual wait tray + unclipped hand tiles
    {
        const std::string inline_lbl = ukeire_tray_label(*preview_cand, true);
        const auto inline_m = measure_ukeire_tray(width, pad, UkeireTrayMode::Inline, true,
                                                  static_cast<int>(preview_cand->ukeire.tiles.size()), 0.0f, inline_lbl.c_str());
        if (inline_m.show > 0) {
            CompactReviewPlan best;
            bool found = false;
            for (auto cand : candidates) {
                float gap = 20.0f * density;
                if (inline_m.est_h + gap + cand.height(tile_count) > usable_h) {
                    gap = 18.0f * density;
                    fit_compact_rows(cand, tile_count, usable_h - inline_m.est_h - gap, 22.0f * density, density);
                }
                if (inline_m.est_h + gap + cand.height(tile_count) <= usable_h) {
                    CompactReviewPlan plan{cand, UkeireTrayMode::Inline, inline_m, gap};
                    best = found ? pick_wider(best, plan) : plan;
                    found = true;
                }
            }
            if (found) return best;
        }
    }

    // Tier 3: extreme-short fallback to text-only bar while still fitting hand rows cleanly
    {
        const std::string text_lbl = ukeire_tray_label(*preview_cand, false);
        const auto text_m = measure_ukeire_tray(width, pad, UkeireTrayMode::TextOnly, true,
                                                static_cast<int>(preview_cand->ukeire.tiles.size()), 0.0f, text_lbl.c_str());
        CompactReviewPlan best;
        bool has_best = false;
        const float gap = 20.0f * density;
        for (auto cand : candidates) {
            fit_compact_rows(cand, tile_count, usable_h - text_m.est_h - gap, 22.0f * density, density);
            CompactReviewPlan plan{cand, UkeireTrayMode::TextOnly, text_m, gap};
            best = has_best ? pick_wider(best, plan) : plan;
            has_best = true;
        }
        return best;
    }
}

PureHandSpacing compute_pure_hand_spacing(float avail_h, float prompt_h, float tray_h, float hand_h, float actions_h, bool revealed, float density) {
    PureHandSpacing out;
    const bool tight = avail_h < 420.0f * density;
    out.card_to_tray = revealed ? (tight ? 10.0f : 16.0f) * density : 0.0f;
    out.tray_to_hand = (revealed ? (tight ? 24.0f : 34.0f) : (tight ? 16.0f : 18.0f)) * density;
    out.hand_to_actions = (tight ? 16.0f : 24.0f) * density;
    const float base_h = prompt_h + tray_h + hand_h + actions_h + out.card_to_tray + out.tray_to_hand + out.hand_to_actions;
    const float slack = std::max(0.0f, avail_h - base_h);
    if (revealed) {
        out.card_to_tray += std::min(20.0f * density, slack * 0.06f);
        out.tray_to_hand += std::min(14.0f * density, slack * 0.05f);
        out.hand_to_actions += std::min(14.0f * density, slack * 0.05f);
    } else {
        out.tray_to_hand += std::min(18.0f * density, slack * 0.08f);
    }
    const float used = prompt_h + tray_h + hand_h + actions_h + out.card_to_tray + out.tray_to_hand + out.hand_to_actions;
    const float rem = std::max(0.0f, avail_h - used);
    if (rem > 20.0f * density) {
        out.top_offset = std::clamp(rem * 0.38f, 12.0f * density, 165.0f * density);
    }
    return out;
}

float landscape_review_width(ImVec2 total, float density) {
    constexpr float kQuestionMinWidth = 280.0f;
    const float side_w = std::min(total.x, std::max(340.0f * density, std::floor(total.x * 0.52f)));
    // Use a single pane if the leftover space cannot show a usable question.
    return total.x - side_w < kQuestionMinWidth * density ? total.x : side_w;
}

} // namespace mt::ui::table_detail
