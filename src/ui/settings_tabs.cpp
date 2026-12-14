#include "ui/settings_internal.hpp"
#include "ui/file_dialog.hpp"
#include "ui/ui_state.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace mt::ui::settings_detail {

using widgets::font_or_default;
using widgets::same_line_if_fits;

namespace {

float wrap_height(ImFont* f, const char* txt, float width) {
    return f->CalcTextSizeA(f->FontSize, FLT_MAX, std::max(1.0f, width), txt).y;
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

void choose_notes_folder(AppController& app, SettingsUiState& st) {
    const auto dir = app.resolve_path(AppConfig::utf8_to_path(st.live_kb_buf));
    if (auto picked = pick_folder_dialog("选择雀理手札/笔记文件夹（严格只读）", dir)) {
        const std::string stored = format_picked_folder_path(app, *picked);
        std::snprintf(st.live_kb_buf, sizeof(st.live_kb_buf), "%s", stored.c_str());
        app.config().knowledge.personal_live_dir = AppConfig::utf8_to_path(stored);
        app.config().knowledge.enable_personal_live_override = true;
        app.save_config();
        app.reload_knowledge_base();
    }
}

void choose_puzzles_folder(AppController& app, SettingsUiState& st) {
    const auto dir = app.resolve_path(AppConfig::utf8_to_path(st.custom_puzzles_buf));
    if (auto picked = pick_folder_dialog("选择私有题库文件夹（严格只读）", dir)) {
        const std::string stored = format_picked_folder_path(app, *picked);
        std::snprintf(st.custom_puzzles_buf, sizeof(st.custom_puzzles_buf), "%s", stored.c_str());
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

template <std::size_t N>
void input_field(const char* label, const char* id, char (&value)[N], float w, ImGuiInputTextFlags flags = 0) {
    field_label(label);
    ImGui::SetNextItemWidth(w);
    ImGui::InputText(id, value, N, flags);
}

} // namespace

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

        if (supports_desktop_window_controls()) {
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

            auto& st = ui_state_for(app).settings;
            ImGui::Spacing();
            field_label("伪装窗口标题");
            ImGui::SetNextItemWidth(std::min(w, 300.0f * d));
            if (ImGui::InputText("##stealth_window_title", st.stealth_title_buf, sizeof(st.stealth_title_buf))) {
                sc.window_title = (st.stealth_title_buf[0] != '\0') ? st.stealth_title_buf : "mahjong-tactics";
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) app.save_config();

            bool prev_bounds = sc.remember_window_bounds;
            checkbox("启动记忆小窗位置与尺寸", "stealth_remember_bounds", sc.remember_window_bounds, w);
            if (sc.remember_window_bounds != prev_bounds) app.save_config();
            if (action("贴靠角落小窗", w)) {
                ui_state_for(app).window.compact_stealth_window = true;
            }
            field_label("提示：在摸鱼主题下按 F9 可一键最小化隐身。");
        }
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

void knowledge_tab(AppController& app, SettingsUiState& st, float w) {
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
        ImGui::InputText("##live_kb_path", st.live_kb_buf, sizeof(st.live_kb_buf));
        if (inline_picker) ImGui::SameLine(0.0f, 10.0f);
        if (action("打开###open_notes_dir", bw, 0.0f, true)) choose_notes_folder(app, st);

        ImGui::Dummy(ImVec2(0, 12));
        checkbox("启用外部 / 私有题库目录", "custom_puzzles_override", app.config().puzzles.enable_custom_dir, w);
        field_label("目录只读。将 chaidada_puzzles.json 放入 userdata/puzzles 或选择本地文件夹即可覆盖演示题库，自动更新不会覆盖。");
        ImGui::Spacing();
        field_label("私有题库目录（默认 userdata/puzzles）");
        ImGui::SetNextItemWidth(inline_picker ? w - bw - 10.0f : w);
        ImGui::InputText("##custom_puzzles_path", st.custom_puzzles_buf, sizeof(st.custom_puzzles_buf));
        if (inline_picker) ImGui::SameLine(0.0f, 10.0f);
        if (action("打开###open_puzzles_dir", bw, 0.0f, true)) choose_puzzles_folder(app, st);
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
            app.config().knowledge.personal_live_dir = AppConfig::utf8_to_path(st.live_kb_buf);
            app.config().puzzles.custom_dir = AppConfig::utf8_to_path(st.custom_puzzles_buf);
        }
        app.reload_knowledge_base();
        app.reload_puzzle_bank();
    }
    same_line_if_fits(std::min(w, natural_button_width("打开笔记牌例校验页")), 12.0f);
    if (action("打开笔记牌例校验页", w, 38.0f)) {
        ui_state_for(app).overlays.settings_open = false;
        app.set_scene(AppScene::TableAudit);
    }
    reference_links(app, w);
}

void ai_tab(AppController& app, SettingsUiState& st, float w) {
    heading("OpenAI 兼容接口（DeepSeek / OpenAI / 本地 Ollama）");
    ImGui::Spacing();
    input_field("接口地址（Base URL）", "##ai_base_url", st.ai_url_buf, w);
    ImGui::Spacing();
    input_field("API Key（本地 Ollama 可留空）", "##ai_api_key", st.ai_key_buf, w, ImGuiInputTextFlags_Password);
    ImGui::Spacing();
    input_field("模型名称（Model）", "##ai_model", st.ai_model_buf, std::min(w, 340.0f));
    ImGui::Spacing();
    field_label("采样温度（Temperature）");
    float temp = static_cast<float>(app.config().ai.temperature);
    ImGui::SetNextItemWidth(std::min(w, 280.0f));
    if (ImGui::SliderFloat("##ai_temp", &temp, 0.0f, 1.0f, "%.2f")) app.config().ai.temperature = temp;
    ImGui::Dummy(ImVec2(0, 12));
    if (action("测试接口连通性", w, 38.0f)) {
        AiConfig tmp = app.config().ai;
        tmp.base_url = st.ai_url_buf;
        tmp.api_key = st.ai_key_buf;
        tmp.model = st.ai_model_buf;
        auto [ok, msg] = AiCoach::test_connection(tmp);
        st.ai_test_ok = ok;
        st.ai_test_status = msg;
    }
    if (!st.ai_test_status.empty()) {
        ImGui::Spacing();
        ImGui::TextColored(st.ai_test_ok ? palette().sem_optimal : palette().sem_danger, "%s", st.ai_test_status.c_str());
    }
}

void sync_tab(AppController& app, SettingsUiState& st, float w) {
    heading("远端记忆牌组与背诵进度同步（预留接口）");
    ImGui::Spacing();
    checkbox("启用远端同步配置", "sync_enabled", app.config().sync.enabled, w);
    field_label("使用 REST v1 增量同步契约。");
    ImGui::Spacing();
    input_field("同步服务器地址（Server URL）", "##sync_server_url", st.sync_url_buf, w);
    ImGui::Spacing();
    input_field("鉴权令牌（Auth Token）", "##sync_auth_token", st.sync_token_buf, w, ImGuiInputTextFlags_Password);
    const auto stats = app.deck_repo().compute_stats();
    ImGui::Spacing();
    ImGui::PushFont(font_or_default(fonts().small));
    ImGui::TextColored(palette().ink_secondary, "本地记忆库状态：共 %d 张卡片 · %d 张待复习 · %d 张已掌握 · %d 条待推送变更",
                       stats.total_cards, stats.due_cards, stats.mastered_cards, stats.dirty_items);
    ImGui::PopFont();
    ImGui::Spacing();
    if (action("检查/执行同步", w, 38.0f)) {
        app.config().sync.server_url = st.sync_url_buf;
        app.config().sync.auth_token = st.sync_token_buf;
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
        input_field("备份文件路径", "##backup_file_path", st.backup_path_buf, w);
        path = app.resolve_path(AppConfig::utf8_to_path(st.backup_path_buf));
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

} // namespace mt::ui::settings_detail
