#include "ui/table_view.hpp"
#include "ui/coach_drawer.hpp"
#include "ui/layout_context.hpp"
#include "ui/review_widgets.hpp"
#include "ui/theme.hpp"
#include "ui/tile_renderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace mt::ui {
namespace {

using review_widgets::small_font;
using review_widgets::bold_font;
using review_widgets::wrapped;
using review_widgets::action_height;
float action_height(float preferred) { return std::max(preferred, review_widgets::action_height()); }

constexpr int kSelfRiver = 3;
enum class ReviewLayout { Split, BottomSheet, SideOverlay, FullPage }; // Presentation, not round state.
enum class AfterFrame { None, Previous, Next };
struct TableState {
    const AppController* owner = nullptr;
    ImGuiContext* context = nullptr;
    uint64_t round = 0;
    float desktop_fraction = 0.0f;
    bool review_closed = false;
    bool sheet_expanded = false;
    bool sheet_grabbed = false;
    bool backdrop_pressed = false;
    bool over_stage_content = false;
    bool return_to_top = false;
    bool drawer_present = false;
    bool restore_scroll = false;
    ReviewLayout last_drawer_layout = ReviewLayout::Split;
    float review_scroll = 0.0f;
    float reader_width = 0.0f;
    int river = -1;
};
TableState state;

void hide_review() {
    state.review_closed = true;
    state.sheet_grabbed = false;
    state.backdrop_pressed = false;
    state.return_to_top = true;
}

// Text and read-only tiles are not buttons, but neither are they empty table space.
void mark_stage_content(float top_outset = 0.0f) {
    auto lo = ImGui::GetItemRectMin();
    lo.y -= top_outset;
    state.over_stage_content |= ImGui::IsMouseHoveringRect(lo, ImGui::GetItemRectMax());
}

bool choose(const char* label, float w, float h, bool primary = false, bool selected = false) {
    const auto& p = palette();
    ImGui::PushStyleColor(ImGuiCol_Button, primary ? p.accent_primary : selected ? p.sem_accept_bg : p.felt_card_bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, primary ? p.accent_hover : p.felt_card_hover);
    ImGui::PushStyleColor(ImGuiCol_Text, primary ? p.accent_ink : selected ? p.sem_acceptable : p.felt_text_main);
    const bool pressed = accepted_tap(ImGui::Button(label, {w, h}));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopStyleColor(3);
    return pressed;
}

float button_width(const char* text, float pad = 0.0f) {
    return std::ceil(std::max(LayoutContext::current().min_tap_target(),
        ImGui::CalcTextSize(text, nullptr, true).x + (pad > 0.0f ? pad : 2.0f * ImGui::GetStyle().FramePadding.x)));
}

ImVec2 item_end_local() {
    const auto p = ImGui::GetItemRectMax(), o = ImGui::GetWindowPos();
    return {p.x - o.x + ImGui::GetScrollX(), p.y - o.y + ImGui::GetScrollY()};
}

void center_line(const std::string& text, float width, const ImVec4& color) {
    const auto sz = ImGui::CalcTextSize(text.c_str(), nullptr, false, width);
    const float x = ImGui::GetCursorPosX();
    ImGui::SetCursorPosX(x + std::max(0.0f, (width - sz.x) * 0.5f));
    ImGui::PushTextWrapPos(x + width);
    ImGui::TextColored(color, "%s", text.c_str());
    mark_stage_content();
    ImGui::PopTextWrapPos();
}

float table_header(AppController& app, float width, float pad, bool show_title, bool offer_review, bool inline_title_only = false) {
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
    if (accepted_tap(ImGui::InvisibleButton("##hud_menu", {gear, ph}, ImGuiButtonFlags_EnableNav))) app.pause_menu_open = true;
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
        if (choose(reopen, rw, rh)) {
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
            mark_stage_content();
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            bottom = std::max(bottom, item_end_local().y);
        }
    }
    return bottom + 8.0f * d;
}

std::string meld_summary(const std::vector<Meld>& melds) {
    std::string text;
    for (const auto& meld : melds) {
        if (!text.empty()) text += " · ";
        text += (meld.type == MeldType::AnGang ? "暗杠" : meld.type == MeldType::MingGang ? "明杠" : "碰") + tile_to_zh(meld.base_tile);
    }
    return text;
}

// Status is itself a finger-sized entry to the full history. Miniature river tiles are a preview,
// not a row of tiny competing hitboxes. Mouse users retain the original per-tile tooltip.
void opponent_panel(const char* id, const std::string& name, Suit missing, const std::vector<TimedDiscard>& discards,
                    const std::vector<ThreatSignal>& threats, const std::vector<Meld>& melds, int seat,
                    float width, int max_rows, int& open_river) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    const float d = ctx.density;
    const float inset = std::min(8.0f * d, width * 0.07f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {inset, 6.0f * d});
    ImGui::BeginChild(id, {width, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PushFont(small_font());
    const std::string title = name + (missing != Suit::None ? " · 缺" + suit_to_zh(missing) : "");
    const float room = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float arrow = 12.0f * d;
    const float label_w = std::max(1.0f, room - arrow - 8.0f * d);
    const auto size = ImGui::CalcTextSize(title.c_str(), nullptr, false, label_w);
    const float h = std::max(ctx.min_tap_target(), size.y + 8.0f * d);
    const auto pos = ImGui::GetCursorScreenPos();
    if (accepted_tap(ImGui::InvisibleButton("##river_open", {room, h}, ImGuiButtonFlags_EnableNav))) open_river = seat;
    const bool hover = ImGui::IsItemHovered() || (ImGui::GetIO().NavVisible && ImGui::IsItemFocused());
    auto* dl = ImGui::GetWindowDrawList();
    if (hover) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddRectFilled(pos, {pos.x + room, pos.y + h}, ImGui::GetColorU32(p.felt_hud_hover), 6.0f * d);
    }
    dl->AddText(small_font(), ImGui::GetFontSize(), {pos.x + 3.0f * d, pos.y + (h - size.y) * 0.5f},
                ImGui::GetColorU32(p.felt_text_main), title.c_str(), nullptr, label_w);
    const auto ink = ImGui::GetColorU32(p.felt_text_muted);
    const float x = pos.x + room - arrow * 0.55f, y = pos.y + h * 0.5f;
    dl->AddLine({x - 2.0f * d, y - 4.0f * d}, {x + 2.0f * d, y}, ink, 1.5f * d);
    dl->AddLine({x + 2.0f * d, y}, {x - 2.0f * d, y + 4.0f * d}, ink, 1.5f * d);
    if (max_rows > 0 && !threats.empty())
        wrapped(threats.front().severity >= 3 ? p.sem_danger : p.sem_flaw, threats.front().badge);
    if (max_rows > 1 && !melds.empty()) wrapped(p.accent_primary, "副露：" + meld_summary(melds));
    if (max_rows > 0 && !discards.empty()) {
        TileVisualOptions tile;
        tile.width = std::min((max_rows == 1 ? 24.0f : 28.0f) * d, room);
        tile.height = tile.width * 1.4f;
        const float gap = 2.0f * d;
        const int cols = std::max(1, static_cast<int>((room + gap) / (tile.width + gap)));
        const size_t n = std::min(discards.size(), static_cast<size_t>(max_rows * cols));
        for (size_t i = discards.size() - n; i < discards.size(); ++i) {
            if ((i - discards.size() + n) % cols != 0) ImGui::SameLine(0, gap);
            const auto& discard = discards[i];
            tile.is_void_suit = missing != Suit::None && tile_suit(discard.tile) == missing;
            tile.is_tsumogiri = discard.is_tsumogiri;
            bool hover_tile = false;
            draw_tile_widget(("rv_" + std::to_string(i)).c_str(), discard.tile, tile, &hover_tile);
            if (hover_tile) ImGui::SetTooltip("%s 第 %d 巡 [%s]：%s", name.c_str(), discard.turn,
                                              discard.is_tsumogiri ? "摸切" : "手切", tile_to_zh(discard.tile).c_str());
        }
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

void river_dialog(const TableScenario& sc, bool requested) {
    const auto& c = LayoutContext::current();
    const auto& p = palette();
    const auto origin = c.safe_origin(), room = c.safe_size();
    const float d = c.density;
    const float w = std::min(540.0f * d, std::max(1.0f, room.x - 20.0f * d));
    const float h = room.y * 0.82f;
    if (requested) ImGui::OpenPopup("##river_detail");
    ImGui::SetNextWindowSize({w, h});
    ImGui::SetNextWindowPos({origin.x + room.x * 0.5f, origin.y + room.y * 0.5f}, ImGuiCond_Always, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal("##river_detail", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) return;
    if (state.river < 0) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const OpponentState* opp = state.river < kSelfRiver ? &sc.opponents[state.river] : nullptr;
    const auto& discards = opp ? opp->discards : sc.self_discards;
    const auto title = opp ? opp->name + "牌河" : "我方牌河";
    const float inner = ImGui::GetContentRegionAvail().x;
    const float close_w = button_width("关闭");
    ImGui::PushFont(bold_font());
    wrapped(p.ink_primary, title);
    ImGui::PopFont();
    if (ImGui::GetItemRectSize().x + close_w + 16.0f * d < inner) ImGui::SameLine(inner - close_w + ImGui::GetStyle().WindowPadding.x);
    if (choose("关闭###river_close", close_w, action_height()) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::CloseCurrentPopup();
    }
    if (ImGui::BeginChild("##river_turns", {0, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
        const float text_edge = ImGui::GetCursorPosX() + std::max(1.0f, std::floor(ImGui::GetContentRegionAvail().x) - 2.0f);
        ImGui::PushTextWrapPos(text_edge);
        if (opp && !opp->melds.empty()) ImGui::TextColored(p.accent_primary, "副露：%s", meld_summary(opp->melds).c_str());
        if (opp) {
            for (const auto& threat : opp->threats) ImGui::TextColored(threat.severity >= 3 ? p.sem_danger : p.ink_secondary,
                                                                       "%s：%s", threat.badge.c_str(), threat.detail.c_str());
        }
        if (discards.empty()) ImGui::TextColored(p.ink_secondary, "牌河暂无舍牌");
        TileVisualOptions tile;
        tile.width = 30.0f * d;
        tile.height = 42.0f * d;
        for (size_t i = 0; i < discards.size(); ++i) {
            const auto& discard = discards[i];
            tile.is_tsumogiri = discard.is_tsumogiri;
            draw_tile_widget(("history_" + std::to_string(i)).c_str(), discard.tile, tile);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(p.ink_primary, "第 %d 巡 · %s · %s", discard.turn,
                                discard.is_tsumogiri ? "摸切" : "手切", tile_to_zh(discard.tile).c_str());
        }
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    ImGui::EndPopup();
}

void compass(const TableScenario& sc, float width, bool roomy) {
    const auto& p = palette();
    const float d = LayoutContext::current().density;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f * d, 9.0f * d});
    ImGui::BeginChild("##compass", {width, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const int wall = sc.visible_pool.wall_remaining;
    const bool missing = sc.self_void_suit != Suit::None;
    const bool cleared = missing && !sc.self_hand.has_suit(sc.self_void_suit);
    const std::string turn = "第 " + std::to_string(sc.turn) + " 巡 · " + phase_to_zh(sc.phase);
    const std::string wall_text = "牌山 " + std::to_string(wall) + " 张";
    const std::string suit = missing ? "缺" + suit_to_zh(sc.self_void_suit) + (cleared ? "（已清缺）" : "（待打缺）") : "";
    const std::string warning = wall <= 4 ? "海底预警" : wall <= 16 ? "查大叫窗口" : "";
    ImGui::PushFont(roomy ? bold_font() : small_font());
    if (roomy) {
        center_line(turn, ImGui::GetContentRegionAvail().x, p.accent_primary);
        center_line(wall_text, ImGui::GetContentRegionAvail().x, wall <= 4 ? p.sem_danger : p.felt_text_muted);
        if (missing) center_line(suit, ImGui::GetContentRegionAvail().x, cleared ? p.sem_optimal : p.sem_danger);
        if (!warning.empty()) center_line(warning, ImGui::GetContentRegionAvail().x, wall <= 4 ? p.sem_danger : p.sem_flaw);
        else if (sc.self_has_void_advantage) center_line("拥有缺门速度优势", ImGui::GetContentRegionAvail().x, p.accent_primary);
    } else {
        center_line(turn + " · " + wall_text + (suit.empty() ? "" : " · " + suit) + (warning.empty() ? "" : " · " + warning),
                    ImGui::GetContentRegionAvail().x, wall <= 4 ? p.sem_danger : p.felt_text_main);
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

float situation(const TableScenario& sc, float width, float y, float pad, bool classic, bool reduced, int& river) {
    const auto& ctx = LayoutContext::current();
    const float gap = 6.0f * ctx.density;
    const float content = std::max(1.0f, width - 2.0f * pad);
    const bool low = ctx.low_height();
    const auto panel = [&](int i, const char* id, float x, float py, float w, int n) {
        ImGui::SetCursorPos({x, py});
        const auto& opp = sc.opponents[i];
        opponent_panel(id, opp.name, opp.void_suit, opp.discards, opp.threats, opp.melds, i, w, n, river);
        return item_end_local().y;
    };
    if (classic) {
        const float across_w = std::min(content, 440.0f * ctx.density);
        y = std::max(panel(1, "##opp_across", (width - across_w) * 0.5f, y, across_w, 2) + gap, 168.0f * ctx.density);
        const float side = std::min(260.0f * ctx.density, (content - 2.0f * gap) * 0.28f);
        const float center = std::min(290.0f * ctx.density, content - 2.0f * (side + gap));
        const float bottom_left = panel(2, "##opp_left", pad, y, side, 4);
        const float bottom_right = panel(0, "##opp_right", width - pad - side, y, side, 4);
        ImGui::SetCursorPos({(width - center) * 0.5f, y});
        compass(sc, center, true);
        y = std::max({item_end_local().y, bottom_left, bottom_right}) + gap;
    } else {
        if (!reduced) {
            const float col = (content - 2.0f * gap) / 3.0f;
            const int rows = low ? 0 : (ctx.viewport == ViewportClass::MediumTablet ? 2 : 1);
            const float left = panel(2, "##opp_left", pad, y, col, rows);
            const float across = panel(1, "##opp_across", pad + col + gap, y, col, rows);
            const float right = panel(0, "##opp_right", pad + (col + gap) * 2.0f, y, col, rows);
            y = std::max({left, across, right}) + gap;
        }
        ImGui::SetCursorPos({pad, y});
        compass(sc, content, false);
        y = item_end_local().y + gap;
    }
    const float panel_fill = (classic ? 2.0f : 1.0f) * gap;
    if (!reduced && !sc.self_discards.empty()) {
        const float span = classic ? std::min(content, 580.0f * ctx.density) : content;
        ImGui::SetCursorPos({(width - span) * 0.5f, y});
        opponent_panel("##self_river", "我方牌河", sc.self_void_suit, sc.self_discards, {}, {}, kSelfRiver, span, low ? 0 : 1, river);
        y = item_end_local().y + gap;
    }
    return y + panel_fill;
}

float puzzle_prompt(AppController& app, float w, float y, float pad, bool reduced) {
    const auto& p = palette();
    const auto& c = LayoutContext::current();
    const auto& sc = app.current_scenario();
    const float d = c.density;
    if (reduced) return y;
    const float width = std::min(780.0f * d, w - 2.0f * pad);
    ImGui::SetCursorPos({(w - width) * 0.5f, y});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {12.0f * d, 10.0f * d});
    ImGui::BeginChild("##puzzle_stage_card", {width, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PushFont(fonts().heading ? fonts().heading : ImGui::GetFont());
    wrapped(p.accent_primary, sc.title);
    ImGui::PopFont();
    ImGui::PushFont(small_font());
    const float inner = ImGui::GetContentRegionAvail().x;
    float used = 0.0f;
    auto badge = [&](const std::string& txt, const ImVec4& color) {
        if (txt.empty()) return;
        const float bw = ImGui::CalcTextSize(txt.c_str()).x + 18.0f;
        const float gap = 8.0f * d;
        if (used > 0.0f && used + gap + bw <= inner) { ImGui::SameLine(0.0f, gap); used += gap; }
        else used = 0.0f;
        if (bw <= inner) draw_pill_badge(txt.c_str(), color, 0.20f);
        else wrapped(color, txt);
        used += bw;
    };
    badge(sc.curated_category, p.accent_primary);
    badge(sc.curated_topic_tag, p.sem_acceptable);
    if (sc.self_void_suit != Suit::None) badge("缺" + suit_to_zh(sc.self_void_suit), p.sem_optimal);
    wrapped(p.felt_text_muted, "14 张自由出牌 · 引擎全手判分");
    if (!sc.focus_hint_tiles.empty() && !app.has_revealed()) {
        const char* label = c.show_shortcuts() ? (app.puzzle_focus_hint ? "4选1聚焦提示：开 (H)##puzzle_focus_toggle" : "4选1聚焦提示：关 (H)##puzzle_focus_toggle")
                                             : (app.puzzle_focus_hint ? "4选1聚焦提示：开##puzzle_focus_toggle" : "4选1聚焦提示：关##puzzle_focus_toggle");
        if (choose(label, std::min(inner, button_width(label)), action_height(), app.puzzle_focus_hint))
            app.puzzle_focus_hint = !app.puzzle_focus_hint;
        if (app.puzzle_focus_hint) wrapped(p.felt_text_main, "聚焦候选：" + tiles_to_compact_zh(sc.focus_hint_tiles) + "（其余手牌仍可自由点击）");
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
    return item_end_local().y + 6.0f * d;
}

struct HandRows {
    float w, h, gap, drawn_gap, row_gap;
    int cols;
    float height(size_t count) const {
        const int rows = std::max(1, (static_cast<int>(count) + cols - 1) / cols);
        return rows * h + (rows - 1) * row_gap;
    }
};

HandRows hand_rows(float room, bool drawn, bool annotated, bool compact_readonly = false) {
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

template<class Fn>
void paint_hand(const std::vector<TileId>& tiles, const HandRows& rows, float width, float y, TileId drawn, Fn draw) {
    const bool has_drawn = is_valid_tile(drawn);
    const int n = static_cast<int>(tiles.size()) + (has_drawn ? 1 : 0);
    for (int first = 0; first < n; first += rows.cols) {
        const int end = std::min(first + rows.cols, n);
        const float extra = has_drawn && end == n && end - first > 1 ? rows.drawn_gap - rows.gap : 0.0f;
        const float span = (end - first) * rows.w + (end - first - 1) * rows.gap + extra;
        ImGui::SetCursorPos({(width - span) * 0.5f, y});
        for (int i = first; i < end; ++i) {
            const bool is_drawn = has_drawn && i == n - 1;
            if (i != first) ImGui::SameLine(0.0f, is_drawn ? rows.drawn_gap : rows.gap);
            TileVisualOptions tile;
            tile.width = rows.w;
            tile.height = rows.h;
            draw(is_drawn ? drawn : tiles[i], i, is_drawn, tile);
            mark_stage_content(rows.row_gap); // Include the badge and the lifted tile face.
        }
        y += rows.h + rows.row_gap;
    }
}

struct UkeireTrayMetrics {
    float tray_w, pad_x, pad_y, tw, gap, sub_h, est_h;
    int show;
};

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

void ukeire_preview(const DiscardCandidate& candidate, float width, float pad, bool text_only, bool compact_tray) {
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
    center_line(label, inner_w, p.accent_primary);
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
            mark_stage_content();
        }
        ImGui::Dummy({0.0f, m.sub_h});
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    mark_stage_content(2.0f * d);
}

float landscape_review_width(ImVec2 total, float density) {
    constexpr float kQuestionMinWidth = 280.0f;
    const float side_w = std::min(total.x, std::max(340.0f * density, total.x * 0.52f));
    // Use a single pane if the leftover space cannot show a usable question.
    return total.x - side_w < kQuestionMinWidth * density ? total.x : side_w;
}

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
    const float pw = std::min(button_width(prev), max_w), nw = std::min(button_width(next), max_w), bw = std::min(button_width(bookmark), max_w);
    const float total = nw + bw + gap + (puzzle ? pw + gap : 0.0f);
    if (total <= max_w) ImGui::SetCursorPos({(width - total) * 0.5f, y});
    else ImGui::SetCursorPos({pad, y});
    auto place = [&](float w) {
        if (item_end_local().x + gap + w <= width - pad) ImGui::SameLine(0.0f, gap);
        else ImGui::SetCursorPosX(pad);
    };
    if (choose(next, nw, h, true)) action = AfterFrame::Next;
    if (puzzle) {
        place(pw);
        if (choose(prev, pw, h)) action = AfterFrame::Previous;
    }
    place(bw);
    ImGui::BeginDisabled(app.current_bookmarked);
    if (choose(bookmark, bw, h, false, app.current_bookmarked)) app.bookmark_current_to_mistakes();
    ImGui::EndDisabled();
    ImGui::PopFont();
}

void discard_hand(AppController& app, std::vector<TileId> tiles, float width, float height, float y, float pad,
                  bool reduced, bool desktop_buttons, AfterFrame& action) {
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
    const auto rows = hand_rows(width - 2.0f * pad, is_valid_tile(drawn), revealed, compact_readonly);
    const float hand_h = rows.height(tiles.size() + (is_valid_tile(drawn) ? 1u : 0u));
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
        center_line("我方副露：" + meld_summary(sc.self_hand.melds) + (endgame ? "（无叫须退税）" : ""),
                    width - 2.0f * pad, p.accent_primary);
        ImGui::PopFont();
        return item_end_local().y + 6.0f * d;
    };

    const float badge_gap = revealed ? (compact_readonly ? 26.0f : 34.0f) * d : 7.0f * d;
    if (sc.pure_hand_mode && !reduced) {
        if (preview_cand) {
            ImGui::SetCursorPos({pad, y + (revealed ? 16.0f * d : 0.0f)});
            ukeire_preview(*preview_cand, width, pad, c.low_height(), false);
            y = item_end_local().y;
        }
        y = draw_melds_line(y);
        if (!revealed && confirm && c.pointer == PointerMode::Touch) {
            const auto tip = is_valid_tile(app.selected_hand_tile) ? "再点一次，打出 " + tile_to_zh(app.selected_hand_tile)
                                                                   : std::string("点一张手牌选中，再点一次打出");
            ImGui::SetCursorPos({pad, y + 6.0f * d});
            ImGui::PushFont(small_font());
            center_line(tip, width - 2.0f * pad, is_valid_tile(app.selected_hand_tile) ? p.accent_primary : p.felt_text_muted);
            ImGui::PopFont();
            y = item_end_local().y;
        }
        const float min_y = y + (revealed ? badge_gap : 18.0f * d);
        const float bottom_anchor = height - hand_h - (desktop_buttons && revealed ? 78.0f * d : (is_valid_tile(drawn) ? 23.0f : 16.0f) * d);
        y = revealed ? min_y : std::clamp(min_y + 18.0f * d, min_y, std::max(min_y, bottom_anchor));
    } else if (compact_readonly) {
        const float avail_for_tray = height - y - hand_h - badge_gap - 10.0f * d;
        if (preview_cand) {
            const bool text_only = c.low_height() || avail_for_tray < 76.0f * d;
            const auto tray_m = measure_ukeire_tray(width, pad, text_only, true, static_cast<int>(preview_cand->ukeire.tiles.size()));
            const float group_h = tray_m.est_h + badge_gap + hand_h;
            const float group_top = y + std::max(4.0f * d, (height - y - group_h) * 0.42f);
            ImGui::SetCursorPos({pad, group_top});
            ukeire_preview(*preview_cand, width, pad, text_only, true);
            y = std::max(item_end_local().y + badge_gap, group_top + tray_m.est_h + badge_gap);
        } else {
            y = std::max(y + 16.0f * d, y + (height - y - hand_h) * 0.5f);
        }
    } else {
        y = draw_melds_line(y);
        const float footer = desktop_buttons && revealed ? 78.0f * d : (is_valid_tile(drawn) ? 23.0f : 16.0f) * d;
        float hand_y = std::max(y + (revealed ? badge_gap : 7.0f * d), height - hand_h - footer);
        if (preview_cand) {
            const bool text_only = reduced || c.low_height();
            const auto tray_m = measure_ukeire_tray(width, pad, text_only, false, static_cast<int>(preview_cand->ukeire.tiles.size()));
            const float tray_y = std::max(y + 4.0f * d, hand_y - tray_m.est_h - badge_gap);
            ImGui::SetCursorPos({pad, tray_y});
            ukeire_preview(*preview_cand, width, pad, text_only, false);
            hand_y = std::max(hand_y, item_end_local().y + badge_gap);
        }
        if (!revealed && confirm && c.pointer == PointerMode::Touch) {
            const auto tip = is_valid_tile(app.selected_hand_tile) ? "再点一次，打出 " + tile_to_zh(app.selected_hand_tile)
                                                                   : std::string("点一张手牌选中，再点一次打出");
            ImGui::SetCursorPos({pad, std::max(y, hand_y - 36.0f * d)});
            ImGui::PushFont(small_font());
            center_line(tip, width - 2.0f * pad, is_valid_tile(app.selected_hand_tile) ? p.accent_primary : p.felt_text_muted);
            ImGui::PopFont();
            hand_y = std::max(hand_y, item_end_local().y + 7.0f * d);
        }
        y = hand_y;
    }

    paint_hand(tiles, rows, width, y, drawn, [&](TileId id, int index, bool drawn_tile, TileVisualOptions op) {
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
        const float btn_y = sc.pure_hand_mode && !reduced
            ? y + hand_h + 24.0f * d
            : std::max(height - action_height(40.0f * d) - 14.0f * d, y + hand_h + 22.0f * d);
        table_review_actions(app, width, pad, btn_y, action);
    } else {
        ImGui::Dummy({0, is_valid_tile(drawn) ? 14.0f * d : 4.0f * d});
    }
}

void group_hand(AppController& app, const std::vector<TileId>& hand, float width, float y, float pad, bool swapping) {
    const auto& c = LayoutContext::current();
    const auto& p = palette();
    const auto& sc = app.current_scenario();
    const bool revealed = app.has_revealed();
    auto& selected = app.swap_selected_indices;
    std::array<int, kMaxTileTypes> copies{};
    if (swapping && revealed) for (const auto t : app.current_review().swap_three_report.recommended_tiles)
        if (is_valid_tile(t)) ++copies[t];
    const auto rows = hand_rows(width - 2.0f * pad, false, revealed && swapping);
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
            paint_hand(group, rows, width, ImGui::GetCursorPosY() + 4.0f * c.density, kInvalidTile,
                       [&](TileId t, int index, bool drawn, TileVisualOptions v) { tile(t, first + index, drawn, v); });
            y = ImGui::GetCursorPosY() + 6.0f * c.density;
        }
    } else {
        paint_hand(hand, rows, width, y, kInvalidTile, tile);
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
        if (choose(label.c_str(), bw, action_height(48.0f * c.density)) && !app.has_revealed()) app.submit_dingque(suit);
    }
    ImGui::PopFont();
}

void swap_actions(AppController& app, const std::vector<TileId>& hand, float width, float pad) {
    if (app.has_revealed()) return;
    const auto& p = palette();
    const auto& c = LayoutContext::current();
    std::vector<TileId> chosen;
    for (const int i : app.swap_selected_indices) if (i >= 0 && static_cast<size_t>(i) < hand.size()) chosen.push_back(hand[i]);
    ImGui::SetCursorPosX(pad);
    center_line("已选 " + std::to_string(chosen.size()) + " / 3 张" +
                (chosen.empty() ? "" : " · " + tiles_to_compact_zh(chosen)), width - 2.0f * pad, p.felt_text_muted);
    const bool ready = chosen.size() == 3;
    const char* label = c.show_shortcuts() ? "确认换出这 3 张 (Enter)" : "确认换出这 3 张";
    ImGui::SetCursorPosX(pad);
    ImGui::BeginDisabled(!ready);
    if (choose(label, width - 2.0f * pad, action_height(46.0f * c.density), ready)) app.submit_swap_three(chosen);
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
        if (choose(submit, room, action_height(46.0f * d), true))
            app.submit_tenpai_waits(selected);
    }
}

void meld_prompt(const TableScenario& sc, float width, float y, float pad) {
    const auto& p = palette();
    const float d = LayoutContext::current().density;
    const auto& offer = sc.meld_opportunity;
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
    const auto name = offer.from_seat == 0 ? std::string("我方摸入第 4 张") : sc.opponents[std::clamp(offer.from_seat - 1, 0, 2)].name + "打出";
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
        if (choose(labels[i].c_str(), bw, action_height(46.0f * c.density), actions[i] != MeldAction::Pass) && !app.has_revealed())
            app.submit_meld_decision(actions[i]);
    }
    ImGui::PopFont();
}

void render_stage(AppController& app, float width, float height, bool classic, bool reduced,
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
    float y = table_header(app, available, pad, true,
                           app.has_revealed() && state.review_closed, reduced);
    const auto hand = sc.self_hand.to_sorted_tiles();
    if (!sc.pure_hand_mode && !focused) y = situation(sc, available, y, pad, classic, reduced, river);
    else if (sc.pure_hand_mode) {
        if (!reduced) {
            const float room = available - 2.0f * pad;
            const auto rows = hand_rows(room, is_valid_tile(sc.self_hand.drawn_tile), app.has_revealed());
            const float hand_h = rows.height(hand.size());
            const float prompt_h = 104.0f * d;
            float tray_h = 0.0f;
            if (app.has_revealed()) {
                const auto preview = app.preview_candidate_tile();
                const auto& cands = app.current_review().analysis.candidates;
                const auto it = std::find_if(cands.begin(), cands.end(), [preview](const auto& x) { return x.tile == preview; });
                if (it != cands.end()) {
                    tray_h = measure_ukeire_tray(available, pad, c.low_height(), false, static_cast<int>(it->ukeire.tiles.size())).est_h + 16.0f * d;
                }
            }
            const float actions_h = (desktop_buttons && app.has_revealed()) ? (action_height(40.0f * d) + 24.0f * d) : 16.0f * d;
            const float gap_h = (app.has_revealed() ? 34.0f : 36.0f) * d;
            const float est_block_h = prompt_h + tray_h + gap_h + hand_h + actions_h;
            if (height - y > est_block_h + 40.0f * d) {
                y += std::clamp((height - y - est_block_h) * 0.42f, 10.0f * d, 210.0f * d);
            }
        }
        y = puzzle_prompt(app, available, y + (classic ? 10.0f * d : 0.0f), pad, reduced);
    } else if (!reduced) {
        ImGui::SetCursorPos({pad, y});
        ImGui::PushFont(small_font());
        center_line(sc.prompt_hint, available - 2.0f * pad, p.felt_text_muted);
        ImGui::PopFont();
        y = ImGui::GetCursorPosY() + 6.0f * d;
    }
    if (!focused && !meld) {
        discard_hand(app, hand, available, height, y, pad, reduced, desktop_buttons, action);
        return;
    }
    if (sc.mode == DrillMode::Dingque || sc.mode == DrillMode::SwapThree) {
        if (classic && !app.has_revealed()) y = std::max(y, height * 0.30f);
        group_hand(app, hand, available, y + 10.0f * d, pad, sc.mode == DrillMode::SwapThree);
        ImGui::Spacing();
        if (sc.mode == DrillMode::SwapThree) swap_actions(app, hand, available, pad);
        else dingque_actions(app, available, pad);
    } else {
        if (meld && (!reduced || !app.has_revealed())) {
            meld_prompt(sc, available, y, pad);
            y = ImGui::GetCursorPosY() + 8.0f * d;
        }
        const auto rows = hand_rows(available - 2.0f * pad, false, false);
        if (classic && meld) y = std::max(y, height - rows.height(hand.size()) - 88.0f * d);
        paint_hand(hand, rows, available, y + 4.0f * d, kInvalidTile, [&](TileId t, int i, bool, TileVisualOptions tile) {
            tile.highlighted = tile.lifted = meld && t == sc.meld_opportunity.target_tile;
            tile.is_void_suit = sc.self_void_suit != Suit::None && tile_suit(t) == sc.self_void_suit;
            draw_tile_widget(((meld ? "pg_h_" : "tp_h_") + std::to_string(i)).c_str(), t, tile);
        });
        ImGui::Spacing();
        if (meld) meld_actions(app, available, pad);
        else tenpai_picker(app, available, pad);
    }
    if (desktop_buttons && app.has_revealed()) table_review_actions(app, available, pad,
        std::max(height - action_height(40.0f * d) - 14.0f * d, ImGui::GetCursorPosY()), action);
}

void review_panel(AppController& app, ImVec2 size, ReviewLayout layout, AfterFrame& action) {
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
    const bool close = choose("返回题目###review_back_to_question", back_w, h);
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
                else hide_review();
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
    if (close && !dragged) hide_review();

    auto header_button = [&](const char* label, bool primary = false) {
        const float w = std::min(button_width(label), room);
        if (item_end_local().x + gap + w <= size.x - pad) ImGui::SameLine(0.0f, gap);
        else ImGui::SetCursorPosX(pad);
        return choose(label, w, h, primary);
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
    const float actual_scroll = render_coach_drawer(app, size.x, std::max(1.0f, size.y - y), first_read);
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
void dismiss_review_from_table(bool enabled, float overlay_left) {
    const auto& io = ImGui::GetIO();
    const bool over_table = enabled && io.MousePos.x < overlay_left && !state.over_stage_content &&
        ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive() && !ImGui::IsAnyItemHovered();
    if (io.MouseClicked[0]) state.backdrop_pressed = over_table;
    if (state.backdrop_pressed && io.MouseReleased[0] && over_table) {
        const float dx = io.MousePos.x - io.MouseClickedPos[0].x;
        const float dy = io.MousePos.y - io.MouseClickedPos[0].y;
        const float threshold = io.MouseDragThreshold * LayoutContext::current().density;
        if (std::max(io.MouseDragMaxDistanceSqr[0], dx * dx + dy * dy) < threshold * threshold)
            hide_review();
    }
    if (!enabled || !io.MouseDown[0]) state.backdrop_pressed = false;
}

} // namespace

bool close_table_review(const AppController& app) {
    if (app.scene() != AppScene::MatchTable || !app.has_revealed() || state.owner != &app ||
        state.context != ImGui::GetCurrentContext() || state.round != app.round_generation() || state.review_closed) {
        return false;
    }
    hide_review();
    return true;
}

void render_table_view(AppController& app) {
    const auto& c = LayoutContext::current();
    const float d = c.density;
    const auto start = ImGui::GetCursorPos();
    const ImVec2 total = ImGui::GetContentRegionAvail();
    auto* storage = ImGui::GetStateStorage();
    const auto init_id = ImGui::GetID("##table_initialized");
    // The canvas lifetime, unlike an address, cannot be recycled by a new host/context.
    const bool new_round = !storage->GetBool(init_id) || state.owner != &app ||
        state.context != ImGui::GetCurrentContext() || state.round != app.round_generation();
    if (new_round) {
        storage->SetBool(init_id, true);
        state = {};
        state.owner = &app;
        state.context = ImGui::GetCurrentContext();
        state.round = app.round_generation();
    }
    const bool revealed = app.has_revealed();
    const bool review_open = revealed && !state.review_closed;
    const bool short_window = c.low_height();
    const float overlay_w = short_window ? landscape_review_width(total, d) : 0.0f;
    const bool desktop_split = !c.portrait_sheet() ||
        (c.viewport == ViewportClass::MediumTablet && c.pointer == PointerMode::Mouse &&
         total.x >= 900.0f * d && total.x > total.y);
    const auto layout = short_window ? (overlay_w == total.x ? ReviewLayout::FullPage : ReviewLayout::SideOverlay)
        : (desktop_split ? ReviewLayout::Split : ReviewLayout::BottomSheet);
    const bool bottom = layout == ReviewLayout::BottomSheet;
    const bool split = layout == ReviewLayout::Split;
    const bool full_review = review_open && layout == ReviewLayout::FullPage;
    if (!review_open || c.pointer == PointerMode::Touch) app.hovered_candidate_tile = kInvalidTile;

    float stage_w = total.x, stage_h = total.y;
    float drawer_w = 0.0f, sheet_h = 0.0f;
    if (split && review_open) {
        state.desktop_fraction += (1.0f - state.desktop_fraction) * (1.0f - std::exp(-14.0f * std::min(ImGui::GetIO().DeltaTime, 0.05f)));
        if (state.desktop_fraction > 0.996f) state.desktop_fraction = 1.0f;
        const float hand_space = c.pointer == PointerMode::Touch
            ? 14.0f * c.min_tap_target() + 80.0f * d
            : (total.x >= 1100.0f * d ? 640.0f * d : 500.0f * d);
        const float max_drawer = std::max(total.x * 0.36f, total.x - hand_space);
        const float target_drawer = std::clamp(total.x * 0.42f, 420.0f * d, 760.0f * d);
        const float full_width = std::min({target_drawer, max_drawer, total.x * 0.46f});
        // Do not squeeze a readable header into a transient strip while the drawer slides open.
        drawer_w = std::clamp(full_width * state.desktop_fraction, std::min(260.0f * d, full_width), full_width);
        stage_w -= drawer_w;
    } else {
        state.desktop_fraction = 0.0f;
    }
    if (bottom && review_open) {
        const float fraction = c.viewport == ViewportClass::MediumTablet ? 0.46f : 0.58f;
        sheet_h = std::floor(total.y * (state.sheet_expanded ? 0.88f : fraction));
        stage_h -= sheet_h;
    }

    AfterFrame action = AfterFrame::None;
    int river = -1;
    const bool reduced = bottom && review_open && stage_h < 460.0f * d;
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
            render_stage(app, stage_w, stage_h, classic, reduced, revealed && (split || !review_open), action, river);
            const bool can_close = review_open && !split && app.scene() == AppScene::MatchTable &&
                !app.settings_open && !app.ruleset_picker_open && !app.pause_menu_open;
            const float overlay_left = ImGui::GetWindowPos().x + (layout == ReviewLayout::SideOverlay ? total.x - overlay_w : total.x);
            dismiss_review_from_table(can_close, overlay_left);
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
            review_panel(app, {total.x, sheet_h}, layout, action);
        } else {
            const float width = split ? drawer_w : overlay_w;
            ImGui::SetCursorPos({start.x + total.x - width, start.y});
            review_panel(app, {width, total.y}, layout, action);
        }
    } else {
        state.drawer_present = false;
    }
    if (river != -1) state.river = river;
    river_dialog(app.current_scenario(), river != -1);
    if (action == AfterFrame::Next) app.next_puzzle();
    else if (action == AfterFrame::Previous) app.prev_puzzle_level();
}

} // namespace mt::ui
