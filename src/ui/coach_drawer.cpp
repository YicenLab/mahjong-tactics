#include "ui/coach_drawer.hpp"
#include "ui/ui_state.hpp"
#include "ui/ui_widgets.hpp"
#include "ui/tile_renderer.hpp"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace mt::ui {
namespace {

using widgets::small_font;
using widgets::bold_font;
using widgets::wrapped;
using widgets::heading;
using widgets::action_height;
using widgets::begin_card;
using widgets::end_card;
using widgets::next_fits;
using widgets::vertical_gap;

// A long topic/source badge becomes wrapped text rather than a clipped, fixed-width pill.
void source_badge(const std::string& label, const ImVec4& color) {
    ImGui::PushFont(small_font());
    if (ImGui::CalcTextSize(label.c_str()).x + 16.0f <= ImGui::GetContentRegionAvail().x) {
        draw_pill_badge(label.c_str(), color, 0.16f);
    } else {
        wrapped(color, label);
    }
    ImGui::PopFont();
}

void render_verdict(const OfflineReview& rev, bool compact_header) {
    const auto& p = palette();
    ImVec4 v_col = p.sem_optimal, v_bg = p.sem_optimal_bg;
    if (rev.grade == VerdictGrade::Acceptable) { v_col = p.sem_acceptable; v_bg = p.sem_accept_bg; }
    else if (rev.grade == VerdictGrade::EfficiencyFlaw) { v_col = p.sem_flaw; v_bg = p.sem_flaw_bg; }
    else if (rev.grade == VerdictGrade::MajorMistake) { v_col = p.sem_danger; v_bg = p.sem_danger_bg; }

    begin_card("##verdict_card", v_bg, 12.0f, compact_header ? 7.0f : 10.0f);
    ImGui::PushFont(compact_header ? bold_font() : (fonts().heading ? fonts().heading : ImGui::GetFont()));
    wrapped(v_col, rev.verdict_title);
    ImGui::PopFont();
    wrapped(p.ink_primary, rev.headline_summary);
    if (!rev.defense_summary.empty()) {
        ImGui::PushFont(small_font());
        wrapped(p.ink_secondary, rev.defense_summary);
        ImGui::PopFont();
    }
    end_card();
    vertical_gap(compact_header ? 4.0f : 8.0f);
}

void render_puzzle_note(const TableScenario& sc) {
    const auto& p = palette();
    begin_card("##puzzle_note_card", p.card_bg);
    ImGui::PushFont(bold_font());
    wrapped(p.accent_primary, "精选题解");
    ImGui::PopFont();
    if (!sc.curated_topic_tag.empty()) {
        ImGui::PushFont(small_font());
        if (next_fits(ImGui::CalcTextSize(sc.curated_topic_tag.c_str()).x + 16.0f)) ImGui::SameLine();
        ImGui::PopFont();
        source_badge(sc.curated_topic_tag, p.accent_primary);
    }

    // Render structured multi-line explanations ("牌型拆解："/"最优思路："/"误手对比：") with scannable labels,
    // while keeping single-paragraph legacy explanations intact.
    size_t pos = 0;
    int block_idx = 0;
    while (pos <= sc.curated_explanation.size()) {
        const size_t nl = sc.curated_explanation.find('\n', pos);
        const std::string line = (nl == std::string::npos)
            ? sc.curated_explanation.substr(pos)
            : sc.curated_explanation.substr(pos, nl - pos);
        if (!line.empty()) {
            if (block_idx > 0) vertical_gap(4.0f);
            struct SectionSpec {
                std::string_view prefix;
                const char* label;
                ImVec4 label_col;
                ImVec4 body_col;
            };
            const SectionSpec specs[] = {
                {"牌型拆解：", "牌型拆解", p.ink_secondary, p.ink_primary},
                {"最优思路：", "最优思路", p.sem_optimal, p.ink_primary},
                {"核心思路：", "核心思路", p.sem_optimal, p.ink_primary},
                {"误手对比：", "误手对比", p.sem_acceptable, p.ink_secondary},
            };
            bool matched = false;
            for (const auto& sp : specs) {
                const size_t plen = sp.prefix.size();
                if (line.size() > plen && line.compare(0, plen, sp.prefix) == 0) {
                    ImGui::PushFont(small_font());
                    wrapped(sp.label_col, sp.label);
                    ImGui::PopFont();
                    wrapped(sp.body_col, line.substr(plen));
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                wrapped(p.ink_primary, line);
            }
            ++block_idx;
        }
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }

    if (!sc.focus_hint_tiles.empty()) {
        vertical_gap(4.0f);
        ImGui::PushFont(small_font());
        wrapped(p.ink_secondary, "聚焦候选：" + tiles_to_compact_zh(sc.focus_hint_tiles));
        ImGui::PopFont();
    }
    end_card();
}

std::string score_text(double value) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.0f", value);
    return buf;
}

void render_special_report(const TableScenario& sc, const OfflineReview& rev, bool narrow) {
    const auto& p = palette();
    constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp;
    if (sc.mode == DrillMode::Dingque) {
        heading("三门结构对比（按推荐定缺排序）");
        if (!narrow) {
            if (!ImGui::BeginTable("##dingque_tbl", 3, flags)) return;
            ImGui::TableSetupColumn("花色", ImGuiTableColumnFlags_WidthStretch, 1.8f);
            ImGui::TableSetupColumn("手牌构成", ImGuiTableColumnFlags_WidthStretch, 4.4f);
            ImGui::TableSetupColumn("保留值", ImGuiTableColumnFlags_WidthStretch, 1.5f);
            ImGui::TableHeadersRow();
        }
        for (size_t i = 0; i < rev.dingque_report.suit_scores.size(); ++i) {
            const auto& s = rev.dingque_report.suit_scores[i];
            const auto color = i == 0 ? p.sem_optimal : p.ink_primary;
            const auto lbl = suit_to_zh(s.suit) + (i == 0 ? "（推荐）" : "");
            if (narrow) {
                if (i) ImGui::Separator();
                wrapped(color, lbl + " · 保留值 " + score_text(s.keep_score));
                wrapped(p.ink_secondary, s.reason);
            } else {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); wrapped(color, lbl);
                ImGui::TableNextColumn(); wrapped(p.ink_primary, s.reason);
                ImGui::TableNextColumn(); wrapped(p.ink_primary, score_text(s.keep_score));
            }
        }
        if (!narrow) ImGui::EndTable();
    } else if (sc.mode == DrillMode::SwapThree) {
        heading("换三张候选组合对比（Top 5）");
        if (!narrow) {
            if (!ImGui::BeginTable("##swap3_tbl", 3, flags)) return;
            ImGui::TableSetupColumn("换出 3 张", ImGuiTableColumnFlags_WidthStretch, 2.3f);
            ImGui::TableSetupColumn("评估要点", ImGuiTableColumnFlags_WidthStretch, 4.0f);
            ImGui::TableSetupColumn("评分", ImGuiTableColumnFlags_WidthStretch, 1.2f);
            ImGui::TableHeadersRow();
        }
        for (size_t i = 0; i < rev.swap_three_report.top_options.size(); ++i) {
            const auto& o = rev.swap_three_report.top_options[i];
            const bool user = o.tiles == rev.user_swap_tiles;
            if (i >= 5 && !user) continue;
            const auto color = i == 0 ? p.sem_optimal : (user ? p.sem_acceptable : p.ink_primary);
            const std::vector<TileId> tiles(o.tiles.begin(), o.tiles.end());
            auto lbl = tiles_to_compact_zh(tiles);
            lbl += i == 0 ? " *" : (user ? " <" : "");
            if (narrow) {
                if (i) ImGui::Separator();
                wrapped(color, lbl + " · 评分 " + score_text(o.score));
                wrapped(p.ink_secondary, o.reason);
            } else {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); wrapped(color, lbl);
                ImGui::TableNextColumn(); wrapped(p.ink_primary, o.reason);
                ImGui::TableNextColumn(); wrapped(p.ink_primary, score_text(o.score));
            }
        }
        if (!narrow) ImGui::EndTable();
    } else if (sc.mode == DrillMode::PengGangDecision) {
        heading("碰杠抉择方案对比");
        const bool pg_narrow = narrow || ImGui::GetContentRegionAvail().x < 430.0f * LayoutContext::current().density;
        if (!pg_narrow) {
            if (!ImGui::BeginTable("##pg_tbl", 4, flags)) return;
            ImGui::TableSetupColumn("抉择", ImGuiTableColumnFlags_WidthStretch, 2.0f);
            ImGui::TableSetupColumn("结果状态", ImGuiTableColumnFlags_WidthStretch, 2.1f);
            ImGui::TableSetupColumn("风控评估", ImGuiTableColumnFlags_WidthStretch, 2.3f);
            ImGui::TableSetupColumn("综合分", ImGuiTableColumnFlags_WidthStretch, 1.5f);
            ImGui::TableHeadersRow();
        }
        for (size_t i = 0; i < rev.meld_report.options.size(); ++i) {
            const auto& o = rev.meld_report.options[i];
            const bool user = o.action == rev.user_meld_action;
            const auto color = i == 0 ? p.sem_optimal : (user ? p.sem_acceptable : p.ink_primary);
            const bool risky = o.risk_label.find("高危") != std::string::npos || o.risk_label.find("严禁") != std::string::npos ||
                               o.risk_label.find("破坏") != std::string::npos || o.risk_label.find("丢") != std::string::npos ||
                               o.risk_label.find("拆毁") != std::string::npos;
            const auto risk_color = risky ? p.sem_danger : (i == 0 ? p.sem_optimal : p.ink_secondary);
            const auto lbl = meld_action_to_zh(o.action) + (i == 0 ? " *" : (user ? " <" : ""));
            const auto state = (o.shanten_after <= 0 ? std::string("听牌") : std::to_string(o.shanten_after) + "向") +
                               "（" + std::to_string(o.best_ukeire_count) + "张）";
            if (pg_narrow) {
                if (i) ImGui::Separator();
                wrapped(color, lbl + " · " + state + " · 综合分 " + score_text(o.score));
                wrapped(risk_color, o.risk_label);
                wrapped(p.ink_secondary, o.reason);
            } else {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); wrapped(color, lbl);
                ImGui::TableNextColumn(); wrapped(o.shanten_after <= 0 ? p.sem_optimal : p.ink_primary, state);
                ImGui::TableNextColumn(); wrapped(risk_color, o.risk_label);
                ImGui::TableNextColumn(); wrapped(p.ink_primary, score_text(o.score));
            }
        }
        if (!pg_narrow) {
            ImGui::EndTable();
            ImGui::PushFont(small_font());
            for (const auto& o : rev.meld_report.options) wrapped(p.ink_secondary, "• " + meld_action_to_zh(o.action) + "：" + o.reason);
            ImGui::PopFont();
        }
    } else if (sc.mode == DrillMode::TenpaiSpeed) {
        heading("精确听牌集合（共 " + std::to_string(rev.expected_waits.size()) + " 门）");
        const float w = std::min(36.0f * LayoutContext::current().density, ImGui::GetContentRegionAvail().x);
        const int cols = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + 3.0f) / (w + 3.0f)));
        draw_tile_strip("rev_waits", rev.expected_waits, w, w * 1.4f, Suit::None, cols);
    }
}

std::string candidate_state(const DiscardCandidate& c) {
    if (c.violates_void_rule) return "未打缺";
    if (c.ukeire.shanten <= 0) return "听牌";
    return std::to_string(c.ukeire.shanten) + "向";
}

const ImVec4& safety_color(SafetyLevel level) {
    const auto& p = palette();
    if (level == SafetyLevel::Genbutsu || level == SafetyLevel::WallProtected) return p.sem_optimal;
    if (level == SafetyLevel::HighDangerBigHand) return p.sem_danger;
    if (level == SafetyLevel::LiveMiddle) return p.sem_flaw;
    return p.ink_secondary;
}

std::string ukeire_count(const DiscardCandidate& c) {
    return std::to_string(c.ukeire.ukeire_kinds) + "门/" + std::to_string(c.ukeire.remaining_count) + "张";
}

void candidate_notes(const DiscardCandidate& c) {
    const auto& p = palette();
    char ev_num[32];
    std::snprintf(ev_num, sizeof(ev_num), "%+.2f", c.ev_score);
    wrapped(p.ink_primary, "净 EV " + std::string(ev_num) + " 底分 · 优质进张 " +
                           std::to_string(c.ukeire.good_shape_kinds) + " 门");
    if (!c.value_detail.empty()) wrapped(p.accent_primary, "打点：" + c.value_detail);
    if (!c.safety_note.empty()) wrapped(p.ink_secondary, "防守：" + c.safety_note);
}

void candidate_detail(const DiscardCandidate& c, bool show_wait_tiles) {
    const auto& p = palette();
    begin_card("##candidate_detail", p.card_bg);
    heading("打 " + tile_to_zh(c.tile) + " · 有效进张 " + ukeire_count(c));
    if (show_wait_tiles) {
        const float d = LayoutContext::current().density;
        const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const float w = std::min(32.0f * d, available), spacing = 4.0f * d;
        const int cols = std::max(1, static_cast<int>((available + spacing) / (w + spacing)));
        int shown = 0;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(spacing, 2.0f * d));
        for (const auto& u : c.ukeire.tiles) {
            if (u.remaining <= 0) continue;
            if (shown++ % cols != 0) ImGui::SameLine(0.0f, spacing);
            ImGui::BeginGroup();
            TileVisualOptions tile;
            tile.width = w; tile.height = w * 1.4f;
            tile.badge = u.is_good_shape ? TileBadge::GoodShape : TileBadge::None;
            draw_tile_widget(("detail_wait_" + std::to_string(u.tile)).c_str(), u.tile, tile);
            ImGui::PushFont(small_font());
            ImGui::TextColored(p.ink_secondary, "x%d", u.remaining);
            ImGui::PopFont();
            ImGui::EndGroup();
        }
        ImGui::PopStyleVar();
        if (shown == 0) wrapped(p.ink_secondary, "没有剩余有效进张");
        ImGui::Spacing();
    } else if (c.ukeire.remaining_count <= 0) {
        wrapped(p.ink_secondary, "没有剩余有效进张");
    }
    candidate_notes(c);
    end_card();
}

// Both representations submit one hit area per candidate. Hover is an enhancement, never a source of pinned state.
void handle_candidate(AppController& app, const DiscardCandidate& c, bool clicked, bool enable_tooltip,
                      const DiscardCandidate*& hovered_tooltip) {
    if (accepted_tap(clicked)) app.selected_candidate_tile = app.selected_candidate_tile == c.tile ? kInvalidTile : c.tile;
    if (LayoutContext::current().pointer != PointerMode::Mouse || !ImGui::IsItemHovered()) return;
    app.hovered_candidate_tile = c.tile;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (enable_tooltip) hovered_tooltip = &c;
}

void compact_candidate(AppController& app, const DiscardCandidate& c, bool user, bool desktop_split_hover,
                       const DiscardCandidate*& hovered_tooltip) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    const bool pinned = app.selected_candidate_tile == c.tile;
    const float pad = 8.0f * ctx.density, w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float text_w = std::max(1.0f, w - 2.0f * pad - 18.0f * ctx.density);
    std::string title = "打 " + tile_to_zh(c.tile);
    if (c.combined_rank == 1) title += " · 最优";
    if (user) title += " · 你选";
    title += " · " + candidate_state(c) + " · " + ukeire_count(c);
    const auto summary = "打点：" + (c.value_label.empty() ? std::string("平胡 1x") : c.value_label) + " · 安全：" + c.safety_label;
    ImFont* bf = bold_font();
    ImFont* sf = small_font();
    const float title_h = bf->CalcTextSizeA(bf->FontSize, FLT_MAX, text_w, title.c_str()).y;
    const float sub_h = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, text_w, summary.c_str()).y;
    const float h = std::max(ctx.min_tap_target(), title_h + sub_h + 2.0f * pad + 2.0f * ctx.density);
    const auto pos = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(("##row_" + std::to_string(c.tile)).c_str(), ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    const bool hovered = ctx.pointer == PointerMode::Mouse && ImGui::IsItemHovered();
    auto* dl = ImGui::GetWindowDrawList();
    const ImVec2 end(pos.x + w, pos.y + h);
    dl->AddRectFilled(pos, end, ImGui::GetColorU32(pinned ? p.sem_accept_bg : (hovered ? p.card_hover : p.card_bg)), 8.0f * ctx.density);
    if (pinned || ImGui::IsItemFocused()) {
        dl->AddRect(pos, end, ImGui::GetColorU32(pinned ? p.sem_acceptable : p.accent_primary), 8.0f * ctx.density);
    }
    if (pinned) draw_icon_check(dl, ImVec2(end.x - pad - 4.0f * ctx.density, pos.y + pad + bf->FontSize * 0.5f),
                                5.5f * ctx.density, ImGui::GetColorU32(p.sem_acceptable));
    const auto tc = c.violates_void_rule || c.regresses_shanten ? p.sem_danger : (c.combined_rank == 1 ? p.sem_optimal : p.ink_primary);
    dl->AddText(bf, bf->FontSize, ImVec2(pos.x + pad, pos.y + pad), ImGui::GetColorU32(tc), title.c_str(), nullptr, text_w);
    dl->AddText(sf, sf->FontSize, ImVec2(pos.x + pad, pos.y + pad + title_h + 2.0f * ctx.density),
                ImGui::GetColorU32(p.ink_secondary), summary.c_str(), nullptr, text_w);
    handle_candidate(app, c, clicked, desktop_split_hover, hovered_tooltip);
}

void wide_candidate(AppController& app, const DiscardCandidate& c, bool user, bool enable_tooltip,
                    const DiscardCandidate*& hovered_tooltip) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    const auto tile = tile_to_zh(c.tile) + (c.combined_rank == 1 ? " *" : (user ? " <" : ""));
    const auto state_color = c.violates_void_rule || c.regresses_shanten ? p.sem_danger : (c.ukeire.shanten <= 0 ? p.sem_optimal : p.ink_primary);
    const auto value_color = c.expected_fan >= 2.0 ? p.accent_primary : (c.expected_fan >= 0.8 ? p.sem_optimal : p.ink_secondary);
    float height = ctx.pointer == PointerMode::Touch ? ctx.min_tap_target() : ImGui::GetTextLineHeight() + 8.0f * ctx.density;
    ImGui::TableNextRow();
    // Keep the submitted answer marked independently of the candidate under study.
    if (user) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, ImGui::GetColorU32(p.card_bg));
    float row_start_y = 0.0f;
    int col_idx = 0;
    auto cell = [&](const ImVec4& color, const std::string& value) {
        ImGui::TableSetColumnIndex(col_idx);
        if (col_idx == 0) row_start_y = ImGui::GetCursorPosY();
        ++col_idx;
        wrapped(color, value);
        height = std::max(height, ImGui::GetItemRectSize().y);
    };
    cell(c.combined_rank == 1 ? p.sem_optimal : (user ? p.sem_acceptable : p.ink_primary), tile);
    cell(state_color, candidate_state(c));
    cell(p.ink_primary, ukeire_count(c));
    cell(value_color, c.value_label.empty() ? "平胡 1x" : c.value_label);
    cell(safety_color(c.safety), c.safety_label);

    // Rewind column 0 to the row top so the spanning selectable never overlaps the next row.
    ImGui::TableSetColumnIndex(0);
    ImGui::SetCursorPosY(row_start_y);
    ImGui::PushStyleColor(ImGuiCol_Header, p.sem_accept_bg);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    const bool clicked = ImGui::Selectable(("##row_" + std::to_string(c.tile)).c_str(), app.selected_candidate_tile == c.tile,
                                           ImGuiSelectableFlags_SpanAllColumns, ImVec2(0.0f, height));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    handle_candidate(app, c, clicked, enable_tooltip, hovered_tooltip);
}

void render_candidates(AppController& app, const OfflineReview& rev, bool narrow, TileId stage_ukeire_tile,
                       bool desktop_split_hover) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    heading("候选出牌综合对比");
    ImGui::PushFont(small_font());
    const std::string hint = desktop_split_hover
        ? "点选锁定左侧进张 · 悬停查看 EV 与详情"
        : (ctx.pointer == PointerMode::Touch || narrow ? "点选看进张与详情，再点收起" : "点选看详情 · 悬停预览进张与 EV");
    if (next_fits(ImGui::CalcTextSize(hint.c_str()).x)) ImGui::SameLine();
    wrapped(p.ink_secondary, hint);
    ImGui::PopFont();
    const TileId old_pin = app.selected_candidate_tile;
    const DiscardCandidate* hovered_tooltip = nullptr;
    if (!narrow) {
        if (!ImGui::BeginTable("##cand_tbl", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) return;
        ImGui::TableSetupColumn("出牌", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn("向听", ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn("进张", ImGuiTableColumnFlags_WidthStretch, 1.9f);
        ImGui::TableSetupColumn("打点(EV)", ImGuiTableColumnFlags_WidthStretch, 2.2f);
        ImGui::TableSetupColumn("安全度", ImGuiTableColumnFlags_WidthStretch, 2.3f);
        ImGui::TableHeadersRow();
    }
    auto& coach_ui = ui_state_for(app).coach;
    for (size_t i = 0; i < rev.analysis.candidates.size(); ++i) {
        const auto& c = rev.analysis.candidates[i];
        const bool user = c.tile == rev.user_discard;
        if (!coach_ui.show_all_candidates && i >= 4 && !user && c.tile != old_pin) continue;
        if (narrow) {
            compact_candidate(app, c, user, desktop_split_hover, hovered_tooltip);
            // Use one snapshot to avoid opening the same child twice in a frame that switches rows.
            if (!desktop_split_hover && c.tile == old_pin) candidate_detail(c, c.tile != stage_ukeire_tile);
        } else {
            wide_candidate(app, c, user, desktop_split_hover || !ctx.compact(), hovered_tooltip);
        }
    }
    if (!narrow) {
        ImGui::EndTable();
        if (!desktop_split_hover) {
            for (const auto& c : rev.analysis.candidates) {
                if (app.selected_candidate_tile == c.tile) { candidate_detail(c, c.tile != stage_ukeire_tile); break; }
            }
        }
    }
    if (hovered_tooltip) {
        const float inner = std::min(ImGui::GetFontSize() * 19.0f, ctx.safe_size().x * 0.65f);
        ImGui::SetNextWindowSize(ImVec2(inner + 2.0f * ImGui::GetStyle().WindowPadding.x, 0.0f));
        if (ImGui::BeginTooltip()) {
            heading("打 " + tile_to_zh(hovered_tooltip->tile));
            candidate_notes(*hovered_tooltip);
            ImGui::EndTooltip();
        }
    }
    if (rev.analysis.candidates.size() > 4) {
        ImGui::PushFont(small_font());
        ImGui::PushStyleColor(ImGuiCol_Text, p.ink_secondary);
        const char* label = coach_ui.show_all_candidates ? "收起候选列表###candidate_list_toggle" : "展开全部候选出牌###candidate_list_toggle";
        const float w = std::min(ImGui::GetContentRegionAvail().x, ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * ImGui::GetStyle().FramePadding.x);
        if (accepted_tap(ImGui::Button(label, ImVec2(w, action_height())))) coach_ui.show_all_candidates = !coach_ui.show_all_candidates;
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
}

void citation(const KbEntry& entry) {
    const auto& p = palette();
    source_badge(kb_layer_badge(entry.layer, entry.scope), entry.layer == KbLayer::GeneralBuiltin ? p.kb_general : p.kb_personal);
    ImGui::PushFont(bold_font());
    if (next_fits(ImGui::CalcTextSize(entry.heading.c_str()).x)) ImGui::SameLine();
    wrapped(p.ink_primary, entry.heading);
    ImGui::PopFont();
    ImGui::PushFont(small_font());
    if (entry.summary.rfind("速记：", 0) == 0 || entry.summary.rfind("速记:", 0) == 0) {
        const size_t nl = entry.summary.find('\n');
        if (nl == std::string::npos) {
            wrapped(p.ink_primary, entry.summary);
        } else {
            wrapped(p.ink_primary, entry.summary.substr(0, nl));
            wrapped(p.ink_secondary, entry.summary.substr(nl + 1));
        }
    } else {
        wrapped(p.ink_secondary, entry.summary);
    }
    ImGui::PopFont();
}

void render_citations(const OfflineReview& rev) {
    const auto& p = palette();
    heading("命中知识库依据");
    if (rev.kb_citations.primary.empty() && rev.matched_tags.empty()) {
        ImGui::PushFont(small_font());
        wrapped(p.ink_secondary, "当前局面以基础向听与最大进张为主，未触发特殊口诀例外。");
        ImGui::PopFont();
    }
    int shown = 0;
    for (const auto& entry : rev.kb_citations.primary) {
        if (++shown > 3) break;
        begin_card(("##kb_card_" + entry.id).c_str(), p.card_bg);
        citation(entry);
        end_card();
    }
    if (!rev.kb_citations.supplementary.empty()) {
        auto* storage = ImGui::GetStateStorage();
        const auto id = ImGui::GetID("kb_supplement_open");
        const bool open = storage->GetBool(id);
        const char* label = open ? "收起进阶原理补充###kb_supplement" : "展开进阶原理补充###kb_supplement";
        if (accepted_tap(ImGui::Button(label, ImVec2(ImGui::GetContentRegionAvail().x, action_height())))) storage->SetBool(id, !open);
        if (storage->GetBool(id)) {
            for (const auto& sup : rev.kb_citations.supplementary) {
                ImGui::Separator();
                citation(sup);
            }
        }
    }
}

void render_ai(AppController& app) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    const auto snap = app.ai_coach().snapshot();
    const float w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float h = action_height();
    const bool active = snap.is_streaming || snap.has_error || !snap.visible_history.empty() || !snap.current_stream_buffer.empty();
    if (!active) {
        ImGui::PushStyleColor(ImGuiCol_Button, p.card_bg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, p.card_hover);
        ImGui::PushStyleColor(ImGuiCol_Text, p.accent_primary);
        const char* label = ctx.show_shortcuts() ? "AI 结合笔记深度讲解 (A)###ai_explain" : "AI 结合笔记深度讲解###ai_explain";
        if (ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * ImGui::GetStyle().FramePadding.x > w) label = "AI 教练讲解###ai_explain";
        if (accepted_tap(ImGui::Button(label, ImVec2(w, std::max(h, 40.0f * ctx.density))))) app.request_ai_explanation();
        ImGui::PopStyleColor(3);
        return;
    }
    ImGui::PushFont(bold_font());
    wrapped(p.accent_primary, "AI 教练深度讲解");
    ImGui::PopFont();
    const char* action = snap.is_streaming ? "停止生成" : "重新生成";
    const float bw = std::min(w, ImGui::CalcTextSize(action).x + 2.0f * ImGui::GetStyle().FramePadding.x);
    if (next_fits(bw)) ImGui::SameLine(0, ImGui::GetCursorScreenPos().x + w - ImGui::GetItemRectMax().x - bw);
    if (snap.is_streaming) {
        ImGui::PushStyleColor(ImGuiCol_Button, p.sem_danger_bg);
        ImGui::PushStyleColor(ImGuiCol_Text, p.sem_danger);
        if (accepted_tap(ImGui::Button(action, ImVec2(bw, h)))) app.cancel_ai();
        ImGui::PopStyleColor(2);
    } else if (accepted_tap(ImGui::Button(action, ImVec2(bw, h)))) {
        app.request_ai_explanation();
    }
    if (snap.has_error) wrapped(p.sem_danger, snap.error_message);
    for (const auto& msg : snap.visible_history) {
        if (msg.role == "user") wrapped(p.kb_general, "追问：" + msg.content);
        else wrapped(p.ink_primary, msg.content);
    }
    if (!snap.current_stream_buffer.empty()) wrapped(p.ink_primary, snap.current_stream_buffer);
    else if (snap.is_streaming) wrapped(p.ink_secondary, "正在结合精确牌理数据与笔记生成讲解...");
    if (!snap.is_streaming && !snap.visible_history.empty()) {
        auto& coach_ui = ui_state_for(app).coach;
        vertical_gap(6.0f);
        const float send_w = std::min(w, std::max(ctx.min_tap_target(), ImGui::CalcTextSize("发送").x + 2.0f * ImGui::GetStyle().FramePadding.x));
        const bool stack = w - send_w - ImGui::GetStyle().ItemSpacing.x < 10.0f * ImGui::GetFontSize();
        ImGui::SetNextItemWidth(stack ? w : w - send_w - ImGui::GetStyle().ItemSpacing.x);
        const bool enter = ImGui::InputTextWithHint("##ai_followup", "继续追问", coach_ui.followup_buf, sizeof(coach_ui.followup_buf), ImGuiInputTextFlags_EnterReturnsTrue);
        if (!stack) ImGui::SameLine();
        const bool send = accepted_tap(ImGui::Button("发送", ImVec2(stack ? w : send_w, h)));
        if ((enter || send) && coach_ui.followup_buf[0] != '\0') {
            app.send_ai_followup(coach_ui.followup_buf);
            coach_ui.followup_buf[0] = '\0';
        }
    }
}

} // namespace

float render_coach_drawer(AppController& app, float drawer_width, float drawer_height, bool new_round,
                          TileId stage_ukeire_tile, bool desktop_split_hover) {
    const auto& ctx = LayoutContext::current();
    const auto& p = palette();
    app.hovered_candidate_tile = kInvalidTile;
    if (new_round) {
        auto& coach_ui = ui_state_for(app).coach;
        coach_ui.show_all_candidates = false;
        coach_ui.followup_buf[0] = '\0';
    }
    const bool compact_header = ctx.low_height() || drawer_height < 360.0f * ctx.density;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.drawer_bg);
    const float pad = (ctx.compact() ? 12.0f : (ctx.viewport == ViewportClass::ExpandedDesktop ? 22.0f : 20.0f)) * ctx.density;
    const float pad_y = (compact_header ? 8.0f : 16.0f) * ctx.density;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad_y));
    if (new_round) ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));
    const bool visible = ImGui::BeginChild("##coach_drawer", ImVec2(drawer_width, drawer_height), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float scroll = ImGui::GetScrollY();
    if (visible) {
        if (!ctx.portrait_sheet()) {
            const auto wp = ImGui::GetWindowPos();
            ImGui::GetWindowDrawList()->AddLine(wp, ImVec2(wp.x, wp.y + drawer_height), ImGui::GetColorU32(p.hairline));
        }
        if (new_round) ImGui::GetStateStorage()->SetBool(ImGui::GetID("kb_supplement_open"), false);
        const auto fp = ImGui::GetStyle().FramePadding;
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(fp.x, std::max(fp.y, (ctx.min_tap_target() - ImGui::GetFontSize()) * 0.5f)));
        const auto& sc = app.current_scenario();
        const auto& rev = app.current_review();
        render_verdict(rev, compact_header);
        const float content_w = ImGui::GetContentRegionAvail().x;
        const bool narrow = content_w < std::max(380.0f * ctx.density, 21.0f * ImGui::GetFontSize());
        if (sc.mode == DrillMode::Dingque || sc.mode == DrillMode::SwapThree || sc.mode == DrillMode::PengGangDecision || sc.mode == DrillMode::TenpaiSpeed) {
            render_special_report(sc, rev, narrow);
        } else {
            render_candidates(app, rev, narrow, stage_ukeire_tile, desktop_split_hover);
        }
        const float section_gap = ctx.viewport == ViewportClass::ExpandedDesktop ? 12.0f : 10.0f;
        if (!sc.curated_explanation.empty()) {
            vertical_gap(section_gap);
            render_puzzle_note(sc);
        }
        vertical_gap(section_gap);
        render_citations(rev);
        vertical_gap(ctx.low_height() ? 6.0f : 8.0f);
        ImGui::Separator();
        ImGui::Spacing();
        render_ai(app);
        ImGui::PopStyleVar();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    return scroll;
}

} // namespace mt::ui
