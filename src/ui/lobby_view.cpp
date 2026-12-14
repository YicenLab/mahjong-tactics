#include "ui/lobby_view.hpp"
#include "ui/beginner_course_view.hpp"
#include "ui/file_dialog.hpp"
#include "ui/layout_context.hpp"
#include "ui/memory_dojo_view.hpp"
#include "ui/theme.hpp"
#include "ui/ui_state.hpp"
#include "ui/ui_widgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mt::ui {
namespace {

using widgets::font_or_default;
ImU32 color(ImVec4 c) { return ImGui::ColorConvertFloat4ToU32(c); }
ImVec2 measure(ImFont* font, const char* text, float wrap = 0.0f) {
    return font->CalcTextSizeA(font->FontSize, FLT_MAX, wrap, text);
}

bool hit_button(const char* id, float w, float h) {
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h), ImGuiButtonFlags_EnableNav);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return accepted_tap(pressed);
}

bool highlighted() {
    return ImGui::IsItemHovered() || (ImGui::GetIO().NavVisible && ImGui::IsItemFocused());
}

struct LobbyCard {
    std::string id, title, subtitle, badge;
    ImVec4 badge_color;
    bool selected = false;
};

struct CardMetrics {
    float pad, inner, badge_w, badge_h, badge_y, title_h, sub_y, height;
};

CardMetrics measure_card(const LobbyCard& card, float w, float min_h) {
    ImFont* bf = font_or_default(fonts().bold);
    ImFont* sf = font_or_default(fonts().small);
    CardMetrics m{};
    m.pad = std::min(18.0f * LayoutContext::current().density, w * 0.09f);
    m.inner = std::max(1.0f, w - 2.0f * m.pad);
    m.title_h = measure(bf, card.title.c_str(), m.inner).y;
    float heading_h = m.title_h;
    if (!card.badge.empty()) {
        const float fs = sf->FontSize * 0.88f;
        const float badge_wrap = std::max(1.0f, m.inner - 14.0f);
        const auto sz = sf->CalcTextSizeA(fs, FLT_MAX, badge_wrap, card.badge.c_str());
        m.badge_w = std::min(m.inner, std::ceil(sz.x) + 14.0f);
        m.badge_h = sz.y + 6.0f;
        const bool beside = measure(bf, card.title.c_str()).x + 8.0f + m.badge_w <= m.inner;
        m.badge_y = beside ? m.pad : m.pad + m.title_h + 4.0f;
        heading_h = std::max(heading_h, m.badge_y - m.pad + m.badge_h);
    }
    m.sub_y = m.pad + heading_h + 6.0f;
    m.height = std::max(min_h, m.sub_y + measure(sf, card.subtitle.c_str(), m.inner).y + m.pad);
    return m;
}

bool draw_card(const LobbyCard& card, const CardMetrics& m, float w, float h) {
    const auto& pal = palette();
    const auto p = ImGui::GetCursorScreenPos();
    const bool clicked = hit_button(card.id.c_str(), w, h);
    const bool hov = highlighted();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 end(p.x + w, p.y + h);
    dl->AddRectFilled(p, end, color(card.selected ? pal.felt_card_active : (hov ? pal.felt_card_hover : pal.felt_card_bg)), 12.0f);
    dl->AddRect(p, end, color(card.selected ? pal.accent_primary : (hov ? pal.felt_border_active : pal.felt_border)),
                12.0f, 0, card.selected ? 1.8f : 1.0f);
    ImFont* bf = font_or_default(fonts().bold);
    ImFont* sf = font_or_default(fonts().small);
    dl->AddText(bf, bf->FontSize, ImVec2(p.x + m.pad, p.y + m.pad), color(pal.felt_text_main),
                card.title.c_str(), nullptr, m.inner);
    dl->AddText(sf, sf->FontSize, ImVec2(p.x + m.pad, p.y + m.sub_y), color(pal.felt_text_muted),
                card.subtitle.c_str(), nullptr, m.inner);
    if (!card.badge.empty()) {
        const float x = m.badge_y == m.pad ? p.x + w - m.pad - m.badge_w : p.x + m.pad;
        const ImVec2 b(x, p.y + m.badge_y);
        ImVec4 tint = card.badge_color;
        tint.w = 0.20f;
        dl->AddRectFilled(b, ImVec2(b.x + m.badge_w, b.y + m.badge_h), color(tint), m.badge_h * 0.5f);
        dl->AddText(sf, sf->FontSize * 0.88f, ImVec2(b.x + 7.0f, b.y + 3.0f), color(card.badge_color),
                    card.badge.c_str(), nullptr, std::max(1.0f, m.badge_w - 14.0f));
    }
    return clicked;
}

// Measure once before submitting items: every row is as tall as its longest card,
// even on the first frame after a rotation, font change or opening the drill picker.
struct CardGrid {
    int columns;
    float gap_x, gap_y, card_w, height = 0.0f;
    std::vector<CardMetrics> metrics;
    std::vector<float> rows;

    CardGrid(std::span<const LobbyCard> cards, int cols, float width, float dx, float dy, float min_h)
        : columns(cols), gap_x(dx), gap_y(dy), card_w(std::max(1.0f, (width - (cols - 1) * dx) / cols)) {
        for (std::size_t i = 0; i < cards.size(); ++i) {
            if (i % columns == 0) rows.push_back(0.0f);
            metrics.push_back(measure_card(cards[i], card_w, min_h));
            rows.back() = std::max(rows.back(), metrics.back().height);
        }
        for (const float row_h : rows) height += row_h;
        if (!rows.empty()) height += (static_cast<float>(rows.size()) - 1.0f) * gap_y;
    }

    int draw(std::span<const LobbyCard> cards, float x, float y) const {
        int chosen = -1;
        for (std::size_t i = 0; i < cards.size(); ++i) {
            const int col = static_cast<int>(i % columns);
            const float rh = rows[i / columns];
            ImGui::SetCursorPos(ImVec2(x + col * (card_w + gap_x), y));
            if (draw_card(cards[i], metrics[i], card_w, rh)) chosen = static_cast<int>(i);
            if (col == columns - 1) y += rh + gap_y;
        }
        return chosen;
    }
};

float draw_top_actions(AppController& app, const std::string& name, float width, float margin, float top) {
    const auto& ctx = LayoutContext::current();
    const auto& pal = palette();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* bf = font_or_default(fonts().body);
    const float room = std::max(1.0f, width - 2.0f * margin);
    const float h = std::max({38.0f, bf->FontSize * 2.0f, ctx.min_tap_target()});
    const float rule_w = std::min(room, std::max(132.0f, measure(bf, name.c_str()).x + 62.0f));
    const float gear_label_w = std::max(96.0f, bf->FontSize * 5.2f);
    const bool icon_only = rule_w + gear_label_w + 8.0f > room;
    const float gear_w = std::min(room, icon_only ? h : gear_label_w);
    const bool stack = rule_w + 8.0f + gear_w > room;

    ImGui::SetCursorPos(ImVec2(margin, top));
    auto p = ImGui::GetCursorScreenPos();
    if (hit_button("##lobby_ruleset_picker", rule_w, h)) ui_state_for(app).overlays.ruleset_picker_open = true;
    bool hov = highlighted();
    if (ImGui::IsItemHovered() && ctx.pointer == PointerMode::Mouse) {
        ImGui::SetTooltip("切换麻种与规则（当前：%s）", name.c_str());
    }
    const ImVec2 end(p.x + rule_w, p.y + h);
    dl->AddRectFilled(p, end, color(hov ? pal.felt_hud_hover : pal.felt_hud_bg), h * 0.5f);
    dl->AddRect(p, end, color(hov ? pal.felt_border_active : pal.felt_border), h * 0.5f);
    const ImVec2 tile(p.x + 15.0f, p.y + (h - 14.0f) * 0.5f);
    dl->AddRect(tile, ImVec2(tile.x + 11.0f, tile.y + 14.0f), color(pal.accent_primary), 2.5f, 0, 1.5f);
    dl->AddCircleFilled(ImVec2(tile.x + 5.5f, tile.y + 7.0f), 2.1f, color(pal.accent_primary), 10);
    dl->AddText(bf, bf->FontSize, ImVec2(p.x + 34.0f, p.y + (h - bf->FontSize) * 0.5f), color(pal.felt_text_main), name.c_str());
    const float cx = end.x - 17.0f, cy = p.y + h * 0.5f;
    dl->AddTriangleFilled(ImVec2(cx - 4, cy - 2), ImVec2(cx + 4, cy - 2), ImVec2(cx, cy + 3),
                          color(hov ? pal.felt_text_main : pal.felt_text_muted));

    const float gear_y = stack ? top + h + 8.0f : top;
    ImGui::SetCursorPos(ImVec2(width - margin - gear_w, gear_y));
    p = ImGui::GetCursorScreenPos();
    if (hit_button("##lobby_settings", gear_w, h)) ui_state_for(app).overlays.settings_open = true;
    hov = highlighted();
    if (hov) dl->AddRectFilled(p, ImVec2(p.x + gear_w, p.y + h), color(pal.felt_hud_hover), h * 0.5f);
    const auto ink = color(hov ? pal.felt_text_main : pal.felt_text_muted);
    draw_icon_gear(dl, ImVec2(p.x + (icon_only ? gear_w * 0.5f : 22.0f), p.y + h * 0.5f), 8.0f, ink);
    if (!icon_only) dl->AddText(bf, bf->FontSize, ImVec2(p.x + 40.0f, p.y + (h - bf->FontSize) * 0.5f), ink, "设置");
    return gear_y + h;
}

float centered_text(const char* text, ImFont* f, ImVec4 ink, float center, float y, float room) {
    const auto sz = measure(f, text, room);
    const float x = center - std::min(room, sz.x) * 0.5f;
    ImGui::SetCursorPos(ImVec2(x, y));
    ImGui::PushFont(f);
    ImGui::PushTextWrapPos(x + room);
    ImGui::TextColored(ink, "%s", text);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    return y + sz.y;
}

float draw_hero(AppController& app, float center, float room, float y, float s) {
    const auto& pal = palette();
    const float tap = LayoutContext::current().min_tap_target();
    if (pal.stealth_mode) {
        y = centered_text("策略练习", font_or_default(fonts().heading), pal.felt_text_main, center, y, room);
    } else {
        y = centered_text("雀 理 破 局", font_or_default(fonts().display), pal.felt_text_main, center, y, room);
    }
    ImFont* body = font_or_default(fonts().body);
    const auto name = app.active_ruleset() ? app.active_ruleset()->display_name() : std::string("四川麻将");
    const std::string sub = pal.stealth_mode ? (name + " · 练习模式") : (name + "  ·  牌效精算与博弈进阶");
    if (measure(body, sub.c_str()).x <= room) {
        y = centered_text(sub.c_str(), body, pal.felt_text_muted, center, y + 8.0f, room);
    } else {
        y = centered_text(name.c_str(), body, pal.felt_text_muted, center, y + 8.0f, room);
        y = centered_text(pal.stealth_mode ? "练习模式" : "牌效精算与博弈进阶", body, pal.felt_text_muted, center, y + 2.0f, room);
    }
    y += 15.0f;
    const float w = std::min(320.0f * s, room), h = std::max(56.0f * s, tap);
    ImGui::SetCursorPos(ImVec2(center - w * 0.5f, y));
    ImGui::PushFont(font_or_default(fonts().heading));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, pal.stealth_mode ? 6.0f : 12.0f);
    if (pal.stealth_mode) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, pal.felt_card_bg);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.felt_card_hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.felt_card_active);
        ImGui::PushStyleColor(ImGuiCol_Text, pal.felt_text_main);
        ImGui::PushStyleColor(ImGuiCol_Border, pal.felt_border_active);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Button, pal.accent_primary);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.accent_hover);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.accent_active);
        ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_ink);
    }
    if (accepted_tap(ImGui::Button("开始实战练习", ImVec2(w, h)))) {
        app.start_drill(DrillMode::RandomMatch, PhaseFilter::Any, false);
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopStyleColor(pal.stealth_mode ? 5 : 4);
    ImGui::PopStyleVar(pal.stealth_mode ? 2 : 1);
    ImGui::PopFont();
    y += h + 14.0f;

    const auto n_lessons = beginner_lesson_count(app);
    const auto stats = app.deck_repo().compute_stats("deck_builtin_beginner");
    const bool done = stats.total_cards > 0 && stats.mastered_cards >= stats.total_cards;
    char label[128];
    if (n_lessons == 0) std::snprintf(label, sizeof(label), "新手入门课程 →");
    else if (done) std::snprintf(label, sizeof(label), "新手入门课程（%zu 课 · 已掌握） →", n_lessons);
    else if (stats.mastered_cards > 0) {
        std::snprintf(label, sizeof(label), "新手入门课程（%zu 课 · 已掌握 %d/%d） →",
                      n_lessons, stats.mastered_cards, stats.total_cards);
    } else std::snprintf(label, sizeof(label), "零基础？先看新手入门（%zu 课） →", n_lessons);
    ImFont* sf = font_or_default(fonts().small);
    const float pill_w = std::min(room, measure(sf, label).x + 48.0f);
    const float wrap = std::max(1.0f, pill_w - 44.0f);
    const float text_h = measure(sf, label, wrap).y;
    const float pill_h = std::max({tap, 34.0f, text_h + 16.0f});
    ImGui::SetCursorPos(ImVec2(center - pill_w * 0.5f, y));
    const auto p = ImGui::GetCursorScreenPos();
    if (hit_button("##lobby_beginner_course", pill_w, pill_h)) open_beginner_course_view(app);
    const bool hov = highlighted();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 end(p.x + pill_w, p.y + pill_h);
    dl->AddRectFilled(p, end, color(hov ? pal.felt_hud_hover : pal.felt_hud_bg), pill_h * 0.5f);
    dl->AddRect(p, end, color(hov ? pal.felt_border_active : pal.felt_border), pill_h * 0.5f);
    dl->AddCircleFilled(ImVec2(p.x + 17.0f, p.y + pill_h * 0.5f), 4.0f, color(done ? pal.sem_optimal : pal.accent_primary), 12);
    dl->AddText(sf, sf->FontSize, ImVec2(p.x + 30.0f, p.y + (pill_h - text_h) * 0.5f),
                color(hov ? pal.felt_text_main : pal.felt_text_muted), label, nullptr, wrap);
    return y + pill_h;
}

std::array<LobbyCard, 4> menu_cards(const AppController& app, const std::vector<DrillDescriptor>& drills) {
    const auto& pal = palette();
    const auto puzzles = app.puzzle_repo().compute_stats();
    const auto deck = app.deck_repo().compute_stats();
    std::string passed;
    if (puzzles.total > 0) {
        passed = puzzles.passed ? "已过 " + std::to_string(puzzles.passed) + "/" + std::to_string(puzzles.total)
                                : std::to_string(puzzles.total) + " 关";
    }
    std::string topics;
    for (std::size_t i = 0; i < std::min<std::size_t>(4, drills.size()); ++i) {
        std::string name = drills[i].title;
        constexpr std::string_view suffix = "专项";
        if (name.size() > suffix.size() && name.ends_with(suffix)) name.resize(name.size() - suffix.size());
        if (!topics.empty()) topics += " · ";
        topics += name;
    }
    const bool drawer_open = ui_state_for(app).lobby.drill_drawer_open;
    return {{
        {"##card_puzzles", "题库闯关", "精选拆搭题库 · 14张自由出牌精算", passed, pal.sem_optimal},
        {"##card_drills", "专项训练", topics.empty() ? "牌效与实战专项训练" : topics,
         drawer_open ? "已展开" : "", pal.accent_primary, drawer_open},
        {"##card_memory", "记忆牌组", "讲义精读与闪卡间隔复习",
         deck.due_cards > 0 ? std::to_string(deck.due_cards) + " 待复习" : "", pal.kb_personal},
        {"##card_custom", "自由摆牌", "录入实战手牌与局势复盘", "", pal.kb_general}
    }};
}

float draw_drill_picker(AppController& app, const std::string& name, const std::vector<DrillDescriptor>& drills,
                        float x, float y, float w, float s) {
    const auto& ctx = LayoutContext::current();
    const auto& pal = palette();
    const float pad = std::min(18.0f * ctx.density, w * 0.08f);
    const float inner = std::max(1.0f, w - 2.0f * pad);
    const float gap = 10.0f * ctx.density;
    const int max_cols = ctx.compact() ? 2 : ((drills.size() == 5 || drills.size() == 6) ? 3 : 4);
    const int cols = std::clamp(static_cast<int>((inner + gap) / ((ctx.compact() ? 174.0f : 144.0f) * s + gap)), 1, max_cols);
    std::vector<LobbyCard> cards;
    for (std::size_t i = 0; i < drills.size(); ++i) {
        auto it = app.stats().per_mode_hits.find(static_cast<int>(drills[i].mode));
        std::string accuracy;
        if (it != app.stats().per_mode_hits.end() && it->second.second > 0)
            accuracy = std::to_string(it->second.first) + "/" + std::to_string(it->second.second);
        cards.push_back({"##drill_btn_" + std::to_string(i), drills[i].title, drills[i].subtitle, accuracy, pal.sem_optimal});
    }
    const CardGrid grid(cards, cols, inner, gap, 12.0f, 84.0f * s);
    ImFont* sf = font_or_default(fonts().small);
    ImGui::PushFont(sf);
    const float frame_pad_y = std::max(5.0f * s, (ctx.min_tap_target() - sf->FontSize) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f * s, frame_pad_y));
    const float h = ImGui::GetFrameHeight();
    const char* phases[] = {"巡目:不限", "序盘", "中盘", "尾盘", "强制盯防"};
    std::array<float, 5> widths{};
    const float space = 6.0f * ctx.density;
    float group_w = 0.0f;
    for (int i = 0; i < 5; ++i) {
        const float padding = i == 4 ? h + ImGui::GetStyle().ItemInnerSpacing.x : 20.0f * s;
        widths[i] = std::min(inner, std::max(ctx.min_tap_target(), measure(sf, phases[i]).x + padding));
        group_w += widths[i] + (i == 0 ? 0.0f : space);
    }
    const std::string heading = "选择" + name + "专项考点与局势筛选";
    const auto heading_sz = measure(sf, heading.c_str(), inner);
    const bool one_row = !ctx.compact() && heading_sz.x + gap + group_w <= inner;
    float fx = one_row ? pad + inner - group_w : pad;
    float fy = one_row ? pad : pad + heading_sz.y + 8.0f;
    std::array<ImVec2, 5> slots{};
    for (int i = 0; i < 5; ++i) {
        if (fx > pad && (fx + widths[i] > pad + inner + 0.01f || (i == 4 && ctx.compact()))) {
            fx = pad;
            fy += h + space;
        }
        slots[i] = ImVec2(fx, fy);
        fx += widths[i] + space;
    }
    const float cards_y = fy + h + 12.0f;
    const float panel_h = cards_y + grid.height + pad;
    ImGui::SetCursorPos(ImVec2(x, y));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.felt_inner);
    if (ImGui::BeginChild("##drill_picker", ImVec2(w, panel_h), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::SetCursorPos(ImVec2(pad, one_row ? pad + (h - heading_sz.y) * 0.5f : pad));
        ImGui::PushTextWrapPos(pad + inner);
        ImGui::TextColored(pal.felt_text_muted, "%s", heading.c_str());
        ImGui::PopTextWrapPos();
        auto& lobby = ui_state_for(app).lobby;
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
        for (int i = 0; i < 4; ++i) {
            ImGui::SetCursorPos(slots[i]);
            const bool sel = lobby.selected_phase == i;
            ImGui::PushStyleColor(ImGuiCol_Button, sel ? pal.accent_primary : pal.felt_card_bg);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, sel ? pal.accent_hover : pal.felt_card_hover);
            ImGui::PushStyleColor(ImGuiCol_Text, sel ? pal.accent_ink : pal.felt_text_muted);
            if (accepted_tap(ImGui::Button(phases[i], ImVec2(widths[i], h)))) lobby.selected_phase = i;
            ImGui::PopStyleColor(3);
        }
        ImGui::SetCursorPos(slots[4]);
        ImGui::PushStyleColor(ImGuiCol_Text, pal.felt_text_muted);
        bool next = lobby.force_threat;
        if (accepted_tap(ImGui::Checkbox(phases[4], &next))) lobby.force_threat = next;
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        const int chosen = grid.draw(cards, pad, cards_y);
        if (chosen >= 0) app.start_drill(drills[chosen].mode, static_cast<PhaseFilter>(lobby.selected_phase), lobby.force_threat);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
    return y + panel_h;
}

void draw_footer(AppController& app, const std::string& name, float w, float min_y, float visible_h,
                 float margin, bool narrow, float s) {
    const auto& pal = palette();
    const auto& ctx = LayoutContext::current();
    ImFont* sf = font_or_default(fonts().small);
    ImGui::PushFont(sf);
    char info[256];
    std::snprintf(info, sizeof(info), "今日已练 %d 题 (正确率 %.0f%%)   ·   知识库: 雀理手札(%s) + %s进阶",
                  app.stats().total_answered, app.stats().accuracy_pct(),
                  app.knowledge_base().diagnostics().personal_live_active ? "本机实时" : "内置快照", name.c_str());
    const float room = std::max(1.0f, w - 2.0f * margin);
    const float bw = std::min(room, std::max(134.0f * s, ImGui::CalcTextSize("笔记牌例校验").x + 24.0f));
    const float bh = std::max(32.0f * s, ctx.min_tap_target());
    const bool stack = narrow || measure(sf, info).x + bw + 12.0f > room;
    const float text_w = stack ? room : room - bw - 12.0f;
    const float text_h = measure(sf, info, text_w).y;
    const float total_h = stack ? text_h + 8.0f + bh : std::max(text_h, bh);
    const float y = std::max(min_y + 20.0f, visible_h - total_h - 16.0f * ctx.density);
    ImGui::SetCursorPos(ImVec2(margin, stack ? y : y + (total_h - text_h) * 0.5f));
    ImGui::PushTextWrapPos(margin + text_w);
    ImGui::TextColored(pal.felt_text_muted, "%s", info);
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(ImVec2(stack ? margin : w - margin - bw, stack ? y + text_h + 8.0f : y));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.felt_hud_hover);
    ImGui::PushStyleColor(ImGuiCol_Text, pal.felt_text_muted);
    if (accepted_tap(ImGui::Button("笔记牌例校验", ImVec2(bw, bh)))) app.set_scene(AppScene::TableAudit);
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopStyleColor(3);
    ImGui::PopFont();
    ImGui::SetCursorPos(ImVec2(margin, y + total_h));
    ImGui::Dummy(ImVec2(0.0f, 12.0f * ctx.density));
}

float draw_update_banner(AppController& app, float x, float y, float w, float s) {
    const auto upd = app.updater().snapshot();
    const bool show = (upd.status == UpdateStatus::UpdateAvailable && !upd.dismissed) ||
                      upd.status == UpdateStatus::Downloading ||
                      upd.status == UpdateStatus::Verifying ||
                      upd.status == UpdateStatus::ReadyToRestart;
    if (!show) return y;

    const auto& ctx = LayoutContext::current();
    const auto& pal = palette();
    ImFont* bf = font_or_default(fonts().bold);
    ImFont* sf = font_or_default(fonts().small);
    const float pad = std::min(16.0f * ctx.density, w * 0.08f);
    const float inner = std::max(1.0f, w - 2.0f * pad);
    const float gap = 8.0f * ctx.density;
    const float bh = std::max(34.0f * s, ctx.min_tap_target());

    std::string title = "发现可用更新";
    if (upd.status == UpdateStatus::UpdateAvailable && upd.latest_release) {
        title = "发现新版本 " + upd.latest_release->tag_name + "（当前 v" + upd.current_version + "）";
    } else if (upd.status == UpdateStatus::Downloading) {
        title = "正在下载更新包";
    } else if (upd.status == UpdateStatus::Verifying) {
        title = "正在校验安装包并备份数据";
    } else if (upd.status == UpdateStatus::ReadyToRestart) {
        title = "准备完成，正在重启应用";
    }

    std::string body = upd.message;
    if (upd.status == UpdateStatus::UpdateAvailable) {
        body = upd.can_auto_update
                   ? "点击下方按钮将自动下载并更新程序，保留 userdata/ 下的配置、题库与记忆进度。"
                   : upd.message;
        if (upd.latest_release && !upd.latest_release->release_notes.empty()) {
            body += "\n" + upd.latest_release->release_notes;
        }
    }

    struct BtnDef { const char* label; int kind; float width; };
    std::vector<BtnDef> btns;
    auto push_btn = [&](const char* lbl, int kind) {
        const float bw = std::min(inner, std::max(ctx.min_tap_target(), measure(sf, lbl).x + 24.0f * s));
        btns.push_back({lbl, kind, bw});
    };
    if (upd.status == UpdateStatus::UpdateAvailable) {
        if (upd.can_auto_update) push_btn("立即更新（保留数据）###lobby_apply_update", 1);
        if (upd.latest_release && !upd.latest_release->html_url.empty()) {
            push_btn("查看发布页###lobby_open_release", upd.can_auto_update ? 0 : 1);
        }
        push_btn("稍后提醒###lobby_dismiss_update", 2);
    } else if (upd.status == UpdateStatus::Downloading) {
        push_btn("取消下载###lobby_cancel_update", 2);
    }

    float btn_area_h = 0.0f;
    if (!btns.empty()) {
        int rows = 1;
        float row_x = 0.0f;
        for (const auto& b : btns) {
            if (row_x > 0.0f && row_x + gap + b.width > inner) {
                ++rows;
                row_x = b.width;
            } else {
                row_x += (row_x > 0.0f ? gap : 0.0f) + b.width;
            }
        }
        btn_area_h = static_cast<float>(rows) * bh + static_cast<float>(rows - 1) * gap + 10.0f;
    }

    const float title_h = measure(bf, title.c_str(), inner).y;
    const float body_h = body.empty() ? 0.0f : measure(sf, body.c_str(), inner).y + 4.0f;
    const float bar_h = (upd.status == UpdateStatus::Downloading) ? (22.0f * ctx.density + 8.0f) : 0.0f;
    const float panel_h = pad + title_h + body_h + bar_h + btn_area_h + pad;

    ImGui::SetCursorPos(ImVec2(x, y));
    const auto screen_p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(screen_p, ImVec2(screen_p.x + w, screen_p.y + panel_h), color(pal.felt_card_bg), 12.0f);
    dl->AddRect(screen_p, ImVec2(screen_p.x + w, screen_p.y + panel_h), color(pal.accent_primary), 12.0f, 0, 1.4f);

    float cy = y + pad;
    ImGui::SetCursorPos(ImVec2(x + pad, cy));
    ImGui::PushFont(bf);
    ImGui::PushTextWrapPos(x + pad + inner);
    ImGui::TextColored(pal.accent_primary, "%s", title.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    cy += title_h + 4.0f;

    if (!body.empty()) {
        ImGui::SetCursorPos(ImVec2(x + pad, cy));
        ImGui::PushFont(sf);
        ImGui::PushTextWrapPos(x + pad + inner);
        ImGui::TextColored(pal.felt_text_muted, "%s", body.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        cy += body_h;
    }

    if (upd.status == UpdateStatus::Downloading) {
        const float frac = upd.total_bytes > 0
                               ? std::clamp(static_cast<float>(upd.downloaded_bytes) / static_cast<float>(upd.total_bytes), 0.0f, 1.0f)
                               : 0.0f;
        char prog[64];
        const double dl_mb = static_cast<double>(upd.downloaded_bytes) / (1024.0 * 1024.0);
        if (upd.total_bytes > 0) {
            const double tot_mb = static_cast<double>(upd.total_bytes) / (1024.0 * 1024.0);
            std::snprintf(prog, sizeof(prog), "%.1f / %.1f MB", dl_mb, tot_mb);
        } else {
            std::snprintf(prog, sizeof(prog), "%.1f MB", dl_mb);
        }
        ImGui::SetCursorPos(ImVec2(x + pad, cy));
        ImGui::PushFont(sf);
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, pal.accent_primary);
        ImGui::ProgressBar(frac, ImVec2(inner, 20.0f * ctx.density), prog);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        cy += bar_h;
    }

    if (!btns.empty()) {
        cy += 6.0f;
        float bx = x + pad;
        ImGui::PushFont(sf);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.0f);
        for (const auto& b : btns) {
            if (bx > x + pad && bx + b.width > x + pad + inner + 0.5f) {
                bx = x + pad;
                cy += bh + gap;
            }
            ImGui::SetCursorPos(ImVec2(bx, cy));
            if (b.kind == 1) {
                ImGui::PushStyleColor(ImGuiCol_Button, pal.accent_primary);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.accent_hover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.accent_active);
                ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_ink);
            } else {
                ImGui::PushStyleColor(ImGuiCol_Button, pal.felt_hud_bg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.felt_hud_hover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.felt_card_active);
                ImGui::PushStyleColor(ImGuiCol_Text, pal.felt_text_main);
            }
            const bool clicked = accepted_tap(ImGui::Button(b.label, ImVec2(b.width, bh)));
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::PopStyleColor(4);
            if (clicked) {
                const std::string_view key(b.label);
                if (key.find("lobby_apply_update") != std::string_view::npos) {
                    app.start_update_download_and_apply();
                } else if (key.find("lobby_open_release") != std::string_view::npos && upd.latest_release) {
                    if (!open_url_in_browser(upd.latest_release->html_url)) {
                        app.set_toast("未能打开浏览器：" + upd.latest_release->html_url);
                    }
                } else if (key.find("lobby_dismiss_update") != std::string_view::npos) {
                    app.updater().dismiss_banner();
                } else if (key.find("lobby_cancel_update") != std::string_view::npos) {
                    app.cancel_update();
                }
            }
            bx += b.width + gap;
        }
        ImGui::PopStyleVar();
        ImGui::PopFont();
    }

    return y + panel_h + 16.0f * ctx.density;
}
} // namespace

void render_lobby_view(AppController& app) {
    const auto avail = ImGui::GetContentRegionAvail();
    const auto origin = ImGui::GetCursorScreenPos(); // The host has already applied the safe insets.
    const auto& pal = palette();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (pal.floating_island_stage) {
        draw_stage_backdrop(dl, origin, avail, 14.0f, 16.0f);
    } else if (!pal.stealth_mode) {
        ImVec4 frame = pal.felt_border;
        frame.w *= 0.65f;
        dl->AddRect(ImVec2(origin.x + 20, origin.y + 20), ImVec2(origin.x + avail.x - 4, origin.y + avail.y - 4),
                    color(frame), 16.0f);
    }
    if (ImGui::BeginChild("##lobby_scroll", avail, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
        const auto& ctx = LayoutContext::current();
        const float w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const bool narrow = ctx.viewport == ViewportClass::CompactPortrait || w < 600.0f * ctx.density;
        const float margin = std::min(w * 0.08f, (narrow ? 16.0f : 32.0f) * ctx.density);
        const float room = std::max(1.0f, w - 2.0f * margin);
        const float s = std::clamp(ui_scale(), 0.9f, 2.20f);
        const auto name = app.active_ruleset() ? app.active_ruleset()->short_name() : std::string("四川麻将");
        const float top_h = draw_top_actions(app, name, w, margin, (ctx.compact() ? 14.0f : 28.0f) * ctx.density);
        auto& lobby = ui_state_for(app).lobby;
        const float hero_y = std::max(top_h + 12.0f * ctx.density, avail.y * (lobby.drill_drawer_open ? 0.05f : 0.12f));
        float y = draw_hero(app, w * 0.5f, room, hero_y, s) + 18.0f * ctx.density;
        const auto drills = app.active_ruleset() ? app.active_ruleset()->supported_drills() : std::vector<DrillDescriptor>{};
        const auto cards = menu_cards(app, drills);
        const int cols = narrow ? 1 : 2;
        const float gap = 18.0f * ctx.density;
        const float gw = std::min(room, cols * 340.0f * s + (cols - 1) * gap);
        const float gx = (w - gw) * 0.5f;
        y = draw_update_banner(app, gx, y, gw, s);
        const CardGrid grid(cards, cols, gw, gap, 14.0f * ctx.density, 84.0f * s);
        auto open_card = [&](int chosen) {
            switch (chosen) {
                case 0: app.set_scene(AppScene::PuzzleBank); break;
                case 1: lobby.drill_drawer_open = !lobby.drill_drawer_open; break;
                case 2: open_memory_dojo_view(app); break;
                case 3: app.set_scene(AppScene::CustomBuilder); break;
                default: break;
            }
        };
        if (narrow) {
            // In a single column the expanded options belong directly under their
            // trigger; opening them should not send the reader past two unrelated cards.
            for (std::size_t i = 0; i < cards.size(); ++i) {
                if (i > 0) y += grid.gap_y;
                ImGui::SetCursorPos(ImVec2(gx, y));
                if (draw_card(cards[i], grid.metrics[i], grid.card_w, grid.rows[i])) open_card(static_cast<int>(i));
                y += grid.rows[i];
                if (i == 1 && lobby.drill_drawer_open) y = draw_drill_picker(app, name, drills, gx, y + grid.gap_y, gw, s);
            }
        } else {
            open_card(grid.draw(cards, gx, y));
            y += grid.height;
            if (lobby.drill_drawer_open) y = draw_drill_picker(app, name, drills, gx, y + 16.0f, gw, s);
        }
        draw_footer(app, name, w, y, avail.y, margin, narrow, s);
    }
    ImGui::EndChild();
}

} // namespace mt::ui
