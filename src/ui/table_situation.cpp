#include "ui/table_internal.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <cmath>

namespace mt::ui::table_detail {

using widgets::small_font;
using widgets::bold_font;
using widgets::wrapped;
using widgets::action_height;
using widgets::button_width;
using widgets::item_end_local;
using widgets::felt_button;

namespace {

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

void render_compact_status_line(TableUiState& state, const TableScenario& sc, float width) {
    const auto& p = palette();
    const int wall = sc.visible_pool.wall_remaining;
    const bool missing = sc.self_void_suit != Suit::None;
    const bool cleared = missing && !sc.self_hand.has_suit(sc.self_void_suit);
    const std::string turn = "第 " + std::to_string(sc.turn) + " 巡 · " + phase_to_zh(sc.phase);
    const std::string wall_text = "牌山 " + std::to_string(wall) + " 张";
    const std::string suit = missing ? "缺" + suit_to_zh(sc.self_void_suit) + (cleared ? "（已清缺）" : "（待打缺）") : "";
    const std::string warning = wall <= 4 ? "海底预警" : wall <= 16 ? "查大叫窗口" : "";
    center_line(state, turn + " · " + wall_text + (suit.empty() ? "" : " · " + suit) + (warning.empty() ? "" : " · " + warning),
                width, wall <= 4 ? p.sem_danger : p.felt_text_main);
}

void compass(TableUiState& state, const TableScenario& sc, float width, bool roomy) {
    const auto& p = palette();
    const float d = LayoutContext::current().density;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10.0f * d, 9.0f * d});
    ImGui::BeginChild("##compass", {width, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PushFont(roomy ? bold_font() : small_font());
    if (roomy) {
        const int wall = sc.visible_pool.wall_remaining;
        const bool missing = sc.self_void_suit != Suit::None;
        const bool cleared = missing && !sc.self_hand.has_suit(sc.self_void_suit);
        const std::string turn = "第 " + std::to_string(sc.turn) + " 巡 · " + phase_to_zh(sc.phase);
        const std::string wall_text = "牌山 " + std::to_string(wall) + " 张";
        const std::string suit = missing ? "缺" + suit_to_zh(sc.self_void_suit) + (cleared ? "（已清缺）" : "（待打缺）") : "";
        const std::string warning = wall <= 4 ? "海底预警" : wall <= 16 ? "查大叫窗口" : "";
        center_line(state, turn, ImGui::GetContentRegionAvail().x, p.accent_primary);
        center_line(state, wall_text, ImGui::GetContentRegionAvail().x, wall <= 4 ? p.sem_danger : p.felt_text_muted);
        if (missing) center_line(state, suit, ImGui::GetContentRegionAvail().x, cleared ? p.sem_optimal : p.sem_danger);
        if (!warning.empty()) center_line(state, warning, ImGui::GetContentRegionAvail().x, wall <= 4 ? p.sem_danger : p.sem_flaw);
        else if (sc.self_has_void_advantage) center_line(state, "拥有缺门速度优势", ImGui::GetContentRegionAvail().x, p.accent_primary);
    } else {
        render_compact_status_line(state, sc, ImGui::GetContentRegionAvail().x);
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

} // namespace

void river_dialog(const TableScenario& sc, const TableUiState& state, bool requested) {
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
    if (felt_button("关闭###river_close", close_w, action_height()) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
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

float situation(TableUiState& state, const TableScenario& sc, float width, float y, float pad, bool classic, bool reduced, int& river) {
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
        compass(state, sc, center, true);
        y = std::max({item_end_local().y, bottom_left, bottom_right}) + gap;
    } else if (reduced) {
        ImGui::SetCursorPos({pad, y});
        ImGui::PushFont(small_font());
        render_compact_status_line(state, sc, content);
        ImGui::PopFont();
        y = item_end_local().y + 4.0f * ctx.density;
    } else {
        const float col = (content - 2.0f * gap) / 3.0f;
        const bool compact_height_rivers = ctx.safe_size().y < 640.0f * ctx.density;
        const int rows = low ? 0 : (ctx.viewport == ViewportClass::MediumTablet && !compact_height_rivers ? 2 : 1);
        const float left = panel(2, "##opp_left", pad, y, col, rows);
        const float across = panel(1, "##opp_across", pad + col + gap, y, col, rows);
        const float right = panel(0, "##opp_right", pad + (col + gap) * 2.0f, y, col, rows);
        y = std::max({left, across, right}) + gap;
        ImGui::SetCursorPos({pad, y});
        compass(state, sc, content, false);
        y = item_end_local().y + gap;
    }
    const float panel_fill = reduced ? 0.0f : (classic ? 2.0f : 1.0f) * gap;
    if (!reduced && !sc.self_discards.empty()) {
        const float span = classic ? std::min(content, 580.0f * ctx.density) : content;
        ImGui::SetCursorPos({(width - span) * 0.5f, y});
        opponent_panel("##self_river", "我方牌河", sc.self_void_suit, sc.self_discards, {}, {}, kSelfRiver, span, low ? 0 : 1, river);
        y = item_end_local().y + gap;
    }
    return y + panel_fill;
}

float puzzle_prompt(AppController& app, TableUiState& state, float w, float y, float pad, bool reduced, float align_w) {
    const auto& p = palette();
    const auto& c = LayoutContext::current();
    const auto& sc = app.current_scenario();
    const float d = c.density;
    if (reduced) return y;
    const float width = std::min(std::max(780.0f * d, align_w), w - 2.0f * pad);
    const bool wide_card = width >= 840.0f * d;
    ImGui::SetCursorPos({(w - width) * 0.5f, y});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.felt_inner);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {(wide_card ? 18.0f : 12.0f) * d, (wide_card ? 13.0f : 10.0f) * d});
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
        if (felt_button(label, std::min(inner, button_width(label)), action_height(), app.puzzle_focus_hint))
            app.puzzle_focus_hint = !app.puzzle_focus_hint;
        if (app.puzzle_focus_hint) wrapped(p.felt_text_main, "聚焦候选：" + tiles_to_compact_zh(sc.focus_hint_tiles) + "（其余手牌仍可自由点击）");
    }
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleColor();
    mark_stage_content(state);
    return item_end_local().y + 6.0f * d;
}

} // namespace mt::ui::table_detail
