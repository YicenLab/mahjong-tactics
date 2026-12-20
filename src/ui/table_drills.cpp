#include "ui/table_internal.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <array>

namespace mt::ui::table_detail {

using widgets::small_font;
using widgets::bold_font;
using widgets::wrapped;
using widgets::action_height;
using widgets::button_width;
using widgets::item_end_local;
using widgets::felt_button;

void table_review_actions(AppController& app, float width, float pad, float y, AfterFrame& action) {
    const auto& c = LayoutContext::current();
    ImGui::PushFont(small_font());
    const float h = action_height(40.0f * c.density);
    const bool puzzle = app.is_curated_puzzle_active();
    const char* prev = "上一关##puzzle_prev_btn";
    const char* next = c.show_shortcuts() ? (puzzle ? "下一关 (Space)###table_next" : "下一题 (Space)###table_next")
                                          : (puzzle ? "下一关###table_next" : "下一题###table_next");
    const char* bookmark = app.current_bookmarked ? "已收藏到错题本" :
        (c.show_shortcuts() ? "收藏到错题本 (S)" : "收藏到错题本");
    const float gap = 8.0f * c.density;
    const float max_w = width - 2.0f * pad;
    float pw = std::min(button_width(prev), max_w);
    float nw = std::min(button_width(next), max_w);
    float bw = std::min(button_width(bookmark), max_w);
    float total = nw + bw + gap + (puzzle ? pw + gap : 0.0f);
    if (total > max_w) {
        next = puzzle ? "下一关###table_next" : "下一题###table_next";
        bookmark = app.current_bookmarked ? "已收藏" : "收藏";
        nw = std::min(button_width(next), max_w);
        bw = std::min(button_width(bookmark), max_w);
        total = nw + bw + gap + (puzzle ? pw + gap : 0.0f);
    }
    if (total <= max_w) ImGui::SetCursorPos({(width - total) * 0.5f, y});
    else ImGui::SetCursorPos({pad, y});
    auto place = [&](float w) {
        if (item_end_local().x + gap + w <= width - pad) ImGui::SameLine(0.0f, gap);
        else ImGui::SetCursorPosX(pad);
    };
    if (felt_button(next, nw, h, true)) action = AfterFrame::Next;
    if (puzzle) {
        place(pw);
        if (felt_button(prev, pw, h)) action = AfterFrame::Previous;
    }
    place(bw);
    ImGui::BeginDisabled(app.current_bookmarked);
    if (felt_button(bookmark, bw, h, false, app.current_bookmarked)) app.bookmark_current_to_mistakes();
    ImGui::EndDisabled();
    ImGui::PopFont();
}

void discard_hand(AppController& app, TableUiState& state, std::vector<TileId> tiles, float width, float height, float y, float pad,
                  bool reduced, bool desktop_buttons, AfterFrame& action,
                  PureHandSpacing pure_spacing, float align_w) {
    const auto& sc = app.current_scenario();
    const auto& p = palette();
    const auto& c = LayoutContext::current();
    const float d = c.density;
    const bool revealed = app.has_revealed();
    const bool confirm = app.config().confirm_discard_for(c.pointer == PointerMode::Touch);
    TileId drawn = sc.self_hand.drawn_tile;
    if (const auto it = std::find(tiles.begin(), tiles.end(), drawn); is_valid_tile(drawn) && it != tiles.end()) tiles.erase(it);
    else drawn = kInvalidTile;
    const bool compact_readonly = revealed && reduced;
    const size_t total_tiles = tiles.size() + (is_valid_tile(drawn) ? 1u : 0u);
    HandRows rows{};
    float hand_h = 0.0f;
    if (!compact_readonly) {
        rows = hand_rows(width - 2.0f * pad, is_valid_tile(drawn), revealed, false);
        hand_h = rows.height(total_tiles);
    }
    const auto preview = app.preview_candidate_tile();
    const auto& rev = app.current_review();

    const DiscardCandidate* preview_cand = nullptr;
    if (revealed) {
        const auto it = std::find_if(rev.analysis.candidates.begin(), rev.analysis.candidates.end(),
                                     [preview](const auto& candidate) { return candidate.tile == preview; });
        if (it != rev.analysis.candidates.end() && !(reduced && height < 110.0f * d)) preview_cand = &(*it);
    }

    auto draw_melds_line = [&](float line_y) {
        if (sc.self_hand.melds.empty() || reduced) return line_y;
        ImGui::SetCursorPos({pad, line_y});
        ImGui::PushFont(small_font());
        const bool kong = std::any_of(sc.self_hand.melds.begin(), sc.self_hand.melds.end(), [](const Meld& m) {
            return m.type == MeldType::AnGang || m.type == MeldType::MingGang;
        });
        const bool endgame = kong && sc.visible_pool.wall_remaining <= 16;
        center_line(state, "我方副露：" + meld_summary(sc.self_hand.melds) + (endgame ? "（无叫须退税）" : ""),
                    width - 2.0f * pad, p.accent_primary);
        ImGui::PopFont();
        return item_end_local().y + 6.0f * d;
    };

    const float badge_gap = revealed ? (compact_readonly ? 26.0f : 34.0f) * d : 7.0f * d;
    if (sc.pure_hand_mode && !reduced) {
        if (preview_cand) {
            const bool compact_tray = c.low_height();
            const float tray_top = y + pure_spacing.card_to_tray;
            const float tray_gap = pure_spacing.tray_to_hand > 0.0f ? pure_spacing.tray_to_hand : badge_gap;
            const float action_gap = pure_spacing.hand_to_actions > 0.0f ? pure_spacing.hand_to_actions : 24.0f * d;
            const float actions_reserve = (desktop_buttons && revealed)
                ? (action_height(40.0f * d) + action_gap + 10.0f * d)
                : (is_valid_tile(drawn) ? 20.0f : 10.0f) * d;
            const float avail_for_tray = height - tray_top - hand_h - tray_gap - actions_reserve;
            const auto tray_mode = pick_ukeire_tray_mode(width, pad, avail_for_tray, compact_tray, *preview_cand, align_w);
            ImGui::SetCursorPos({pad, tray_top});
            ukeire_preview(state, *preview_cand, width, pad, tray_mode, compact_tray, align_w);
            y = item_end_local().y;
        }
        y = draw_melds_line(y);
        if (!revealed && confirm && c.pointer == PointerMode::Touch) {
            const auto tip = is_valid_tile(app.selected_hand_tile) ? "再点一次，打出 " + tile_to_zh(app.selected_hand_tile)
                                                                   : std::string("点一张手牌选中，再点一次打出");
            ImGui::SetCursorPos({pad, y + 6.0f * d});
            ImGui::PushFont(small_font());
            center_line(state, tip, width - 2.0f * pad, is_valid_tile(app.selected_hand_tile) ? p.accent_primary : p.felt_text_muted);
            ImGui::PopFont();
            y = item_end_local().y;
        }
        const float min_y = y + (revealed ? (pure_spacing.tray_to_hand > 0.0f ? pure_spacing.tray_to_hand : badge_gap) : 18.0f * d);
        const float bottom_anchor = height - hand_h - (desktop_buttons && revealed ? 78.0f * d : (is_valid_tile(drawn) ? 23.0f : 16.0f) * d);
        y = revealed ? min_y : std::clamp(min_y + 18.0f * d, min_y, std::max(min_y, bottom_anchor));
    } else if (compact_readonly) {
        const float footer_reserve = desktop_buttons
            ? (action_height(40.0f * d) + 22.0f * d)
            : (is_valid_tile(drawn) ? 30.0f : 20.0f) * d;
        const float avail_h = std::max(1.0f, height - y - footer_reserve);
        const auto plan = solve_compact_review_layout(width, pad, avail_h, total_tiles, is_valid_tile(drawn), preview_cand, d);
        rows = plan.rows;
        hand_h = rows.height(total_tiles);
        if (preview_cand) {
            const float group_h = plan.tray.est_h + plan.badge_gap + hand_h;
            const float group_top = y + std::max(2.0f * d, (avail_h - group_h) * 0.42f);
            ImGui::SetCursorPos({pad, group_top});
            ukeire_preview(state, *preview_cand, width, pad, plan.tray_mode, true);
            y = std::max(item_end_local().y + plan.badge_gap, group_top + plan.tray.est_h + plan.badge_gap);
        } else {
            y = std::max(y + 12.0f * d, y + (avail_h - hand_h) * 0.5f);
        }
    } else {
        y = draw_melds_line(y);
        const float footer = desktop_buttons && revealed ? 78.0f * d : (is_valid_tile(drawn) ? 23.0f : 16.0f) * d;
        float hand_y = std::max(y + (revealed ? badge_gap : 7.0f * d), height - hand_h - footer);
        if (preview_cand) {
            const float avail_for_tray = hand_y - y - badge_gap - 4.0f * d;
            const auto tray_mode = reduced
                ? UkeireTrayMode::TextOnly
                : pick_ukeire_tray_mode(width, pad, avail_for_tray, false, *preview_cand);
            const std::string tray_lbl = ukeire_tray_label(*preview_cand, tray_mode == UkeireTrayMode::Inline);
            const auto tray_m = measure_ukeire_tray(width, pad, tray_mode, false,
                                                    static_cast<int>(preview_cand->ukeire.tiles.size()), 0.0f, tray_lbl.c_str());
            const float tray_y = std::max(y + 4.0f * d, hand_y - tray_m.est_h - badge_gap);
            ImGui::SetCursorPos({pad, tray_y});
            ukeire_preview(state, *preview_cand, width, pad, tray_mode, false);
            hand_y = std::max(hand_y, item_end_local().y + badge_gap);
        }
        if (!revealed && confirm && c.pointer == PointerMode::Touch) {
            const auto tip = is_valid_tile(app.selected_hand_tile) ? "再点一次，打出 " + tile_to_zh(app.selected_hand_tile)
                                                                   : std::string("点一张手牌选中，再点一次打出");
            ImGui::SetCursorPos({pad, std::max(y, hand_y - 36.0f * d)});
            ImGui::PushFont(small_font());
            center_line(state, tip, width - 2.0f * pad, is_valid_tile(app.selected_hand_tile) ? p.accent_primary : p.felt_text_muted);
            ImGui::PopFont();
            hand_y = std::max(hand_y, item_end_local().y + 7.0f * d);
        }
        y = hand_y;
    }

    paint_hand(state, tiles, rows, width, y, drawn, [&](TileId id, int index, bool drawn_tile, TileVisualOptions op) {
        op.interactive = !app.has_revealed();
        op.is_void_suit = sc.self_void_suit != Suit::None && tile_suit(id) == sc.self_void_suit;
        if (!revealed) {
            if (app.puzzle_focus_hint && sc.pure_hand_mode && !sc.focus_hint_tiles.empty()) {
                op.highlighted = std::find(sc.focus_hint_tiles.begin(), sc.focus_hint_tiles.end(), id) != sc.focus_hint_tiles.end();
                op.dimmed = !op.highlighted;
            }
            if (confirm && app.selected_hand_tile == id) op.highlighted = op.lifted = true;
        } else {
            if (id == preview && (is_valid_tile(app.hovered_candidate_tile) || is_valid_tile(app.selected_candidate_tile)))
                op.highlighted = op.lifted = true;
            if (id == rev.analysis.best_combined_tile) op.badge = TileBadge::Optimal;
            else if (id == rev.user_discard) op.badge = TileBadge::Selected;
            else if (!sc.pure_hand_mode && sc.phase != RoundPhase::Opening &&
                     std::any_of(rev.analysis.candidates.begin(), rev.analysis.candidates.end(),
                                 [id](const auto& x) { return x.tile == id && x.safety == SafetyLevel::HighDangerBigHand; }))
                op.badge = TileBadge::Danger;
        }
        if (drawn_tile) op.sub_label = "摸";
        const auto uid = drawn_tile ? std::string("hand_drawn") : "hand_" + std::to_string(index);
        if (draw_tile_widget(uid.c_str(), id, op)) {
            if (!confirm || app.selected_hand_tile == id) app.submit_discard(id);
            else app.selected_hand_tile = id;
        }
    });
    if (desktop_buttons && revealed) {
        const float action_gap = pure_spacing.hand_to_actions > 0.0f ? pure_spacing.hand_to_actions : 24.0f * d;
        const float btn_y = sc.pure_hand_mode && !reduced
            ? y + hand_h + action_gap
            : std::max(height - action_height(40.0f * d) - 14.0f * d, y + hand_h + (reduced ? 14.0f : 22.0f) * d);
        table_review_actions(app, width, pad, btn_y, action);
    } else {
        ImGui::Dummy({0, is_valid_tile(drawn) ? 14.0f * d : 4.0f * d});
    }
}

void group_hand(AppController& app, TableUiState& state, const std::vector<TileId>& hand, float width, float y, float pad, bool swapping,
                bool compact_readonly, float avail_h) {
    const auto& c = LayoutContext::current();
    const auto& p = palette();
    const auto& sc = app.current_scenario();
    const float d = c.density;
    const bool revealed = app.has_revealed();
    auto& selected = app.swap_selected_indices;
    std::array<int, kMaxTileTypes> copies{};
    if (swapping && revealed) for (const auto t : app.current_review().swap_three_report.recommended_tiles)
        if (is_valid_tile(t)) ++copies[t];
    auto rows = hand_rows(width - 2.0f * pad, false, revealed && swapping, compact_readonly);
    if (compact_readonly) fit_compact_rows(rows, hand.size(), avail_h, 22.0f * d, d);
    const auto tile = [&](TileId t, int i, bool, TileVisualOptions vo) {
        const auto iterator = std::find(selected.begin(), selected.end(), i);
        const bool on = iterator != selected.end();
        vo.interactive = swapping && !revealed;
        vo.lifted = vo.highlighted = on;
        if (revealed) {
            if (!swapping) vo.is_void_suit = tile_suit(t) == app.current_review().dingque_report.recommended_void;
            else if (copies[t] > 0) { --copies[t]; vo.badge = TileBadge::Optimal; }
            else if (on) vo.badge = TileBadge::Selected;
        }
        if (draw_tile_widget(((swapping ? "sw3_t_" : "dq_t_") + std::to_string(i)).c_str(), t, vo)) {
            if (on) selected.erase(iterator);
            else {
                if (!selected.empty() && tile_suit(hand[selected.front()]) != tile_suit(t)) selected.clear();
                if (selected.size() < 3) selected.push_back(i);
            }
        }
    };
    if (c.viewport == ViewportClass::CompactPortrait && !revealed) {
        for (int k = 0; k < 3; ++k) {
            const Suit suit = static_cast<Suit>(k);
            std::vector<TileId> group;
            int first = 0;
            for (size_t i = 0; i < hand.size(); ++i) if (tile_suit(hand[i]) == suit) {
                if (group.empty()) first = static_cast<int>(i);
                group.push_back(hand[i]);
            }
            if (group.empty()) continue;
            ImGui::SetCursorPos({pad, y});
            ImGui::PushFont(small_font());
            wrapped(p.felt_text_muted, suit_to_zh(suit) + " · " + std::to_string(sc.self_hand.count_suit(suit)) + " 张");
            ImGui::PopFont();
            paint_hand(state, group, rows, width, ImGui::GetCursorPosY() + 4.0f * c.density, kInvalidTile,
                       [&](TileId t, int index, bool drawn, TileVisualOptions v) { tile(t, first + index, drawn, v); });
            y = ImGui::GetCursorPosY() + 6.0f * c.density;
        }
    } else {
        paint_hand(state, hand, rows, width, y, kInvalidTile, tile);
    }
}

void dingque_actions(AppController& app, float width, float pad) {
    const auto& c = LayoutContext::current();
    const auto& sc = app.current_scenario();
    const float gap = 8.0f * c.density, full = width - 2.0f * pad;
    const bool revealed = app.has_revealed();
    if (revealed) return;
    const float min_w = button_width("缺万 (13张)", 12.0f * c.density);
    const int cols = std::clamp(static_cast<int>((full + gap) / (min_w + gap)), 1, 3);
    const float bw = (full - (cols - 1) * gap) / cols;
    ImGui::PushFont(small_font());
    for (int i = 0; i < 3; ++i) {
        if (i % cols != 0) ImGui::SameLine(0.0f, gap);
        else ImGui::SetCursorPosX(pad);
        const auto suit = static_cast<Suit>(i);
        const std::string label = "缺" + suit_to_zh(suit) + " (" + std::to_string(sc.self_hand.count_suit(suit)) + "张)";
        if (felt_button(label.c_str(), bw, action_height(48.0f * c.density)) && !app.has_revealed()) app.submit_dingque(suit);
    }
    ImGui::PopFont();
}

void swap_actions(AppController& app, TableUiState& state, const std::vector<TileId>& hand, float width, float pad) {
    if (app.has_revealed()) return;
    const auto& p = palette();
    const auto& c = LayoutContext::current();
    std::vector<TileId> chosen;
    for (const int i : app.swap_selected_indices) if (i >= 0 && static_cast<size_t>(i) < hand.size()) chosen.push_back(hand[i]);
    ImGui::SetCursorPosX(pad);
    center_line(state, "已选 " + std::to_string(chosen.size()) + " / 3 张" +
                (chosen.empty() ? "" : " · " + tiles_to_compact_zh(chosen)), width - 2.0f * pad, p.felt_text_muted);
    const bool ready = chosen.size() == 3;
    const char* label = c.show_shortcuts() ? "确认换出这 3 张 (Enter)###swap_confirm" : "确认换出这 3 张###swap_confirm";
    ImGui::SetCursorPosX(pad);
    ImGui::BeginDisabled(!ready);
    if (felt_button(label, width - 2.0f * pad, action_height(46.0f * c.density), ready)) app.submit_swap_three(chosen);
    ImGui::EndDisabled();
}

void tenpai_picker(AppController& app, float width, float pad) {
    const auto& c = LayoutContext::current();
    const float d = c.density;
    const float room = width - 2.0f * pad, gap = 4.0f * d;
    const float minimum = c.pointer == PointerMode::Touch ? c.min_tap_target() : 32.0f * d;
    const int fit = std::max(1, static_cast<int>((room + gap) / (minimum + gap)));
    const int columns = fit >= 9 ? 9 : std::min(5, fit);
    const float w = std::min(46.0f * d, (room - (columns - 1) * gap) / columns);
    const auto& rev = app.current_review();
    const auto& sc = app.current_scenario();
    auto& selected = app.tenpai_selected_waits;
    for (int s = 0; s < 3; ++s) {
        for (int r = 0; r < 9; ++r) {
            if (r % columns != 0) ImGui::SameLine(0.0f, gap);
            else {
                const int count = std::min(columns, 9 - r);
                ImGui::SetCursorPosX((width - count * (w + gap) + gap) * 0.5f);
            }
            const auto t = make_tile(static_cast<Suit>(s), r + 1);
            const auto it = std::find(selected.begin(), selected.end(), t);
            TileVisualOptions tile;
            tile.width = w; tile.height = std::max(46.0f * d, w * 1.38f);
            tile.interactive = !app.has_revealed();
            tile.highlighted = tile.lifted = it != selected.end();
            tile.dimmed = static_cast<Suit>(s) == sc.self_void_suit;
            if (app.has_revealed()) {
                const auto includes = [t](const auto& xs) { return std::find(xs.begin(), xs.end(), t) != xs.end(); };
                if (includes(rev.correct_waits)) tile.badge = TileBadge::Correct;
                else if (includes(rev.extra_wrong_waits)) tile.badge = TileBadge::Wrong;
                else if (includes(rev.missed_waits)) tile.badge = TileBadge::Missed;
            }
            if (draw_tile_widget(("tp_p_" + std::to_string(t)).c_str(), t, tile)) {
                if (it == selected.end()) selected.push_back(t);
                else selected.erase(it);
            }
        }
        ImGui::Spacing();
    }
    if (!app.has_revealed()) {
        ImGui::SetCursorPosX(pad);
        const char* submit = c.show_shortcuts() ? "提交全部听牌 (Enter)###tenpai_submit" : "提交全部听牌###tenpai_submit";
        if (felt_button(submit, room, action_height(46.0f * d), true))
            app.submit_tenpai_waits(selected);
    }
}

void meld_prompt(const TableScenario& sc, float width, float y, float pad, bool compact) {
    const auto& p = palette();
    const float d = LayoutContext::current().density;
    const auto& offer = sc.meld_opportunity;
    const auto name = offer.from_seat == 0 ? std::string("我方摸入第 4 张") : sc.opponents[std::clamp(offer.from_seat - 1, 0, 2)].name + "打出";
    if (compact) {
        ImGui::SetCursorPos({pad, y});
        ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8.0f * d, 4.0f * d});
        ImGui::BeginChild("##meld_prompt", {width - 2.0f * pad, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleVar();
        ImGui::PushFont(small_font());
        wrapped(p.accent_primary, name + "【" + tile_to_zh(offer.target_tile) + "】 · 碰杠抉择");
        ImGui::PopFont();
        ImGui::EndChild();
        ImGui::PopStyleColor();
        return;
    }
    ImGui::SetCursorPos({pad, y});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f * d, 8.0f * d});
    ImGui::BeginChild("##meld_prompt", {width - 2.0f * pad, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    TileVisualOptions o;
    o.width = 34.0f * d; o.height = 46.0f * d;
    draw_tile_widget("pg_target_tile", offer.target_tile, o);
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::PushFont(bold_font());
    wrapped(p.accent_primary, name + "【" + tile_to_zh(offer.target_tile) + "】 · 碰杠抉择");
    ImGui::PopFont();
    if (!sc.self_hand.melds.empty()) wrapped(p.felt_text_muted, "我方副露：" + meld_summary(sc.self_hand.melds));
    ImGui::EndGroup();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void meld_actions(AppController& app, float width, float pad) {
    if (app.has_revealed()) return;
    const auto& c = LayoutContext::current();
    const auto& actions = app.current_scenario().meld_opportunity.legal_actions;
    if (actions.empty()) return;
    const float gap = 8.0f * c.density, room = width - 2.0f * pad;
    float max = 0;
    std::vector<std::string> labels;
    ImGui::PushFont(small_font());
    for (size_t i = 0; i < actions.size(); ++i) {
        labels.push_back((c.show_shortcuts() ? std::to_string(i + 1) + " " : "") + meld_action_to_zh(actions[i]) + "###meld_" + std::to_string(static_cast<int>(actions[i])));
        max = std::max(max, button_width(labels.back().c_str()));
    }
    const int fit = std::max(1, static_cast<int>((room + gap) / (max + gap)));
    const int count = static_cast<int>(actions.size());
    const int cols = fit >= count ? count : std::min(2, fit);
    const float bw = (room - (cols - 1) * gap) / cols;
    for (int i = 0; i < count; ++i) {
        if (i % cols != 0) ImGui::SameLine(0.0f, gap);
        else ImGui::SetCursorPosX(pad);
        if (felt_button(labels[i].c_str(), bw, action_height(46.0f * c.density), actions[i] != MeldAction::Pass) && !app.has_revealed())
            app.submit_meld_decision(actions[i]);
    }
    ImGui::PopFont();
}

} // namespace mt::ui::table_detail
