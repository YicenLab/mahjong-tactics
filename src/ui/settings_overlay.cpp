#include "ui/settings_overlay.hpp"
#include "ui/file_dialog.hpp"
#include "ui/layout_context.hpp"
#include "ui/theme.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace mt::ui {
namespace {
char g_live_kb_buf[512] = "";
char g_custom_puzzles_buf[512] = "";
char g_ai_url_buf[256] = "";
char g_ai_key_buf[256] = "";
char g_ai_model_buf[128] = "";
char g_sync_url_buf[256] = "";
char g_sync_token_buf[256] = "";
char g_backup_path_buf[512] = "userdata/memory_backup.json";
char g_stealth_title_buf[128] = "mahjong-tactics";
std::string g_ai_test_status;
bool g_ai_test_ok = false;
std::string g_ruleset_picker_notice;

void sync_buffers_from_config(const AppConfig& cfg) {
    std::snprintf(g_live_kb_buf, sizeof(g_live_kb_buf), "%s", AppConfig::path_to_utf8(cfg.knowledge.personal_live_dir).c_str());
    std::snprintf(g_custom_puzzles_buf, sizeof(g_custom_puzzles_buf), "%s", AppConfig::path_to_utf8(cfg.puzzles.custom_dir).c_str());
    std::snprintf(g_ai_url_buf, sizeof(g_ai_url_buf), "%s", cfg.ai.base_url.c_str());
    std::snprintf(g_ai_key_buf, sizeof(g_ai_key_buf), "%s", cfg.ai.api_key.c_str());
    std::snprintf(g_ai_model_buf, sizeof(g_ai_model_buf), "%s", cfg.ai.model.c_str());
    std::snprintf(g_sync_url_buf, sizeof(g_sync_url_buf), "%s", cfg.sync.server_url.c_str());
    std::snprintf(g_sync_token_buf, sizeof(g_sync_token_buf), "%s", cfg.sync.auth_token.c_str());
    std::snprintf(g_stealth_title_buf, sizeof(g_stealth_title_buf), "%s", cfg.stealth.window_title.c_str());
}

void save_settings(AppController& app) {
    if (supports_external_folders()) {
        app.config().knowledge.personal_live_dir = AppConfig::utf8_to_path(g_live_kb_buf);
        app.config().puzzles.custom_dir = AppConfig::utf8_to_path(g_custom_puzzles_buf);
    }
    app.config().ai.base_url = g_ai_url_buf;
    app.config().ai.api_key = g_ai_key_buf;
    app.config().ai.model = g_ai_model_buf;
    app.config().sync.server_url = g_sync_url_buf;
    app.config().sync.auth_token = g_sync_token_buf;
    app.config().stealth.window_title = (g_stealth_title_buf[0] != '\0') ? g_stealth_title_buf : "mahjong-tactics";
    app.save_config();
    app.reload_knowledge_base();
    app.reload_puzzle_bank();
    app.settings_open = false;
}

ImFont* font_or_default(ImFont* f) { return f ? f : ImGui::GetFont(); }
ImU32 color(ImVec4 c) { return ImGui::ColorConvertFloat4ToU32(c); }
float wrap_height(ImFont* f, const char* text, float width) {
    return f->CalcTextSizeA(f->FontSize, FLT_MAX, std::max(1.0f, width), text).y;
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

void text(const char* value, ImFont* f, ImVec4 ink) {
    ImGui::PushFont(font_or_default(f));
    ImGui::TextColored(ink, "%s", value);
    ImGui::PopFont();
}
void heading(const char* label) { text(label, fonts().bold, palette().ink_primary); }
void field_label(const char* label) { text(label, fonts().small, palette().ink_secondary); }

// ImGui text widgets wrap natively, but framed widget labels do not. Use the same
// font's line breaks (UTF-8 boundaries), then keep the widget ID independent of wrapping.
std::string widget_label(const char* label, float room, const char* stable_id = nullptr) {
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
float action_height(float preferred = 0.0f) {
    return std::max({preferred, ImGui::GetFrameHeight(), LayoutContext::current().min_tap_target()});
}
bool action(const char* label, float max_width, float preferred_h = 0.0f, bool fill = false) {
    const auto& style = ImGui::GetStyle();
    const float w = std::max(1.0f, fill ? max_width : std::min(max_width, natural_button_width(label)));
    const auto wrapped = widget_label(label, w - 2.0f * style.FramePadding.x);
    const float h = std::max(action_height(preferred_h), ImGui::CalcTextSize(wrapped.c_str(), nullptr, true).y + 2.0f * style.FramePadding.y);
    const bool clicked = accepted_tap(ImGui::Button(wrapped.c_str(), ImVec2(w, h)));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return clicked;
}

// Stay on the previous line only when the next widget (including its padding) fits.
void same_line_if_fits(float width, float gap) {
    if (ImGui::GetItemRectMax().x + gap + width <= ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
        ImGui::SameLine(0.0f, gap);
}

void push_touch_padding() {
    auto pad = ImGui::GetStyle().FramePadding;
    if (LayoutContext::current().pointer == PointerMode::Touch)
        pad.y = std::max(pad.y, (LayoutContext::current().min_tap_target() - ImGui::GetFontSize()) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, pad);
}
void checkbox(const char* label, const char* id, bool& value, float width) {
    bool next = value;
    const auto wrapped = widget_label(label, width - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x, id);
    if (accepted_tap(ImGui::Checkbox(wrapped.c_str(), &next))) value = next;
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
    if (action(ctx.show_shortcuts() ? "继续训练 (ESC)###resume_training" : "继续训练###resume_training", bw, bh, true))
        app.pause_menu_open = false;
    ImGui::PopStyleColor(4);
    const char* settings = natural_button_width("系统设置（规则 / 外观 / 知识库 / AI）") <= bw
                         ? "系统设置（规则 / 外观 / 知识库 / AI）###pause_settings" : "系统设置###pause_settings";
    if (action(settings, bw, bh, true)) {
        app.pause_menu_open = false;
        app.settings_open = true;
    }
    if (action("笔记牌例校验", bw, bh, true)) {
        app.pause_menu_open = false;
        app.set_scene(AppScene::TableAudit);
    }
    ImGui::PushStyleColor(ImGuiCol_Button, pal.sem_danger_bg);
    ImGui::PushStyleColor(ImGuiCol_Text, pal.sem_danger);
    if (action("返回主大厅", bw, bh, true)) {
        app.pause_menu_open = false;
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
    const float available_w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    for (int i = 0; i < static_cast<int>(kTabCount); ++i) {
        const auto idx = static_cast<std::size_t>(i);
        ImGui::SetCursorPos(top_tabs ? tab_pos[idx] : ImVec2(pad, pad + static_cast<float>(i) * (h + gap)));
        const bool active = app.settings_tab == i;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? pal.card_hover : ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.card_bg);
        ImGui::PushStyleColor(ImGuiCol_Text, active ? pal.accent_primary : pal.ink_secondary);
        const auto id = std::string(labels[idx]) + "###settings_tab_" + std::to_string(i);
        const float bw = top_tabs ? tab_widths[idx] : std::max(1.0f, available_w - 2.0f * pad);
        if (action(id.c_str(), bw, h, true)) app.settings_tab = i;
        ImGui::PopStyleColor(3);
    }
    ImGui::EndChild();
    if (pushed_tight_pad) ImGui::PopStyleVar();
    ImGui::PopFont();
    body_pos = ImVec2(top_tabs ? 0.0f : rail_w, top_tabs ? header_h + nav_h : header_h);
    body_size = ImVec2(std::max(1.0f, panel_w - body_pos.x), std::max(1.0f, panel_h - body_pos.y));
}

void theme_grid(AppController& app, float w) {
    const auto& pal = palette();
    const auto& ctx = LayoutContext::current();
    ImFont* bf = font_or_default(fonts().bold);
    ImFont* sf = font_or_default(fonts().small);
    const auto& themes = list_themes();
    const float d = ctx.density;
    const float gap = 16.0f * d;
    const int cols = ctx.safe_size().x < 720.0f * d || w < 510.0f * ui_scale() ? 1 : 2;
    const float sw = std::max(1.0f, (w - (cols - 1) * gap) / cols);
    const float tx = std::min(64.0f * d, sw * 0.22f);
    const float wrap = std::max(1.0f, sw - tx - 12.0f * d);
    const float sub_size = sf->FontSize * (cols == 1 ? 1.0f : 0.90f);
    for (std::size_t i = 0; i < themes.size(); ) {
        const auto n = std::min<std::size_t>(cols, themes.size() - i);
        float sh = std::max(64.0f * d, ctx.min_tap_target());
        for (std::size_t c = 0; c < n; ++c) {
            const auto& t = themes[i + c];
            sh = std::max(sh, 24.0f * d + wrap_height(bf, t.name.c_str(), wrap) +
                              sf->CalcTextSizeA(sub_size, FLT_MAX, wrap, t.subtitle.c_str()).y);
        }
        for (std::size_t c = 0; c < n; ++c) {
            if (c) ImGui::SameLine(0.0f, gap);
            const auto& t = themes[i + c];
            const std::string id = "##theme_pick_" + t.id;
            const auto p = ImGui::GetCursorScreenPos();
            if (accepted_tap(ImGui::InvisibleButton(id.c_str(), ImVec2(sw, sh), ImGuiButtonFlags_EnableNav))) {
                apply_stealth_config(app.config().stealth);
                set_theme(t.id);
                app.config().theme_id = t.id;
                app.save_config();
            }
            const bool selected = t.id == current_theme_id();
            const bool hov = ImGui::IsItemHovered() || (ImGui::GetIO().NavVisible && ImGui::IsItemFocused());
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 end(p.x + sw, p.y + sh);
            dl->AddRectFilled(p, end, color(selected ? pal.card_active : (hov ? pal.card_hover : pal.card_bg)), 10.0f);
            if (selected || hov) dl->AddRect(p, end, color(pal.accent_primary), 10.0f, 0, selected ? 2.0f : 1.0f);
            const float unit = tx / 64.0f;
            const float sx = p.x + 18.0f * unit, sy = p.y + sh * 0.5f;
            dl->AddCircleFilled(ImVec2(sx, sy), 9.0f * unit, color(t.palette.felt_bg), 18);
            dl->AddCircle(ImVec2(sx, sy), 9.0f * unit, color(pal.hairline), 18);
            dl->AddCircleFilled(ImVec2(sx + 16.0f * unit, sy), 7.5f * unit, color(t.palette.drawer_bg), 16);
            dl->AddCircle(ImVec2(sx + 16.0f * unit, sy), 7.5f * unit, color(pal.hairline), 16);
            dl->AddCircleFilled(ImVec2(sx + 30.0f * unit, sy), 6.5f * unit, color(t.palette.accent_primary), 16);
            dl->AddText(bf, bf->FontSize, ImVec2(p.x + tx, p.y + 10.0f * d), color(selected ? pal.accent_primary : pal.ink_primary),
                        t.name.c_str(), nullptr, wrap);
            dl->AddText(sf, sub_size, ImVec2(p.x + tx, p.y + 14.0f * d + wrap_height(bf, t.name.c_str(), wrap)),
                        color(pal.ink_secondary), t.subtitle.c_str(), nullptr, wrap);
        }
        i += n;
    }
}

void appearance_tab(AppController& app, float w) {
    heading("规则集切换");
    ImGui::Spacing();
    const auto catalog = RulesetRegistry::instance().catalog();
    const auto rules = app.active_ruleset();
    std::string current = rules ? rules->display_name() : "四川麻将";
    const float combo_w = std::min(340.0f * LayoutContext::current().density, w);
    if (rules && ImGui::CalcTextSize(current.c_str()).x + ImGui::GetFrameHeight() + 2.0f * ImGui::GetStyle().FramePadding.x > combo_w)
        current = rules->short_name();
    ImGui::SetNextItemWidth(combo_w);
    ImGui::SetNextWindowSizeConstraints(ImVec2(combo_w, 0), ImVec2(combo_w, LayoutContext::current().safe_size().y));
    if (ImGui::BeginCombo("##ruleset_combo", current.c_str())) {
        const auto& ctx = LayoutContext::current();
        for (const auto& item : catalog) {
            const auto name = item.display_name + (item.implemented ? "" : "（即将支持）");
            const auto label = widget_label(name.c_str(), ImGui::GetContentRegionAvail().x, item.id.c_str());
            const float h = std::max(ctx.min_tap_target(), ImGui::CalcTextSize(label.c_str(), nullptr, true).y);
            ImGui::BeginDisabled(!item.implemented);
            if (accepted_tap(ImGui::Selectable(label.c_str(), item.id == app.config().ruleset_id,
                                               ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(0, h)))) {
                app.switch_ruleset(item.id);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
        }
        ImGui::EndCombo();
    }
    if (app.active_ruleset()) {
        field_label(app.active_ruleset()->description().c_str());
        field_label("也可以在主大厅左上角切换麻种与规则。");
    }
    ImGui::Dummy(ImVec2(0, 18));
    heading("外观主题色（实时预览切换）");
    ImGui::Spacing();
    theme_grid(app, w);
    if (current_theme_id() == "stealth") {
        const auto& pal = palette();
        const float d = LayoutContext::current().density;
        auto& sc = app.config().stealth;
        ImGui::Dummy(ImVec2(0, 14));
        heading("摸鱼融合设置");
        ImGui::Spacing();

        auto option_button = [&](const char* label, bool selected, float max_w) {
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, selected ? 1.5f : 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, selected ? pal.card_active : pal.card_bg);
            ImGui::PushStyleColor(ImGuiCol_Text, selected ? pal.ink_primary : pal.ink_secondary);
            ImGui::PushStyleColor(ImGuiCol_Border, selected ? pal.felt_border_active : pal.hairline);
            const bool clicked = action(label, max_w);
            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar();
            return clicked;
        };

        field_label("背景深浅自适应");
        constexpr std::array<const char*, 3> tone_labels{"自动跟随系统", "深色背景", "浅色背景"};
        constexpr std::array<StealthToneMode, 3> tone_values{StealthToneMode::Auto, StealthToneMode::Dark, StealthToneMode::Light};
        for (int i = 0; i < 3; ++i) {
            const float bw = std::min(w, natural_button_width(tone_labels[i]));
            if (i > 0) same_line_if_fits(bw, 6.0f);
            if (option_button(tone_labels[i], sc.tone_mode == tone_values[i], w)) {
                sc.tone_mode = tone_values[i];
                apply_stealth_config(sc);
                app.save_config();
            }
        }

        ImGui::Spacing();
        field_label("牌面显示风格");
        constexpr std::array<const char*, 2> tile_labels{"低饱和极简", "纯中文文字"};
        constexpr std::array<StealthTileStyle, 2> tile_values{StealthTileStyle::MinimalGraphic, StealthTileStyle::PlainChinese};
        for (int i = 0; i < 2; ++i) {
            const float bw = std::min(w, natural_button_width(tile_labels[i]));
            if (i > 0) same_line_if_fits(bw, 6.0f);
            if (option_button(tile_labels[i], sc.tile_style == tile_values[i], w)) {
                sc.tile_style = tile_values[i];
                apply_stealth_config(sc);
                app.save_config();
            }
        }

        ImGui::Spacing();
        field_label("工作时透明度");
        int active_pct = std::clamp(static_cast<int>(sc.active_opacity * 100.0f + 0.5f), 35, 100);
        ImGui::SetNextItemWidth(std::min(w, 220.0f * d));
        if (ImGui::SliderInt("##stealth_active_opacity", &active_pct, 35, 100, "%d%%")) {
            sc.active_opacity = static_cast<float>(active_pct) / 100.0f;
            if (sc.unfocused_opacity > sc.active_opacity) sc.unfocused_opacity = sc.active_opacity;
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) app.save_config();

        bool prev_dim = sc.auto_dim_on_unfocus;
        checkbox("失焦自动淡隐", "stealth_auto_dim", sc.auto_dim_on_unfocus, w);
        if (sc.auto_dim_on_unfocus != prev_dim) app.save_config();

        if (sc.auto_dim_on_unfocus) {
            field_label("失焦透明度");
            const int max_unfocused = std::min(95, active_pct);
            int unfocused_pct = std::clamp(static_cast<int>(sc.unfocused_opacity * 100.0f + 0.5f), 0, max_unfocused);
            ImGui::SetNextItemWidth(std::min(w, 220.0f * d));
            if (ImGui::SliderInt("##stealth_unfocused_opacity", &unfocused_pct, 0, max_unfocused, "%d%%")) {
                sc.unfocused_opacity = static_cast<float>(unfocused_pct) / 100.0f;
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) app.save_config();
        }

        ImGui::Spacing();
        field_label("伪装窗口标题");
        ImGui::SetNextItemWidth(std::min(w, 300.0f * d));
        if (ImGui::InputText("##stealth_window_title", g_stealth_title_buf, sizeof(g_stealth_title_buf))) {
            sc.window_title = (g_stealth_title_buf[0] != '\0') ? g_stealth_title_buf : "mahjong-tactics";
        }
        if (ImGui::IsItemDeactivatedAfterEdit()) app.save_config();

        bool prev_bounds = sc.remember_window_bounds;
        checkbox("启动记忆小窗位置与尺寸", "stealth_remember_bounds", sc.remember_window_bounds, w);
        if (sc.remember_window_bounds != prev_bounds) app.save_config();
        if (action("贴靠角落小窗", w)) {
            app.request_compact_stealth_window = true;
        }
        field_label("提示：在摸鱼主题下按 F9 可一键最小化隐身。");
    }
    ImGui::Dummy(ImVec2(0, 14));
    heading("字体与界面缩放（已自动适配系统 DPI）");
    ImGui::Spacing();
    const auto pct_id = ImGui::GetID("##scale_edit_value");
    const int saved = static_cast<int>(app.config().ui_scale * 100.0f + 0.5f);
    int pct = ImGui::GetStateStorage()->GetInt(pct_id, saved);
    ImGui::SetNextItemWidth(std::min(w, 220.0f * LayoutContext::current().density));
    if (ImGui::SliderInt("##ui_scale_slider", &pct, 85, 150, "%d%%")) ImGui::GetStateStorage()->SetInt(pct_id, pct);
    if (ImGui::IsItemDeactivatedAfterEdit()) {
        app.config().ui_scale = static_cast<float>(pct) / 100.0f;
        app.save_config();
    } else if (!ImGui::IsItemActive()) ImGui::GetStateStorage()->SetInt(pct_id, saved);
    constexpr std::array<const char*, 3> labels{"标准 100%", "舒适 115%", "大字 130%"};
    constexpr std::array<int, 3> values{100, 115, 130};
    for (int i = 0; i < 3; ++i) {
        const float bw = std::min(w, natural_button_width(labels[i]));
        same_line_if_fits(bw, 6.0f);
        if (action(labels[i], bw)) {
            ImGui::GetStateStorage()->SetInt(pct_id, values[i]);
            app.config().ui_scale = static_cast<float>(values[i]) / 100.0f;
            app.save_config();
        }
    }
    ImGui::Dummy(ImVec2(0, 14));
    heading("出牌与交互习惯");
    ImGui::Spacing();
    const bool touch = LayoutContext::current().pointer == PointerMode::Touch;
    checkbox(touch ? "触控防误触出牌" : "鼠标防误触出牌", "confirm_discard", touch ? app.config().confirm_before_touch_discard : app.config().confirm_before_discard, w);
    field_label("开启后，先点选手牌，再点一次确认打出。");
}

std::string format_picked_folder_path(const AppController& app, const std::filesystem::path& picked) {
    std::error_code ec;
    auto rel = std::filesystem::relative(picked, app.app_root(), ec);
    const std::string rel_utf8 = !ec ? AppConfig::path_to_utf8(rel) : std::string();
    const bool inside_root = !ec && !rel_utf8.empty() && rel_utf8 != "." && rel_utf8.rfind("..", 0) != 0;
    if (inside_root) {
        const auto u8 = rel.generic_u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
    return AppConfig::path_to_utf8(picked);
}

void choose_notes_folder(AppController& app) {
    const auto dir = app.resolve_path(AppConfig::utf8_to_path(g_live_kb_buf));
    if (auto picked = pick_folder_dialog("选择雀理手札/笔记文件夹（严格只读）", dir)) {
        const std::string stored = format_picked_folder_path(app, *picked);
        std::snprintf(g_live_kb_buf, sizeof(g_live_kb_buf), "%s", stored.c_str());
        app.config().knowledge.personal_live_dir = AppConfig::utf8_to_path(stored);
        app.config().knowledge.enable_personal_live_override = true;
        app.save_config();
        app.reload_knowledge_base();
    }
}

void choose_puzzles_folder(AppController& app) {
    const auto dir = app.resolve_path(AppConfig::utf8_to_path(g_custom_puzzles_buf));
    if (auto picked = pick_folder_dialog("选择私有题库文件夹（严格只读）", dir)) {
        const std::string stored = format_picked_folder_path(app, *picked);
        std::snprintf(g_custom_puzzles_buf, sizeof(g_custom_puzzles_buf), "%s", stored.c_str());
        app.config().puzzles.custom_dir = AppConfig::utf8_to_path(stored);
        app.config().puzzles.enable_custom_dir = true;
        app.save_config();
        app.reload_puzzle_bank();
    }
}

void reference_links(AppController& app, float w) {
    const auto& pal = palette();
    struct Ref { const char* title; const char* note; const char* url; };
    static constexpr Ref refs[] = {
        {"PP's Blog · 四川麻将学习笔记", "看叫借牌、五搭、六级缺门格局与断张精算 EV", "https://pangruitao.com/post/4382"},
        {"sceneun1ty / mahjong-ai", "川麻理论文档与安全评分参考", "https://github.com/sceneun1ty/mahjong-ai"},
        {"huacnlee / mahjong", "血战到底状态机与刮风下雨/查叫规则", "https://github.com/huacnlee/mahjong"},
        {"lmxdawn / mahjong-hupai", "川麻胡牌与番型计算算法参考", "https://github.com/lmxdawn/mahjong-hupai"},
        {"ineanplay / mahjong-guide", "通用判胡核查、换桌桌规清单与血战概览", "https://github.com/ineanplay/mahjong-guide"},
        {"lauyikfung / SichuaMahjongAI", "川麻碰杠与攻守博弈研究", "https://github.com/lauyikfung/SichuaMahjongAI"}
    };
    ImGui::Dummy(ImVec2(0, 14));
    ImGui::Separator();
    ImGui::PushFont(font_or_default(fonts().small));
    const auto state_id = ImGui::GetID("##references_open");
    auto* state = ImGui::GetStateStorage();
    bool open = state->GetBool(state_id);
    if (action(open ? "收起参考文档###references" : "展开参考文档###references", w)) {
        open = !open;
        state->SetBool(state_id, open);
    }
    if (open) {
        field_label("选择文档后在浏览器中打开。");
        for (const auto& item : refs) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.card_hover);
            ImGui::PushStyleColor(ImGuiCol_Text, pal.kb_general);
            if (action(item.title, w)) {
                if (open_url_in_browser(item.url)) app.set_toast(std::string("已在浏览器打开：") + item.title);
                else app.set_toast(std::string("未能打开浏览器：") + item.url);
            }
            if (ImGui::IsItemHovered() && LayoutContext::current().pointer == PointerMode::Mouse) ImGui::SetTooltip("%s", item.url);
            ImGui::PopStyleColor(3);
            same_line_if_fits(ImGui::CalcTextSize(item.note).x, 8.0f);
            ImGui::TextColored(pal.ink_secondary, "%s", item.note);
        }
        ImGui::Spacing();
        field_label("完整参考说明见项目 docs/REFERENCES.md");
    }
    ImGui::PopFont();
}

void knowledge_tab(AppController& app, float w) {
    heading("三层知识库挂载策略");
    ImGui::Spacing();
    constexpr const char* labels[]{"雀理手札优先 + 通用进阶补全（推荐）", "仅使用雀理手札", "仅使用内置通用进阶知识库"};
    for (int i = 0; i < 3; ++i) {
        const auto id = "mount_mode_" + std::to_string(i);
        const auto label = widget_label(labels[i], w - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x, id.c_str());
        if (accepted_tap(ImGui::RadioButton(label.c_str(), i == static_cast<int>(app.config().knowledge.mount_mode))))
            app.config().knowledge.mount_mode = static_cast<KbMountMode>(i);
    }
    ImGui::Dummy(ImVec2(0, 12));
    const bool external = supports_external_folders();
    if (external) {
        checkbox("实时读取外部手札目录", "live_override", app.config().knowledge.enable_personal_live_override, w);
        field_label("目录只读。使用默认目录或找不到外部目录时，回退到内置手札快照。");
        ImGui::Spacing();
        field_label("雀理手札 / 私有笔记目录（默认 userdata/personal_kb）");
        const float bw = std::min(w, std::max(84.0f, natural_button_width("打开")));
        const bool inline_picker = w >= bw + 10.0f + 190.0f * ui_scale();
        ImGui::SetNextItemWidth(inline_picker ? w - bw - 10.0f : w);
        ImGui::InputText("##live_kb_path", g_live_kb_buf, sizeof(g_live_kb_buf));
        if (inline_picker) ImGui::SameLine(0.0f, 10.0f);
        if (action("打开###open_notes_dir", bw, 0.0f, true)) choose_notes_folder(app);

        ImGui::Dummy(ImVec2(0, 12));
        checkbox("启用外部 / 私有题库目录", "custom_puzzles_override", app.config().puzzles.enable_custom_dir, w);
        field_label("目录只读。将 chaidada_puzzles.json 放入 userdata/puzzles 或选择本地文件夹即可覆盖演示题库，自动更新不会覆盖。");
        ImGui::Spacing();
        field_label("私有题库目录（默认 userdata/puzzles）");
        ImGui::SetNextItemWidth(inline_picker ? w - bw - 10.0f : w);
        ImGui::InputText("##custom_puzzles_path", g_custom_puzzles_buf, sizeof(g_custom_puzzles_buf));
        if (inline_picker) ImGui::SameLine(0.0f, 10.0f);
        if (action("打开###open_puzzles_dir", bw, 0.0f, true)) choose_puzzles_folder(app);
    } else {
        heading("内置手札快照");
        field_label("当前环境使用只读内置资料，不需要选择本机笔记目录。远端同步只读包尚未启用。");
    }
    ImGui::Dummy(ImVec2(0, 12));
    const auto& d = app.knowledge_base().diagnostics();
    const char* personal_status = (d.personal_file_count == 0)
                                      ? "未挂载私有笔记（仅使用内置通用知识库）"
                                      : (d.personal_live_active ? "外部目录实时只读覆盖中" : "默认内置快照");
    ImGui::PushFont(font_or_default(fonts().small));
    ImGui::TextColored(palette().kb_personal, "雀理手札层：%s（%d 篇文件 / %d 条索引）",
                       personal_status, d.personal_file_count, d.personal_entry_count);
    ImGui::TextColored(palette().kb_general, "通用进阶层：内置 common + %s（%d 篇文件 / %d 条索引）",
                       app.config().ruleset_id.c_str(), d.general_file_count, d.general_entry_count);
    ImGui::TextColored(palette().ink_secondary, "题库来源：%s（共 %zu 题）",
                       app.puzzle_repo().is_custom_bank_active() ? "私有题库目录" : "内置演示示例",
                       app.puzzle_repo().all_puzzles().size());
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 14));
    if (action("立即重新加载知识库", w, 38.0f)) {
        if (external) {
            app.config().knowledge.personal_live_dir = AppConfig::utf8_to_path(g_live_kb_buf);
            app.config().puzzles.custom_dir = AppConfig::utf8_to_path(g_custom_puzzles_buf);
        }
        app.reload_knowledge_base();
        app.reload_puzzle_bank();
    }
    same_line_if_fits(std::min(w, natural_button_width("打开笔记牌例校验页")), 12.0f);
    if (action("打开笔记牌例校验页", w, 38.0f)) {
        app.settings_open = false;
        app.set_scene(AppScene::TableAudit);
    }
    reference_links(app, w);
}

template <std::size_t N>
void input_field(const char* label, const char* id, char (&value)[N], float w, ImGuiInputTextFlags flags = 0) {
    field_label(label);
    ImGui::SetNextItemWidth(w);
    ImGui::InputText(id, value, N, flags);
}

void ai_tab(AppController& app, float w) {
    heading("OpenAI 兼容接口（DeepSeek / OpenAI / 本地 Ollama）");
    ImGui::Spacing();
    input_field("接口地址（Base URL）", "##ai_base_url", g_ai_url_buf, w);
    ImGui::Spacing();
    input_field("API Key（本地 Ollama 可留空）", "##ai_api_key", g_ai_key_buf, w, ImGuiInputTextFlags_Password);
    ImGui::Spacing();
    input_field("模型名称（Model）", "##ai_model", g_ai_model_buf, std::min(w, 340.0f));
    ImGui::Spacing();
    field_label("采样温度（Temperature）");
    float temp = static_cast<float>(app.config().ai.temperature);
    ImGui::SetNextItemWidth(std::min(w, 280.0f));
    if (ImGui::SliderFloat("##ai_temp", &temp, 0.0f, 1.0f, "%.2f")) app.config().ai.temperature = temp;
    ImGui::Dummy(ImVec2(0, 12));
    if (action("测试接口连通性", w, 38.0f)) {
        AiConfig tmp = app.config().ai;
        tmp.base_url = g_ai_url_buf;
        tmp.api_key = g_ai_key_buf;
        tmp.model = g_ai_model_buf;
        auto [ok, msg] = AiCoach::test_connection(tmp);
        g_ai_test_ok = ok;
        g_ai_test_status = msg;
    }
    if (!g_ai_test_status.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(g_ai_test_ok ? palette().sem_optimal : palette().sem_danger, "%s", g_ai_test_status.c_str());
    }
}

void sync_tab(AppController& app, float w) {
    heading("远端记忆牌组与背诵进度同步（预留接口）");
    ImGui::Spacing();
    checkbox("启用远端同步配置", "sync_enabled", app.config().sync.enabled, w);
    field_label("使用 REST v1 增量同步契约。");
    ImGui::Spacing();
    input_field("同步服务器地址（Server URL）", "##sync_server_url", g_sync_url_buf, w);
    ImGui::Spacing();
    input_field("鉴权令牌（Auth Token）", "##sync_auth_token", g_sync_token_buf, w, ImGuiInputTextFlags_Password);
    const auto st = app.deck_repo().compute_stats();
    ImGui::Spacing();
    ImGui::PushFont(font_or_default(fonts().small));
    ImGui::TextColored(palette().ink_secondary, "本地记忆库状态：共 %d 张卡片 · %d 张待复习 · %d 张已掌握 · %d 条待推送变更",
                       st.total_cards, st.due_cards, st.mastered_cards, st.dirty_items);
    ImGui::PopFont();
    ImGui::Spacing();
    if (action("检查/执行同步", w, 38.0f)) {
        app.config().sync.server_url = g_sync_url_buf;
        app.config().sync.auth_token = g_sync_token_buf;
        app.trigger_sync_now();
    }
    ImGui::Dummy(ImVec2(0, 16));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 12));
    const bool external = supports_external_folders();
    heading(external ? "跨机手动 JSON 备份与迁移" : "应用内备份与恢复");
    ImGui::Spacing();
    std::filesystem::path path;
    if (external) {
        input_field("备份文件路径", "##backup_file_path", g_backup_path_buf, w);
        path = app.resolve_path(AppConfig::utf8_to_path(g_backup_path_buf));
    } else {
        field_label("备份保存在应用数据目录内，不会写入外部目录。");
        path = app.resolve_path(AppConfig::utf8_to_path(app.config().userdata_dir)) / "memory_backup.json";
    }
    ImGui::Spacing();
    if (action("导出 JSON 备份", w, 38.0f)) {
        const bool ok = app.deck_repo().export_backup_json(path);
        app.set_toast(ok ? "记忆牌组与背诵进度已成功导出" : "导出失败，请检查路径权限");
    }
    same_line_if_fits(std::min(w, natural_button_width("导入 JSON 备份")), 12.0f);
    if (action("导入 JSON 备份", w, 38.0f)) {
        const bool ok = app.deck_repo().import_backup_json(path);
        if (ok) app.deck_repo().save();
        app.set_toast(ok ? "备份导入成功" : "导入失败，请确认文件存在且格式正确");
    }
}

void about_update_tab(AppController& app, float w) {
    heading("版本与自动更新");
    ImGui::Spacing();
    const auto upd = app.updater().snapshot();
    {
        std::string info = "当前版本：v" + upd.current_version + " · 更新源：GitHub (" + app.config().update.github_repo + ")";
        field_label(info.c_str());
    }
    ImGui::Spacing();
    const bool prev_auto = app.config().update.auto_check_on_startup;
    checkbox("启动时自动检查更新", "update_auto_check", app.config().update.auto_check_on_startup, w);
    if (app.config().update.auto_check_on_startup != prev_auto) {
        app.save_config();
    }
    field_label("自动更新仅替换程序与内置资料，会保留 userdata/ 中的配置、题库与记忆进度。");
    if (!upd.message.empty()) {
        ImGui::Spacing();
        const auto& pal = palette();
        ImVec4 msg_col = pal.ink_secondary;
        if (upd.status == UpdateStatus::UpdateAvailable) msg_col = pal.accent_primary;
        else if (upd.status == UpdateStatus::UpToDate || upd.status == UpdateStatus::ReadyToRestart) msg_col = pal.sem_optimal;
        else if (upd.status == UpdateStatus::Failed) msg_col = pal.sem_danger;
        text(upd.message.c_str(), fonts().small, msg_col);
    }
    if (upd.status == UpdateStatus::UpdateAvailable && upd.latest_release && !upd.latest_release->release_notes.empty()) {
        ImGui::Spacing();
        field_label(upd.latest_release->release_notes.c_str());
    }
    if (upd.status == UpdateStatus::Downloading) {
        ImGui::Spacing();
        const float frac = upd.total_bytes > 0
                               ? std::clamp(static_cast<float>(upd.downloaded_bytes) / static_cast<float>(upd.total_bytes), 0.0f, 1.0f)
                               : 0.0f;
        char prog[64];
        const double dl_mb = static_cast<double>(upd.downloaded_bytes) / (1024.0 * 1024.0);
        if (upd.total_bytes > 0) {
            const double tot_mb = static_cast<double>(upd.total_bytes) / (1024.0 * 1024.0);
            std::snprintf(prog, sizeof(prog), "%.1f / %.1f MB", dl_mb, tot_mb);
        } else {
            std::snprintf(prog, sizeof(prog), "已下载 %.1f MB", dl_mb);
        }
        ImGui::PushStyleColor(ImGuiCol_PlotHistogram, palette().accent_primary);
        ImGui::ProgressBar(frac, ImVec2(std::min(w, 360.0f), 0.0f), prog);
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    const bool busy = upd.status == UpdateStatus::Checking || upd.status == UpdateStatus::Downloading ||
                      upd.status == UpdateStatus::Verifying || upd.status == UpdateStatus::ReadyToRestart;
    ImGui::BeginDisabled(busy);
    if (action(upd.status == UpdateStatus::Checking ? "正在检查...###check_updates_btn" : "检查更新###check_updates_btn", w, 38.0f)) {
        app.check_for_updates(false);
    }
    ImGui::EndDisabled();
    if (upd.status == UpdateStatus::UpdateAvailable) {
        const auto& pal = palette();
        if (upd.can_auto_update) {
            same_line_if_fits(std::min(w, natural_button_width("立即更新（保留数据）")), 12.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, pal.accent_primary);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.accent_hover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.accent_active);
            ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_ink);
            if (action("立即更新（保留数据）###apply_update_btn", w, 38.0f)) {
                app.start_update_download_and_apply();
            }
            ImGui::PopStyleColor(4);
        }
        if (upd.latest_release && !upd.latest_release->html_url.empty()) {
            same_line_if_fits(std::min(w, natural_button_width("前往下载页")), 12.0f);
            if (action("前往下载页###open_release_page_btn", w, 38.0f)) {
                if (open_url_in_browser(upd.latest_release->html_url)) {
                    app.set_toast("已在浏览器打开发布页");
                } else {
                    app.set_toast("未能打开浏览器：" + upd.latest_release->html_url);
                }
            }
        }
    } else if (upd.status == UpdateStatus::Downloading) {
        same_line_if_fits(std::min(w, natural_button_width("取消下载")), 12.0f);
        if (action("取消下载###cancel_update_btn", w, 38.0f)) {
            app.cancel_update();
        }
    }
}

void draw_game_settings_overlay(AppController& app) {
    const auto& ctx = LayoutContext::current();
    begin_overlay("##settings_overlay");
    const bool appearing = ImGui::IsWindowAppearing();
    if (appearing) {
        sync_buffers_from_config(app.config());
        g_ai_test_status.clear();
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
    if (shell_header(header, "系统设置", "保存并关闭", w, pad)) save_settings(app);
    const int previous_tab = app.settings_tab;
    ImVec2 body_pos, body_size;
    settings_navigation(app, top_tabs, rail_w, w, h, header.bottom, body_pos, body_size);
    ImGui::SetCursorPos(body_pos);
    if (appearing || previous_tab != app.settings_tab) ImGui::SetNextWindowScroll(ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, top_tabs ? 14.0f * d : 24.0f * d));
    ImGui::BeginChild("##settings_content", body_size, ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const float form_w = std::max(1.0f, std::floor(ImGui::GetContentRegionAvail().x));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::max(1.0f, form_w - 2.0f));
    push_touch_padding();
    switch (app.settings_tab) {
        case 0: appearance_tab(app, form_w); break;
        case 1: knowledge_tab(app, form_w); break;
        case 2: ai_tab(app, form_w); break;
        case 3: sync_tab(app, form_w); break;
        case 4: about_update_tab(app, form_w); break;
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
    const auto& ctx = LayoutContext::current();
    begin_overlay("##ruleset_picker_overlay");
    const bool appearing = ImGui::IsWindowAppearing();
    if (appearing) g_ruleset_picker_notice.clear();
    const auto safe = ImGui::GetContentRegionAvail();
    const float d = ctx.density;
    const bool full = ctx.compact() || safe.x < 720.0f * d;
    const float w = full ? safe.x : std::max(1.0f, std::min(safe.x - 40.0f * d, std::clamp(760.0f * ui_scale(), 660.0f * d, 920.0f * d)));
    const float pad = std::min((full ? 16.0f : 28.0f) * d, w * 0.08f);
    const auto catalog = RulesetRegistry::instance().catalog();
    const float inner = std::max(1.0f, w - 2.0f * pad);
    const int cols = ctx.viewport == ViewportClass::CompactPortrait || w < 720.0f * d || inner < 500.0f * ui_scale() ? 1 : 2;
    const auto header = measure_header("选择麻种与规则", "关闭", w, pad);
    const char* sub = g_ruleset_picker_notice.empty() ? "切换规则后自动同步对应牌理引擎、专项训练与知识库分仓" : g_ruleset_picker_notice.c_str();
    ImFont* sf = font_or_default(fonts().small);
    const float body_top = header.bottom + wrap_height(sf, sub, inner) + 10.0f * d;
    float h = safe.y;
    if (!full) {
        const RuleGrid natural(catalog, app.config().ruleset_id, inner, cols);
        h = std::max(1.0f, std::min(safe.y - 48.0f * d, body_top + natural.height + wrap_height(sf, kRuleFooter, inner) + 56.0f * d));
    }
    begin_shell("##ruleset_picker_shell", ImVec2(w, h));
    if (shell_header(header, "选择麻种与规则", "关闭", w, pad)) app.ruleset_picker_open = false;
    ImGui::SetCursorPos(ImVec2(pad, header.bottom));
    ImGui::PushTextWrapPos(pad + inner);
    text(sub, sf, g_ruleset_picker_notice.empty() ? palette().ink_secondary : palette().accent_primary);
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
                app.ruleset_picker_open = false;
            } else g_ruleset_picker_notice = "「" + item.short_name + "」即将支持，暂时不能切换。";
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
        if (outside(io.MouseClickedPos[0]) && outside(io.MousePos)) app.ruleset_picker_open = false;
    }
    ImGui::End();
}
} // namespace

void render_pause_and_settings_overlays(AppController& app) {
    if (app.settings_open) draw_game_settings_overlay(app);
    else if (app.ruleset_picker_open) draw_ruleset_picker_overlay(app);
    else if (app.pause_menu_open) draw_game_pause_menu(app);
}

} // namespace mt::ui
