#include "ui/table_view.hpp"
#include "ui/coach_drawer.hpp"
#include "ui/table_internal.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace mt::ui {
namespace {

using table_detail::AfterFrame;
using table_detail::center_line;
using table_detail::compute_pure_hand_spacing;
using table_detail::dingque_actions;
using table_detail::discard_hand;
using table_detail::fit_compact_rows;
using table_detail::group_hand;
using table_detail::hand_rows;
using table_detail::landscape_review_width;
using table_detail::mark_stage_content;
using table_detail::measure_ukeire_tray;
using table_detail::pick_ukeire_tray_mode;
using table_detail::ukeire_tray_label;
using table_detail::meld_actions;
using table_detail::meld_prompt;
using table_detail::paint_hand;
using table_detail::puzzle_prompt;
using table_detail::river_dialog;
using table_detail::situation;
using table_detail::swap_actions;
using table_detail::table_review_actions;
using table_detail::tenpai_picker;
using widgets::action_height;
using widgets::button_width;
using widgets::felt_button;
using widgets::item_end_local;
using widgets::small_font;

void hide_review(TableUiState& state) {
    state.review_closed = true;
    state.sheet_grabbed = false;
    state.backdrop_pressed = false;
    state.return_to_top = true;
}

float table_header(AppController& app, TableUiState& state, float width, float pad, bool show_title, bool offer_review, bool inline_title_only = false) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    const float d = ctx.density;
    const float top = 12.0f * d;
    const float tap = ctx.min_tap_target();
    const bool puzzle = app.is_curated_puzzle_active();
    auto* sf = small_font();
    const float ph = std::max({34.0f * d, tap, sf->FontSize + 14.0f * d});
    const float gear = std::max(36.0f * d, tap);
    const char* label = puzzle ? "返回题库" : "返回大厅";
    const float bw = std::min(width * 0.55f, sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0, label).x + 44.0f * d);
    auto* dl = ImGui::GetWindowDrawList();
    const auto color = [](const ImVec4& c) { return ImGui::GetColorU32(c); };
    ImGui::SetCursorPos({pad, top});
    auto pos = ImGui::GetCursorScreenPos();
    if (accepted_tap(ImGui::InvisibleButton("##hud_back", {bw, ph}, ImGuiButtonFlags_EnableNav)))
        app.set_scene(puzzle ? AppScene::PuzzleBank : AppScene::HomeLobby);
    const bool back_hot = ImGui::IsItemHovered() || (ImGui::GetIO().NavVisible && ImGui::IsItemFocused());
    if (back_hot) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    dl->AddRectFilled(pos, {pos.x + bw, pos.y + ph}, color(back_hot ? p.felt_hud_hover : p.felt_hud_bg), ph * 0.5f);
    draw_icon_back(dl, {pos.x + 17.0f * d, pos.y + ph * 0.5f}, 11.0f * d, color(p.felt_text_muted));
    dl->AddText(sf, sf->FontSize, {pos.x + 30.0f * d, pos.y + (ph - sf->FontSize) * 0.5f}, color(p.felt_text_main), label);

    const float gear_x = width - pad - gear;
    ImGui::SetCursorPos({gear_x, top});
    pos = ImGui::GetCursorScreenPos();
    if (accepted_tap(ImGui::InvisibleButton("##hud_menu", {gear, ph}, ImGuiButtonFlags_EnableNav))) ui_state_for(app).overlays.pause_menu_open = true;
    const bool gear_hot = ImGui::IsItemHovered() || (ImGui::GetIO().NavVisible && ImGui::IsItemFocused());
    if (gear_hot) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddRectFilled(pos, {pos.x + gear, pos.y + ph}, color(p.felt_hud_hover), ph * 0.5f);
    }
    draw_icon_gear(dl, {pos.x + gear * 0.5f, pos.y + ph * 0.5f}, 7.5f * d, color(gear_hot ? p.felt_text_main : p.felt_text_muted));

    float bottom = top + ph;
    float title_edge = gear_x;
    if (offer_review) {
        ImGui::PushFont(sf);
        const char* reopen = "查看复盘###reopen_review";
        const float gap = 8.0f * d;
        const float rw = std::min(button_width(reopen), width - 2.0f * pad);
        const float rh = std::max(ph, action_height(44.0f * d));
        const float rx = gear_x - gap - rw;
        const bool fits_inline = rx >= pad + bw + gap;
        ImGui::SetCursorPos({fits_inline ? rx : width - pad - rw, fits_inline ? top : bottom + gap});
        if (felt_button(reopen, rw, rh)) {
            state.review_closed = false;
            state.sheet_expanded = false;
            state.desktop_fraction = 1.0f; // Reopen at reading width, without reflowing during the entrance.
        }
        bottom = std::max(bottom, item_end_local().y);
        if (fits_inline) title_edge = rx;
        ImGui::PopFont();
    }
    if (show_title) {
        const auto& title = app.current_scenario().title;
        const float inline_x = pad + bw + 12.0f * d;
        const float title_w = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0, title.c_str()).x;
        const bool inline_title = inline_x + title_w + 8.0f * d <= title_edge;
        if (inline_title || (!puzzle && !inline_title_only)) {
            ImGui::SetCursorPos({inline_title ? inline_x : pad, inline_title ? top + (ph - sf->FontSize) * 0.5f : bottom + 6.0f * d});
            ImGui::PushFont(sf);
            ImGui::PushTextWrapPos(width - pad);
            ImGui::TextColored(p.felt_text_muted, "%s", title.c_str());
            mark_stage_content(state);
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            bottom = std::max(bottom, item_end_local().y);
        }
    }
    return bottom + 8.0f * d;
}

void render_stage(AppController& app, TableUiState& state, float width, float height, bool classic, bool reduced,
                  bool desktop_buttons, AfterFrame& action, int& river) {
    const auto& sc = app.current_scenario();
    const auto& p = palette();
    const auto& c = LayoutContext::current();
    const float d = c.density;
    const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float pad = std::min((classic ? 18.0f : 10.0f) * d, available * 0.06f);
    draw_stage_backdrop(ImGui::GetWindowDrawList(), ImGui::GetWindowPos(), {std::max(1.0f, width), std::max(1.0f, height)}, 10.0f * d, 14.0f * d);
    if (height < 70.0f * d && reduced) return; // Expanded reader can leave only a backdrop strip.
    const bool focused = sc.mode == DrillMode::Dingque || sc.mode == DrillMode::SwapThree || sc.mode == DrillMode::TenpaiSpeed;
    const bool meld = sc.mode == DrillMode::PengGangDecision;
    float y = table_header(app, state, available, pad, true,
                           app.has_revealed() && state.review_closed, reduced);
    const auto hand = sc.self_hand.to_sorted_tiles();
    table_detail::PureHandSpacing pure_spacing;
    float pure_align_w = 0.0f;
    if (!sc.pure_hand_mode && !focused) y = situation(state, sc, available, y, pad, classic, reduced, river);
    else if (sc.pure_hand_mode) {
        if (!reduced) {
            const float room = available - 2.0f * pad;
            const auto rows = hand_rows(room, is_valid_tile(sc.self_hand.drawn_tile), app.has_revealed());
            pure_align_w = rows.row_span(hand.size(), is_valid_tile(sc.self_hand.drawn_tile));
            const float hand_h = rows.height(hand.size());
            const float prompt_h = 104.0f * d;
            const float actions_h = (desktop_buttons && app.has_revealed()) ? (action_height(40.0f * d) + 14.0f * d) : 16.0f * d;
            float tray_h = 0.0f;
            if (app.has_revealed()) {
                const auto preview = app.preview_candidate_tile();
                const auto& cands = app.current_review().analysis.candidates;
                const auto it = std::find_if(cands.begin(), cands.end(), [preview](const auto& x) { return x.tile == preview; });
                if (it != cands.end()) {
                    const bool compact_tray = c.low_height();
                    const bool tight_stage = (height - y) < 420.0f * d;
                    const float base_gaps = (tight_stage ? 50.0f : 74.0f) * d;
                    const float avail_for_tray = height - y - prompt_h - hand_h - actions_h - base_gaps;
                    const auto tray_mode = pick_ukeire_tray_mode(available, pad, avail_for_tray, compact_tray, *it, pure_align_w);
                    const std::string tray_lbl = ukeire_tray_label(*it, tray_mode == table_detail::UkeireTrayMode::Inline);
                    tray_h = measure_ukeire_tray(available, pad, tray_mode, compact_tray,
                                                 static_cast<int>(it->ukeire.tiles.size()), pure_align_w, tray_lbl.c_str()).est_h;
                }
            }
            pure_spacing = compute_pure_hand_spacing(height - y, prompt_h, tray_h, hand_h, actions_h, app.has_revealed(), d);
            y += pure_spacing.top_offset;
        }
        y = puzzle_prompt(app, state, available, y + (classic ? 10.0f * d : 0.0f), pad, reduced, pure_align_w);
    } else if (!reduced) {
        ImGui::SetCursorPos({pad, y});
        ImGui::PushFont(small_font());
        center_line(state, sc.prompt_hint, available - 2.0f * pad, p.felt_text_muted);
        ImGui::PopFont();
        y = ImGui::GetCursorPosY() + 6.0f * d;
    }
    if (!focused && !meld) {
        discard_hand(app, state, hand, available, height, y, pad, reduced, desktop_buttons, action, pure_spacing, pure_align_w);
        return;
    }
    const bool compact_special = app.has_revealed() && reduced;
    if (sc.mode == DrillMode::Dingque || sc.mode == DrillMode::SwapThree) {
        if (classic && !app.has_revealed()) y = std::max(y, height * 0.30f);
        const float group_avail_h = height - y - (desktop_buttons && app.has_revealed() ? action_height(40.0f * d) + 28.0f * d : 16.0f * d);
        group_hand(app, state, hand, available, y + 10.0f * d, pad, sc.mode == DrillMode::SwapThree, compact_special, group_avail_h);
        ImGui::Spacing();
        if (sc.mode == DrillMode::SwapThree) swap_actions(app, state, hand, available, pad);
        else dingque_actions(app, available, pad);
    } else {
        if (meld) {
            meld_prompt(sc, available, y, pad, compact_special);
            y = ImGui::GetCursorPosY() + 8.0f * d;
        }
        auto rows = hand_rows(available - 2.0f * pad, false, false, compact_special);
        if (compact_special) {
            const float avail_h = height - y - (desktop_buttons ? action_height(40.0f * d) + 28.0f * d : 16.0f * d);
            fit_compact_rows(rows, hand.size(), avail_h, 22.0f * d, d);
        }
        if (classic && meld) y = std::max(y, height - rows.height(hand.size()) - 88.0f * d);
        paint_hand(state, hand, rows, available, y + 4.0f * d, kInvalidTile, [&](TileId t, int i, bool, TileVisualOptions tile) {
            tile.highlighted = tile.lifted = meld && t == sc.meld_opportunity.target_tile;
            tile.is_void_suit = sc.self_void_suit != Suit::None && tile_suit(t) == sc.self_void_suit;
            draw_tile_widget(((meld ? "pg_h_" : "tp_h_") + std::to_string(i)).c_str(), t, tile);
        });
        ImGui::Spacing();
        if (meld) meld_actions(app, available, pad);
        else if (!compact_special) tenpai_picker(app, available, pad);
    }
    if (desktop_buttons && app.has_revealed()) table_review_actions(app, available, pad,
        std::max(height - action_height(40.0f * d) - 14.0f * d, ImGui::GetCursorPosY()), action);
}

void review_panel(AppController& app, TableUiState& state, ImVec2 size, ReviewLayout layout, AfterFrame& action) {
    const auto& c = LayoutContext::current();
    const auto& p = palette();
    const float d = c.density;
    const bool bottom = layout == ReviewLayout::BottomSheet;
    const bool split = layout == ReviewLayout::Split;
    const float pad = (split ? 16.0f : 10.0f) * d, gap = 8.0f * d;
    const float room = std::max(1.0f, size.x - 2.0f * pad);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.drawer_bg);
    // Keep the same child ID when the panel moves between layouts. This also retains its foldout state.
    ImGui::BeginChild("##review_panel", size, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PushFont(small_font());
    const float h = action_height(40.0f * d);
    ImGui::SetCursorPos({pad, 8.0f * d});
    const float back_w = std::min(button_width("返回题目###review_back_to_question"), room);
    const bool close = felt_button("返回题目###review_back_to_question", back_w, h);
    bool dragged = false;
    if (bottom) {
        const auto& io = ImGui::GetIO();
        if (ImGui::IsItemActivated() && io.MouseDown[0]) state.sheet_grabbed = true;
        if (io.MouseReleased[0]) {
            const float dx = io.MousePos.x - io.MouseClickedPos[0].x;
            const float dy = io.MousePos.y - io.MouseClickedPos[0].y;
            if (state.sheet_grabbed && std::abs(dy) >= 28.0f * d && std::abs(dy) > std::abs(dx)) {
                dragged = true;
                if (dy < 0) state.sheet_expanded = true;
                else if (state.sheet_expanded) state.sheet_expanded = false;
                else hide_review(state);
            }
            state.sheet_grabbed = false;
        }
        const auto bar = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddLine({bar.x + back_w * 0.5f - 9.0f * d, bar.y + 5.0f * d},
                                           {bar.x + back_w * 0.5f + 9.0f * d, bar.y + 5.0f * d},
                                           ImGui::GetColorU32(p.ink_secondary), 2.0f * d);
    } else {
        state.sheet_grabbed = false;
    }
    if (close && !dragged) hide_review(state);

    auto header_button = [&](const char* label, bool primary = false) {
        const float w = std::min(button_width(label), room);
        if (item_end_local().x + gap + w <= size.x - pad) ImGui::SameLine(0.0f, gap);
        else ImGui::SetCursorPosX(pad);
        return felt_button(label, w, h, primary);
    };
    if (bottom && header_button(state.sheet_expanded ? "半屏###sheet_expand" : "展开###sheet_expand"))
        state.sheet_expanded = !state.sheet_expanded;
    // Desktop already has these actions on the table; don't duplicate them in the sidebar.
    if (!split) {
        const bool puzzle = app.is_curated_puzzle_active();
        if (header_button(puzzle ? "下一关###sheet_next" : "下一题###sheet_next", true)) action = AfterFrame::Next;
        if (puzzle && header_button("上一关###sheet_prev")) action = AfterFrame::Previous;
        ImGui::BeginDisabled(app.current_bookmarked);
        if (header_button(app.current_bookmarked ? "已收藏###sheet_save" : "收藏###sheet_save")) app.bookmark_current_to_mistakes();
        ImGui::EndDisabled();
    }
    const float y = ImGui::GetCursorPosY();
    ImGui::PopFont();
    ImGui::SetCursorPos({0, y});
    const bool first_read = state.reader_width == 0.0f;
    const bool need_measure = !state.drawer_present || state.last_drawer_layout != layout ||
        std::abs(size.x - state.reader_width) >= 1.0f;
    if (state.restore_scroll || need_measure) ImGui::SetNextWindowScroll({0, state.review_scroll});
    const TileId stage_ukeire_tile = (layout == ReviewLayout::SideOverlay || (bottom && state.sheet_expanded))
        ? kInvalidTile
        : state.stage_ukeire_tiles_shown_for;
    const bool desktop_split_hover = split && c.pointer == PointerMode::Mouse;
    const float actual_scroll = render_coach_drawer(
        app, size.x, std::max(1.0f, size.y - y), first_read, stage_ukeire_tile, desktop_split_hover);
    // Allow the new layout to measure its wrapped content before restoring. Otherwise the old
    // ScrollMax can clamp to an entirely different position. In a steady layout keep live scroll.
    if (!need_measure) state.review_scroll = actual_scroll;
    state.restore_scroll = need_measure;
    state.drawer_present = true;
    state.last_drawer_layout = layout;
    state.reader_width = size.x;
    ImGui::EndChild();
}

// The backdrop is only an extra path. Require the entire click on unclaimed table space.
void dismiss_review_from_table(TableUiState& state, bool enabled, float overlay_left) {
    const auto& io = ImGui::GetIO();
    const bool over_table = enabled && io.MousePos.x < overlay_left && !state.over_stage_content &&
        ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive() && !ImGui::IsAnyItemHovered();
    if (io.MouseClicked[0]) state.backdrop_pressed = over_table;
    if (state.backdrop_pressed && io.MouseReleased[0] && over_table) {
        const float dx = io.MousePos.x - io.MouseClickedPos[0].x;
        const float dy = io.MousePos.y - io.MouseClickedPos[0].y;
        const float threshold = io.MouseDragThreshold * LayoutContext::current().density;
        if (std::max(io.MouseDragMaxDistanceSqr[0], dx * dx + dy * dy) < threshold * threshold)
            hide_review(state);
    }
    if (!enabled || !io.MouseDown[0]) state.backdrop_pressed = false;
}

struct ReviewLayoutChoice {
    ReviewLayout layout = ReviewLayout::BottomSheet;
    float overlay_w = 0.0f;
    bool compact_desktop_split = false;
};

ReviewLayoutChoice choose_review_layout(const LayoutContext& c, ImVec2 total) {
    const float d = c.density;
    const bool short_window = c.low_height();
    const bool desktop_medium_landscape = c.viewport == ViewportClass::MediumTablet &&
        c.pointer == PointerMode::Mouse && total.x >= 640.0f * d && total.x > total.y;
    if (short_window) {
        if (c.pointer == PointerMode::Mouse) {
            if (total.x >= 660.0f * d) return {ReviewLayout::Split, 0.0f, true};
            return {ReviewLayout::FullPage, total.x, false};
        }
        const float overlay_w = landscape_review_width(total, d);
        return {overlay_w == total.x ? ReviewLayout::FullPage : ReviewLayout::SideOverlay, overlay_w, false};
    }
    if (!c.portrait_sheet() || desktop_medium_landscape) {
        return {ReviewLayout::Split, 0.0f, desktop_medium_landscape && total.x < 900.0f * d};
    }
    return {ReviewLayout::BottomSheet, 0.0f, false};
}

} // namespace

bool close_table_review(const AppController& app) {
    if (app.scene() != AppScene::MatchTable || !app.has_revealed()) return false;
    auto& state = ui_state_for(app).table;
    if (!state.active || state.round != app.round_generation() || state.review_closed) return false;
    hide_review(state);
    return true;
}

void render_table_view(AppController& app) {
    auto& state = ui_state_for(app).table;
    const auto& c = LayoutContext::current();
    const float d = c.density;
    const auto start = ImGui::GetCursorPos();
    const ImVec2 total = ImGui::GetContentRegionAvail();
    auto* storage = ImGui::GetStateStorage();
    const auto init_id = ImGui::GetID("##table_initialized");
    // The canvas lifetime, unlike an address, cannot be recycled by a new host/context.
    const bool new_round = !storage->GetBool(init_id) || !state.active || state.round != app.round_generation();
    if (new_round) {
        storage->SetBool(init_id, true);
        state = TableUiState{};
        state.active = true;
        state.round = app.round_generation();
    }
    const bool revealed = app.has_revealed();
    const bool review_open = revealed && !state.review_closed;
    const auto choice = choose_review_layout(c, total);
    const auto layout = choice.layout;
    const float overlay_w = choice.overlay_w;
    const bool compact_desktop_split = choice.compact_desktop_split;
    const bool bottom = layout == ReviewLayout::BottomSheet;
    const bool split = layout == ReviewLayout::Split;
    const bool full_review = review_open && layout == ReviewLayout::FullPage;
    if (!review_open || c.pointer == PointerMode::Touch) app.hovered_candidate_tile = kInvalidTile;

    float stage_w = total.x, stage_h = total.y;
    float drawer_w = 0.0f, sheet_h = 0.0f;
    if (split && review_open) {
        state.desktop_fraction += (1.0f - state.desktop_fraction) * (1.0f - std::exp(-14.0f * std::min(ImGui::GetIO().DeltaTime, 0.05f)));
        if (state.desktop_fraction > 0.996f) state.desktop_fraction = 1.0f;
        const float hand_space = compact_desktop_split ? 340.0f * d
            : (c.pointer == PointerMode::Touch ? 14.0f * c.min_tap_target() + 80.0f * d
                                               : (total.x >= 1100.0f * d ? 640.0f * d : 500.0f * d));
        const float max_drawer = std::max(total.x * 0.36f, total.x - hand_space);
        const float min_drawer = (compact_desktop_split ? 290.0f : 420.0f) * d;
        const float target_drawer = std::clamp(total.x * (compact_desktop_split ? 0.44f : 0.42f), min_drawer, 760.0f * d);
        const float full_width = std::min({target_drawer, max_drawer, total.x * 0.46f});
        // Do not squeeze a readable header into a transient strip while the drawer slides open.
        drawer_w = std::clamp(full_width * state.desktop_fraction, std::min(260.0f * d, full_width), full_width);
        stage_w -= drawer_w;
    } else {
        state.desktop_fraction = 0.0f;
    }
    if (bottom && review_open) {
        const float fraction = c.viewport == ViewportClass::MediumTablet
            ? (c.pointer == PointerMode::Mouse && total.y < 660.0f * d ? 0.54f : 0.46f)
            : 0.58f;
        sheet_h = std::floor(total.y * (state.sheet_expanded ? 0.88f : fraction));
        stage_h -= sheet_h;
    }

    AfterFrame action = AfterFrame::None;
    int river = -1;
    state.stage_ukeire_tiles_shown_for = kInvalidTile;
    const bool reduced = review_open && ((bottom && stage_h < 460.0f * d) || (split && (stage_h < 520.0f * d || stage_w < 500.0f * d)));
    const bool classic = split && stage_w >= 660.0f * d && stage_h >= 620.0f * d;
    if (!full_review) {
        const auto stage_round_id = ImGui::GetID("##table_scroll_round");
        const auto stage_revealed_id = ImGui::GetID("##table_scroll_revealed");
        const int round = static_cast<int>(app.round_generation());
        if (state.return_to_top || new_round || round != storage->GetInt(stage_round_id, -1) || revealed != storage->GetBool(stage_revealed_id)) {
            ImGui::SetNextWindowScroll({0, 0});
            state.return_to_top = false;
            storage->SetInt(stage_round_id, round);
            storage->SetBool(stage_revealed_id, revealed);
        }
        if (ImGui::BeginChild("##table_stage", {std::max(1.0f, stage_w), std::max(1.0f, stage_h)})) {
            state.over_stage_content = false;
            render_stage(app, state, stage_w, stage_h, classic, reduced, revealed && (split || !review_open), action, river);
            const auto& ov = ui_state_for(app).overlays;
            const bool can_close = review_open && !split && app.scene() == AppScene::MatchTable &&
                !ov.settings_open && !ov.ruleset_picker_open && !ov.pause_menu_open;
            const float overlay_left = ImGui::GetWindowPos().x + (layout == ReviewLayout::SideOverlay ? total.x - overlay_w : total.x);
            dismiss_review_from_table(state, can_close, overlay_left);
        }
        ImGui::EndChild();
    } else {
        state.backdrop_pressed = false;
    }
    // Take one snapshot of the presentation at the start of the frame. Button actions take effect
    // next frame, so the old layout never draws controls over the new layout's reserved space.
    if (review_open) {
        if (bottom) {
            ImGui::SetCursorPos({start.x, start.y + stage_h});
            review_panel(app, state, {total.x, sheet_h}, layout, action);
        } else {
            const float width = split ? drawer_w : overlay_w;
            ImGui::SetCursorPos({start.x + total.x - width, start.y});
            review_panel(app, state, {width, total.y}, layout, action);
        }
    } else {
        state.drawer_present = false;
    }
    if (river != -1) state.river = river;
    river_dialog(app.current_scenario(), state, river != -1);
    if (action == AfterFrame::Next) app.next_puzzle();
    else if (action == AfterFrame::Previous) app.prev_puzzle_level();
}

} // namespace mt::ui
