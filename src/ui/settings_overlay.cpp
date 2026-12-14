#include "ui/settings_overlay.hpp"
#include "ui/file_dialog.hpp"
#include "ui/layout_context.hpp"
#include "ui/settings_internal.hpp"
#include "ui/theme.hpp"
#include "ui/ui_state.hpp"
#include "ui/ui_widgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace mt::ui {

namespace settings_detail {

using widgets::action_height;
using widgets::font_or_default;

ImU32 color(ImVec4 c) { return ImGui::ColorConvertFloat4ToU32(c); }

void text(const char* value, ImFont* f, ImVec4 ink) {
    ImGui::PushFont(font_or_default(f));
    ImGui::TextColored(ink, "%s", value);
    ImGui::PopFont();
}

void heading(const char* label) { text(label, fonts().bold, palette().ink_primary); }
void field_label(const char* label) { text(label, fonts().small, palette().ink_secondary); }

// ImGui text widgets wrap natively, but framed widget labels do not. Use the same
// font's line breaks (UTF-8 boundaries), then keep the widget ID independent of wrapping.
std::string widget_label(const char* label, float room, const char* stable_id) {
    const std::string_view raw(label);
    const auto separator = raw.find("##");
    const auto shown = raw.substr(0, separator);
    const char* p = shown.data();
    const char* const end = p + shown.size();
    ImFont* font = ImGui::GetFont();
    const float scale = ImGui::GetFontSize() / font->FontSize;
    std::string wrapped;
    while (p < end) {
        const char* stop = font->CalcWordWrapPositionA(scale, p, end, std::max(1.0f, room));
        while (stop < end && (static_cast<unsigned char>(*stop) & 0xC0u) == 0x80u) ++stop;
        wrapped.append(p, stop);
        p = stop;
        while (p < end && (*p == ' ' || *p == '\t')) ++p;
        if (p < end) wrapped += '\n';
    }
    if (stable_id) wrapped += std::string("###") + stable_id;
    else if (separator != std::string_view::npos) wrapped += raw.substr(separator);
    else if (wrapped != shown) wrapped += "###" + std::string(shown);
    return wrapped;
}

float natural_button_width(const char* label) {
    return std::max(LayoutContext::current().min_tap_target(), ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * ImGui::GetStyle().FramePadding.x);
}

bool action(const char* label, float max_width, float preferred_h, bool fill) {
    const auto& style = ImGui::GetStyle();
    const float w = std::max(1.0f, fill ? max_width : std::min(max_width, natural_button_width(label)));
    const auto wrapped = widget_label(label, w - 2.0f * style.FramePadding.x);
    const float h = std::max(action_height(preferred_h), ImGui::CalcTextSize(wrapped.c_str(), nullptr, true).y + 2.0f * style.FramePadding.y);
    const bool clicked = accepted_tap(ImGui::Button(wrapped.c_str(), ImVec2(w, h)));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return clicked;
}

void checkbox(const char* label, const char* id, bool& value, float width) {
    bool next = value;
    const auto wrapped = widget_label(label, width - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x, id);
    if (accepted_tap(ImGui::Checkbox(wrapped.c_str(), &next))) value = next;
}

} // namespace settings_detail

namespace {

using settings_detail::action;
using settings_detail::color;
using settings_detail::field_label;
using settings_detail::natural_button_width;
using settings_detail::text;
using widgets::action_height;
using widgets::font_or_default;

void sync_buffers_from_config(SettingsUiState& st, const AppConfig& cfg) {
    std::snprintf(st.live_kb_buf, sizeof(st.live_kb_buf), "%s", AppConfig::path_to_utf8(cfg.knowledge.personal_live_dir).c_str());
    std::snprintf(st.custom_puzzles_buf, sizeof(st.custom_puzzles_buf), "%s", AppConfig::path_to_utf8(cfg.puzzles.custom_dir).c_str());
    std::snprintf(st.ai_url_buf, sizeof(st.ai_url_buf), "%s", cfg.ai.base_url.c_str());
    std::snprintf(st.ai_key_buf, sizeof(st.ai_key_buf), "%s", cfg.ai.api_key.c_str());
    std::snprintf(st.ai_model_buf, sizeof(st.ai_model_buf), "%s", cfg.ai.model.c_str());
    std::snprintf(st.sync_url_buf, sizeof(st.sync_url_buf), "%s", cfg.sync.server_url.c_str());
    std::snprintf(st.sync_token_buf, sizeof(st.sync_token_buf), "%s", cfg.sync.auth_token.c_str());
    std::snprintf(st.stealth_title_buf, sizeof(st.stealth_title_buf), "%s", cfg.stealth.window_title.c_str());
}

void save_settings(AppController& app, const SettingsUiState& st) {
    if (supports_external_folders()) {
        app.config().knowledge.personal_live_dir = AppConfig::utf8_to_path(st.live_kb_buf);
        app.config().puzzles.custom_dir = AppConfig::utf8_to_path(st.custom_puzzles_buf);
    }
    app.config().ai.base_url = st.ai_url_buf;
    app.config().ai.api_key = st.ai_key_buf;
    app.config().ai.model = st.ai_model_buf;
    app.config().sync.server_url = st.sync_url_buf;
    app.config().sync.auth_token = st.sync_token_buf;
    app.config().stealth.window_title = (st.stealth_title_buf[0] != '\0') ? st.stealth_title_buf : "mahjong-tactics";
    app.save_config();
    app.reload_knowledge_base();
    app.reload_puzzle_bank();
    ui_state_for(app).overlays.settings_open = false;
}

float wrap_height(ImFont* f, const char* value, float width) {
    return f->CalcTextSizeA(f->FontSize, FLT_MAX, std::max(1.0f, width), value).y;
}

void begin_overlay(const char* id) {
    const auto& ctx = LayoutContext::current();
    ImGui::SetNextWindowPos(ctx.safe_origin());
    ImGui::SetNextWindowSize(ctx.safe_size());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette().overlay_scrim);
    ImGui::Begin(id, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void begin_shell(const char* id, ImVec2 size) {
    const auto avail = ImGui::GetContentRegionAvail();
    ImGui::SetCursorPos(ImVec2(std::max(0.0f, (avail.x - size.x) * 0.5f), std::max(0.0f, (avail.y - size.y) * 0.5f)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette().drawer_bg);
    ImGui::BeginChild(id, size, ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
}

void push_touch_padding() {
    auto pad = ImGui::GetStyle().FramePadding;
    if (LayoutContext::current().pointer == PointerMode::Touch)
        pad.y = std::max(pad.y, (LayoutContext::current().min_tap_target() - ImGui::GetFontSize()) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, pad);
}

// A bounded title/close row stays in place while the body scrolls. If they cannot
// share a line, move the button to a new row rather than drawing it over the title.
struct HeaderMetrics { float title_w, title_y, button_w, button_y, button_h, bottom; };

HeaderMetrics measure_header(const char* title, const char* close_label, float w, float pad) {
    const auto& ctx = LayoutContext::current();
    ImFont* hf = font_or_default(fonts().heading);
    const float inner = std::max(1.0f, w - 2.0f * pad);
    const float bw = std::min(inner, std::max(natural_button_width(close_label), ImGui::CalcTextSize(close_label).x + 32.0f));
    const bool stack = hf->CalcTextSizeA(hf->FontSize, FLT_MAX, 0, title).x + bw + 12.0f > inner;
    const float title_w = stack ? inner : std::max(1.0f, inner - bw - 12.0f);
    const float title_h = wrap_height(hf, title, title_w);
    const float bh = action_height(36.0f);
    const float top = (ctx.compact() ? 10.0f : 18.0f) * ctx.density;
    const float title_y = top + (stack ? 0.0f : std::max(0.0f, (bh - title_h) * 0.5f));
    const float button_y = stack ? top + title_h + 4.0f : top;
    return {title_w, title_y, bw, button_y, bh,
            std::max(title_y + title_h, button_y + bh) + (ctx.compact() ? 8.0f : 12.0f) * ctx.density};
}

bool shell_header(const HeaderMetrics& m, const char* title, const char* close_label, float w, float pad) {
    ImGui::SetCursorPos(ImVec2(pad, m.title_y));
    ImGui::PushTextWrapPos(pad + m.title_w);
    text(title, fonts().heading, palette().ink_primary);
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(ImVec2(w - pad - m.button_w, m.button_y));
    return action(close_label, m.button_w, m.button_h, true);
}

void draw_game_pause_menu(AppController& app) {
    const auto& ctx = LayoutContext::current();
    const auto& pal = palette();
    begin_overlay("##pause_overlay");
    const auto safe = ImGui::GetContentRegionAvail();
    const float s = std::clamp(ui_scale(), 1.0f, 2.2f);
    const float w = std::max(1.0f, std::min(safe.x - 24.0f * ctx.density, 400.0f * s));
    const float pad = std::min(28.0f * ctx.density, w * 0.08f);
    const float bh = action_height(46.0f);
    const float title_h = font_or_default(fonts().heading)->FontSize;
    const float h = std::max(1.0f, std::min(safe.y - 16.0f * ctx.density, title_h + 2.0f * pad + 4.0f * (bh + 12.0f * ctx.density)));
    ImGui::SetCursorPos(ImVec2((safe.x - w) * 0.5f, (safe.y - h) * 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.drawer_bg);
    ImGui::BeginChild("##pause_card", ImVec2(w, h), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    const float bw = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    text("暂停菜单", fonts().heading, pal.ink_primary);
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, pal.accent_primary);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.accent_hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.accent_active);
    ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_ink);
    auto& ov = ui_state_for(app).overlays;
    if (action(ctx.show_shortcuts() ? "继续训练 (ESC)###resume_training" : "继续训练###resume_training", bw, bh, true))
        ov.pause_menu_open = false;
    ImGui::PopStyleColor(4);
    const char* settings = natural_button_width("系统设置（规则 / 外观 / 知识库 / AI）") <= bw
                         ? "系统设置（规则 / 外观 / 知识库 / AI）###pause_settings" : "系统设置###pause_settings";
    if (action(settings, bw, bh, true)) {
        ov.pause_menu_open = false;
        ov.settings_open = true;
    }
    if (action("笔记牌例校验", bw, bh, true)) {
        ov.pause_menu_open = false;
        app.set_scene(AppScene::TableAudit);
    }
    ImGui::PushStyleColor(ImGuiCol_Button, pal.sem_danger_bg);
    ImGui::PushStyleColor(ImGuiCol_Text, pal.sem_danger);
    if (action("返回主大厅", bw, bh, true)) {
        ov.pause_menu_open = false;
        app.set_scene(AppScene::HomeLobby);
    }
    ImGui::PopStyleColor(2);
    ImGui::EndChild();
    ImGui::End();
}

constexpr std::array<const char*, 5> kTabs{"玩法与外观", "知识库与笔记", "AI 深度教练", "记忆与同步", "关于与更新"};
constexpr std::array<const char*, 5> kShortTabs{"外观", "笔记", "教练", "同步", "关于"};

// Return the body rectangle. On compact viewports, top tabs wrap into rows if
// needed so they never overflow horizontally.
void settings_navigation(AppController& app, bool top_tabs, float rail_w, float panel_w, float panel_h,
                         float header_h, ImVec2& body_pos, ImVec2& body_size) {
    const auto& ctx = LayoutContext::current();
    const auto& pal = palette();
    ImGui::PushFont(font_or_default(top_tabs ? fonts().small : fonts().body));
    constexpr std::size_t kTabCount = kTabs.size();
    const float gap = (top_tabs ? 4.0f : 10.0f) * ctx.density;
    const float pad = (top_tabs ? 8.0f : 14.0f) * ctx.density;
    const float h = action_height(46.0f * ctx.density);
    std::array<float, kTabCount> widths{};
    auto measure_tabs = [&](const auto& labels) {
        float total = 2.0f * pad + static_cast<float>(kTabCount - 1) * gap;
        for (std::size_t i = 0; i < kTabCount; ++i) {
            widths[i] = std::ceil(natural_button_width(labels[i]));
            total += widths[i];
        }
        return total;
    };
    const bool use_short = top_tabs && measure_tabs(kTabs) > panel_w;
    const auto& labels = use_short ? kShortTabs : kTabs;
    float total = measure_tabs(labels);
    bool pushed_tight_pad = false;
    if (use_short && total > panel_w) {
        const float tight_x = std::min(ImGui::GetStyle().FramePadding.x, 6.0f * ctx.density);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(tight_x, ImGui::GetStyle().FramePadding.y));
        pushed_tight_pad = true;
        total = measure_tabs(labels);
    }

    const bool wrapped_rows = top_tabs && total > panel_w;
    std::array<ImVec2, kTabCount> tab_pos{};
    std::array<float, kTabCount> tab_widths{};
    int rows = 1;
    if (top_tabs) {
        const float max_tab_w = std::max(1.0f, panel_w - 2.0f * pad);
        const float extra = !wrapped_rows ? std::floor((panel_w - total) / static_cast<float>(kTabCount)) : 0.0f;
        float x = pad;
        float y = pad;
        for (std::size_t i = 0; i < kTabCount; ++i) {
            const float bw = std::min(max_tab_w, widths[i] + extra);
            if (wrapped_rows && x > pad && x + bw > panel_w - pad) {
                ++rows;
                x = pad;
                y += h + gap;
            }
            tab_pos[i] = ImVec2(x, y);
            tab_widths[i] = bw;
            x += bw + gap;
        }
    }

    const float available_h = std::max(1.0f, panel_h - header_h);
    const float nav_h = top_tabs
                            ? std::min(available_h, static_cast<float>(rows) * h + static_cast<float>(rows - 1) * gap + 2.0f * pad)
                            : available_h;
    const float nav_w = top_tabs ? panel_w : rail_w;
    ImGui::SetCursorPos(ImVec2(0.0f, header_h));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.rail_bg);
    ImGui::BeginChild(top_tabs ? "##settings_tabs" : "##settings_rail", ImVec2(nav_w, nav_h), ImGuiChildFlags_None,
                      ImGuiWindowFlags_None);
    ImGui::PopStyleColor();
    auto& ov = ui_state_for(app).overlays;
    const float available_w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    for (int i = 0; i < static_cast<int>(kTabCount); ++i) {
        const auto idx = static_cast<std::size_t>(i);
        ImGui::SetCursorPos(top_tabs ? tab_pos[idx] : ImVec2(pad, pad + static_cast<float>(i) * (h + gap)));
        const bool active = ov.settings_tab == i;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? pal.card_hover : ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.card_bg);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? pal.accent_primary : pal.ink_secondary);
        const auto id = std::string(labels[idx]) + "###settings_tab_" + std::to_string(i);
        const float bw = top_tabs ? tab_widths[idx] : std::max(1.0f, available_w - 2.0f * pad);
        if (action(id.c_str(), bw, h, true)) ov.settings_tab = i;
        ImGui::PopStyleColor(3);
    }
    ImGui::EndChild();
    if (pushed_tight_pad) ImGui::PopStyleVar();
    ImGui::PopFont();
    body_pos = ImVec2(top_tabs ? 0.0f : rail_w, top_tabs ? header_h + nav_h : header_h);
    body_size = ImVec2(std::max(1.0f, panel_w - body_pos.x), std::max(1.0f, panel_h - body_pos.y));
}

void draw_game_settings_overlay(AppController& app) {
    auto& ui = ui_state_for(app);
    auto& st = ui.settings;
    const auto& ov = ui.overlays;
    const auto& ctx = LayoutContext::current();
    begin_overlay("##settings_overlay");
    const bool appearing = ImGui::IsWindowAppearing();
    if (appearing) {
        sync_buffers_from_config(st, app.config());
        st.ai_test_status.clear();
    }
    const auto safe = ImGui::GetContentRegionAvail();
    const float d = ctx.density;
    const float rail_w = std::max(210.0f * d, ImGui::CalcTextSize(kTabs[1]).x + 76.0f * d);
    const float desktop_w = std::max(1.0f, std::min(safe.x - 32.0f * d, std::clamp(safe.x * 0.78f, 820.0f * d, 1100.0f * d)));
    const bool top_tabs = ctx.compact() || safe.x < 720.0f * d || desktop_w - rail_w < 480.0f * ui_scale();
    const float w = top_tabs ? safe.x : desktop_w;
    const float h = top_tabs ? safe.y : std::max(1.0f, std::min(safe.y - 32.0f * d, std::clamp(safe.y * 0.82f, 560.0f * d, 760.0f * d)));
    begin_shell("##settings_shell", ImVec2(w, h));
    const float pad = std::min((top_tabs ? 16.0f : 28.0f) * d, w * 0.08f);
    const auto header = measure_header("系统设置", "保存并关闭", w, pad);
    if (shell_header(header, "系统设置", "保存并关闭", w, pad)) save_settings(app, st);
    const int previous_tab = ov.settings_tab;
    ImVec2 body_pos, body_size;
    settings_navigation(app, top_tabs, rail_w, w, h, header.bottom, body_pos, body_size);
    ImGui::SetCursorPos(body_pos);
    if (appearing || previous_tab != ov.settings_tab) ImGui::SetNextWindowScroll(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, top_tabs ? 14.0f * d : 24.0f * d));
    ImGui::BeginChild("##settings_content", body_size, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float form_w = std::max(1.0f, std::floor(ImGui::GetContentRegionAvail().x));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(1.0f, form_w - 2.0f));
    push_touch_padding();
    switch (ov.settings_tab) {
        case 0: settings_detail::appearance_tab(app, form_w); break;
        case 1: settings_detail::knowledge_tab(app, st, form_w); break;
        case 2: settings_detail::ai_tab(app, st, form_w); break;
        case 3: settings_detail::sync_tab(app, st, form_w); break;
        case 4: settings_detail::about_update_tab(app, form_w); break;
        default: break;
    }
    if (!app.last_toast().empty()) {
        ImGui::Dummy(ImVec2(0, 14));
        text(app.last_toast().c_str(), fonts().small, palette().accent_primary);
    }
    ImGui::PopStyleVar();
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::End();
}

struct RuleCard {
    const char* badge;
    ImVec4 badge_color;
    bool active, beside;
    float pad, inner, badge_w, badge_h, title_w, badge_y, tag_y, desc_y, height;
};

RuleCard measure_rule(const RulesetCatalogItem& item, const std::string& selected_id, float w) {
    const auto& pal = palette();
    const auto& ctx = LayoutContext::current();
    ImFont* bf = font_or_default(fonts().bold);
    ImFont* sf = font_or_default(fonts().small);
    RuleCard m{};
    m.active = item.implemented && item.id == selected_id;
    m.badge = m.active ? "当前使用" : (item.implemented ? "可切换" : "即将支持");
    m.badge_color = m.active ? pal.sem_optimal : (item.implemented ? pal.accent_primary : pal.ink_secondary);
    m.pad = std::min(16.0f * ctx.density, w * 0.08f);
    m.inner = std::max(1.0f, w - 2.0f * m.pad);
    const float fs = sf->FontSize * 0.88f;
    const auto badge_sz = sf->CalcTextSizeA(fs, FLT_MAX, std::max(1.0f, m.inner - 14.0f), m.badge);
    m.badge_w = std::min(m.inner, std::ceil(badge_sz.x) + 14.0f);
    m.badge_h = badge_sz.y + 6.0f;
    m.beside = bf->CalcTextSizeA(bf->FontSize, FLT_MAX, 0, item.display_name.c_str()).x + m.badge_w + 8.0f <= m.inner;
    m.title_w = m.beside ? m.inner - m.badge_w - 8.0f : m.inner;
    const float title_h = wrap_height(bf, item.display_name.c_str(), m.title_w);
    m.badge_y = m.beside ? m.pad : m.pad + title_h + 5.0f;
    m.tag_y = std::max(m.pad + title_h, m.badge_y + m.badge_h) + 6.0f;
    m.desc_y = m.tag_y;
    if (!item.tag_summary.empty()) m.desc_y += wrap_height(sf, item.tag_summary.c_str(), m.inner) + 6.0f;
    m.height = std::max({134.0f * ctx.density, ctx.min_tap_target(), m.desc_y + wrap_height(sf, item.description.c_str(), m.inner) + m.pad});
    return m;
}

struct RuleGrid {
    int columns;
    float gap, sw, height = 0.0f;
    std::vector<RuleCard> cards;
    std::vector<float> rows;
    RuleGrid(const std::vector<RulesetCatalogItem>& catalog, const std::string& selected, float width, int cols)
        : columns(cols), gap(16.0f * LayoutContext::current().density), sw(std::max(1.0f, (width - (cols - 1) * gap) / cols)) {
        for (std::size_t i = 0; i < catalog.size(); ++i) {
            cards.push_back(measure_rule(catalog[i], selected, sw));
            if (i % cols == 0) rows.push_back(0.0f);
            rows.back() = std::max(rows.back(), cards.back().height);
        }
        for (const float h : rows) height += h;
        if (!rows.empty()) height += (static_cast<float>(rows.size()) - 1.0f) * gap;
    }
};

bool draw_rule(const RulesetCatalogItem& item, const RuleCard& m, float w, float h) {
    const auto& pal = palette();
    ImFont* bf = font_or_default(fonts().bold);
    ImFont* sf = font_or_default(fonts().small);
    const auto id = "##rs_card_" + item.id;
    const auto p = ImGui::GetCursorScreenPos();
    const bool clicked = accepted_tap(ImGui::InvisibleButton(id.c_str(), ImVec2(w, h), ImGuiButtonFlags_EnableNav));
    const bool hov = ImGui::IsItemHovered() || (ImGui::GetIO().NavVisible && ImGui::IsItemFocused());
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 end(p.x + w, p.y + h);
    dl->AddRectFilled(p, end, color(m.active ? pal.card_active : (hov ? pal.card_hover : (item.implemented ? pal.card_bg : pal.rail_bg))), 12.0f);
    dl->AddRect(p, end, color(m.active || hov ? pal.accent_primary : pal.hairline), 12.0f, 0, m.active ? 2.0f : 1.0f);
    const ImVec4 title_ink = item.implemented ? pal.ink_primary : pal.ink_secondary;
    dl->AddText(bf, bf->FontSize, ImVec2(p.x + m.pad, p.y + m.pad), color(title_ink), item.display_name.c_str(), nullptr, m.title_w);
    const ImVec2 bp(p.x + (m.beside ? w - m.pad - m.badge_w : m.pad), p.y + m.badge_y);
    ImVec4 tint = m.badge_color;
    tint.w = 0.18f;
    dl->AddRectFilled(bp, ImVec2(bp.x + m.badge_w, bp.y + m.badge_h), color(tint), m.badge_h * 0.5f);
    dl->AddText(sf, sf->FontSize * 0.88f, ImVec2(bp.x + 7.0f, bp.y + 3.0f), color(m.badge_color), m.badge, nullptr,
                std::max(1.0f, m.badge_w - 14.0f));
    if (!item.tag_summary.empty()) {
        dl->AddText(sf, sf->FontSize, ImVec2(p.x + m.pad, p.y + m.tag_y), color(item.implemented ? pal.accent_primary : pal.ink_secondary),
                    item.tag_summary.c_str(), nullptr, m.inner);
    }
    dl->AddText(sf, sf->FontSize, ImVec2(p.x + m.pad, p.y + m.desc_y), color(pal.ink_secondary), item.description.c_str(), nullptr, m.inner);
    return clicked;
}

constexpr const char* kRuleFooter = "提示：各规则共享通用牌效与听牌计算；新增规则后会在此显示。";

void draw_ruleset_picker_overlay(AppController& app) {
    auto& ui = ui_state_for(app);
    auto& st = ui.settings;
    auto& ov = ui.overlays;
    const auto& ctx = LayoutContext::current();
    begin_overlay("##ruleset_picker_overlay");
    const bool appearing = ImGui::IsWindowAppearing();
    if (appearing) st.ruleset_picker_notice.clear();
    const auto safe = ImGui::GetContentRegionAvail();
    const float d = ctx.density;
    const bool full = ctx.compact() || safe.x < 720.0f * d;
    const float w = full ? safe.x : std::max(1.0f, std::min(safe.x - 40.0f * d, std::clamp(760.0f * ui_scale(), 660.0f * d, 920.0f * d)));
    const float pad = std::min((full ? 16.0f : 28.0f) * d, w * 0.08f);
    const auto catalog = RulesetRegistry::instance().catalog();
    const float inner = std::max(1.0f, w - 2.0f * pad);
    const int cols = ctx.viewport == ViewportClass::CompactPortrait || w < 720.0f * d || inner < 500.0f * ui_scale() ? 1 : 2;
    const auto header = measure_header("选择麻种与规则", "关闭", w, pad);
    const char* sub = st.ruleset_picker_notice.empty() ? "切换规则后自动同步对应牌理引擎、专项训练与知识库分仓" : st.ruleset_picker_notice.c_str();
    ImFont* sf = font_or_default(fonts().small);
    const float body_top = header.bottom + wrap_height(sf, sub, inner) + 10.0f * d;
    float h = safe.y;
    if (!full) {
        const RuleGrid natural(catalog, app.config().ruleset_id, inner, cols);
        h = std::max(1.0f, std::min(safe.y - 48.0f * d, body_top + natural.height + wrap_height(sf, kRuleFooter, inner) + 56.0f * d));
    }
    begin_shell("##ruleset_picker_shell", ImVec2(w, h));
    if (shell_header(header, "选择麻种与规则", "关闭", w, pad)) ov.ruleset_picker_open = false;
    ImGui::SetCursorPos(ImVec2(pad, header.bottom));
    ImGui::PushTextWrapPos(pad + inner);
    text(sub, sf, st.ruleset_picker_notice.empty() ? palette().ink_secondary : palette().accent_primary);
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(ImVec2(0, body_top));
    if (appearing) ImGui::SetNextWindowScroll(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, 16.0f * d));
    ImGui::BeginChild("##ruleset_options", ImVec2(w, std::max(1.0f, h - body_top)), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float content_w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const RuleGrid grid(catalog, app.config().ruleset_id, content_w, cols);
    const float x = ImGui::GetCursorPosX();
    float y = ImGui::GetCursorPosY();
    for (std::size_t i = 0; i < catalog.size(); ++i) {
        const auto& item = catalog[i];
        const int col = static_cast<int>(i % cols);
        const float rh = grid.rows[i / cols];
        ImGui::SetCursorPos(ImVec2(x + col * (grid.sw + grid.gap), y));
        if (draw_rule(item, grid.cards[i], grid.sw, rh)) {
            if (item.implemented) {
                app.switch_ruleset(item.id);
                ov.ruleset_picker_open = false;
            } else st.ruleset_picker_notice = "「" + item.short_name + "」即将支持，暂时不能切换。";
        }
        if (col == cols - 1 || i + 1 == catalog.size()) y += rh + grid.gap;
    }
    ImGui::SetCursorPos(ImVec2(x, y));
    ImGui::PushTextWrapPos(0.0f);
    field_label(kRuleFooter);
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
    ImGui::EndChild();
    // Dismiss on an actual press-and-release in the scrim, not when a scroll
    // gesture starts inside a card and ends outside the shell.
    if (accepted_tap(ImGui::IsMouseReleased(ImGuiMouseButton_Left)) && !appearing) {
        const auto& io = ImGui::GetIO();
        const auto p0 = ImGui::GetItemRectMin(), p1 = ImGui::GetItemRectMax();
        const auto outside = [&](ImVec2 p) { return p.x < p0.x || p.y < p0.y || p.x >= p1.x || p.y >= p1.y; };
        if (outside(io.MouseClickedPos[0]) && outside(io.MousePos)) ov.ruleset_picker_open = false;
    }
    ImGui::End();
}
} // namespace

void render_pause_and_settings_overlays(AppController& app) {
    auto& ov = ui_state_for(app).overlays;
    sync_overlay_scene(ov, app.scene());
    if (ov.settings_open) draw_game_settings_overlay(app);
    else if (ov.ruleset_picker_open) draw_ruleset_picker_overlay(app);
    else if (ov.pause_menu_open) draw_game_pause_menu(app);
}

} // namespace mt::ui
