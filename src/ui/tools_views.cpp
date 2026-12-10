#include "ui/tools_views.hpp"
#include "ui/review_widgets.hpp"
#include "ui/tile_renderer.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstdio>
#include <string>

namespace mt::ui {
namespace {

char g_custom_hand_buf[128] = "123m 456m 789p 45p 78m 1p";
char g_custom_river_buf[128] = "";
int g_custom_void_suit = 2; // 0=万, 1=筒, 2=条
int g_custom_turn = 8;
bool g_custom_opp_early_void = false;
bool g_custom_remove = false;
std::string g_custom_error;
int g_audit_filter = 0; // 0=全部, 1=雀理手札, 2=通用进阶

using review_widgets::small_font;
using review_widgets::bold_font;
using review_widgets::wrapped;
using review_widgets::heading;
using review_widgets::action_height;

float button_width(const char* label) {
    return std::max(LayoutContext::current().min_tap_target(), ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f);
}

// Use the canvas work area (already inset by the host). Reserve both edge controls before placing the title.
void draw_scene_header(AppController& app, const char* title, const char* short_title, const char* tag) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    const float d = ctx.density, w = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const auto start = ImGui::GetCursorPos();
    const float mx = std::min((ctx.compact() ? 12.0f : 20.0f) * d, w / 12.0f);
    const float y = start.y + 12.0f * d, right = start.x + w - mx;
    auto* sf = small_font();
    auto* hf = fonts().heading ? fonts().heading : ImGui::GetFont();
    const float back_w = std::min(w * 0.48f, std::max(112.0f * d, sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0, "返回大厅").x + 48.0f * d));
    const float h = std::max(ctx.min_tap_target(), std::max(36.0f * d, sf->FontSize + 12.0f * d));
    const float gear_w = std::max(ctx.min_tap_target(), 36.0f * d);
    ImGui::SetCursorPos(ImVec2(start.x + mx, y));
    auto pos = ImGui::GetCursorScreenPos();
    auto* dl = ImGui::GetWindowDrawList();
    if (accepted_tap(ImGui::InvisibleButton((std::string("##back_") + tag).c_str(), ImVec2(back_w, h), ImGuiButtonFlags_EnableNav))) app.set_scene(AppScene::HomeLobby);
    const bool back_hover = ImGui::IsItemHovered() && ctx.pointer == PointerMode::Mouse;
    if (back_hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    dl->AddRectFilled(pos, ImVec2(pos.x + back_w, pos.y + h), ImGui::GetColorU32(back_hover ? p.felt_hud_hover : p.felt_hud_bg), h * 0.5f);
    if (ImGui::IsItemFocused()) dl->AddRect(pos, ImVec2(pos.x + back_w, pos.y + h), ImGui::GetColorU32(p.felt_border_active), h * 0.5f);
    const auto ink = ImGui::GetColorU32(back_hover ? p.felt_text_main : p.felt_text_muted);
    draw_icon_back(dl, ImVec2(pos.x + 17.0f * d, pos.y + h * 0.5f), 11.0f * d, ink);
    dl->AddText(sf, sf->FontSize, ImVec2(pos.x + 32.0f * d, pos.y + (h - sf->FontSize) * 0.5f), ink, "返回大厅");

    ImGui::SetCursorPos(ImVec2(right - gear_w, y));
    pos = ImGui::GetCursorScreenPos();
    if (accepted_tap(ImGui::InvisibleButton((std::string("##cfg_") + tag).c_str(), ImVec2(gear_w, h), ImGuiButtonFlags_EnableNav))) app.settings_open = true;
    const bool gear_hover = ImGui::IsItemHovered() && ctx.pointer == PointerMode::Mouse;
    if (gear_hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemFocused()) dl->AddRect(pos, ImVec2(pos.x + gear_w, pos.y + h), ImGui::GetColorU32(p.felt_border_active), h * 0.5f);
    draw_icon_gear(dl, ImVec2(pos.x + gear_w * 0.5f, pos.y + h * 0.5f), 7.5f * d,
                   ImGui::GetColorU32(gear_hover ? p.felt_text_main : p.felt_text_muted));

    const float title_x = start.x + mx + back_w + 12.0f * d;
    const float title_room = right - gear_w - 12.0f * d - title_x;
    ImGui::PushFont(hf);
    const char* text = ImGui::CalcTextSize(title).x <= title_room ? title : short_title;
    float next_y = y + h + 10.0f * d;
    const bool same = ImGui::CalcTextSize(text).x <= title_room;
    if (same) ImGui::SetCursorPos(ImVec2(title_x, y + (h - hf->FontSize) * 0.5f));
    else ImGui::SetCursorPos(ImVec2(start.x + mx, next_y));
    wrapped(p.felt_text_main, text);
    if (!same) next_y = ImGui::GetCursorPosY() + 2.0f * d;
    ImGui::PopFont();
    ImGui::SetCursorPos(ImVec2(start.x, next_y));
}

bool begin_tool_body(const char* id, float max_logical_width, float desktop_margin, float desktop_pad) {
    const auto& ctx = LayoutContext::current();
    const float d = ctx.density;
    const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
    const float margin = std::min((ctx.compact() ? 8.0f : desktop_margin) * d, available / 12.0f);
    float w = std::max(1.0f, available - 2.0f * margin);
    if (max_logical_width > 0.0f) w = std::min(w, max_logical_width * d);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (available - w) * 0.5f);
    const float h = std::max(1.0f, ImGui::GetContentRegionAvail().y - (ctx.compact() ? 8.0f : 18.0f) * d);
    const float pad = (ctx.compact() ? 12.0f : desktop_pad) * d;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette().drawer_bg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, std::min(pad, 16.0f * d)));
    const bool visible = ImGui::BeginChild(id, ImVec2(w, h), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    const auto fp = ImGui::GetStyle().FramePadding;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(fp.x, std::max(fp.y, (ctx.min_tap_target() - ImGui::GetFontSize()) * 0.5f)));
    return visible;
}

void end_tool_body() {
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::PopStyleColor();
}

bool choice(const char* label, bool active, float width) {
    const auto& p = palette();
    ImGui::PushStyleColor(ImGuiCol_Button, active ? p.sem_accept_bg : p.card_bg);
    ImGui::PushStyleColor(ImGuiCol_Text, active ? p.sem_acceptable : p.ink_primary);
    const bool pressed = accepted_tap(ImGui::Button(label, ImVec2(width, action_height())));
    if (active) ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(p.sem_acceptable), ImGui::GetStyle().FrameRounding);
    ImGui::PopStyleColor(2);
    return pressed;
}

// Full, non-overlapping tiles on touch. Nine ranks become a balanced 5+4 rather than a clipped 9th rank.
struct TileGrid { int cols; float width, height, gap; };
TileGrid tile_grid(float cw, bool picker) {
    const auto& ctx = LayoutContext::current();
    const float d = ctx.density, spacing = (picker ? 5.0f : 4.0f) * d;
    const float minimum = ctx.pointer == PointerMode::Touch ? ctx.min_tap_target() : (picker ? 30.0f : 32.0f) * d;
    const int max_cols = std::max(1, static_cast<int>((cw + spacing) / (minimum + spacing)));
    const int cols = picker ? (max_cols >= 9 ? 9 : std::min(5, max_cols)) : (max_cols >= 14 ? 14 : std::min(7, max_cols));
    const float available = std::max(1.0f, (cw - (cols - 1) * spacing) / cols);
    const float preferred = picker ? std::clamp((cw - 40.0f * d) / 9.8f, 30.0f * d, 42.0f * d) : 44.0f * d;
    const float w = std::min(available, std::max(minimum, preferred));
    return {cols, w, w * 1.4f, spacing};
}

void store_hand(const Hand& hand) {
    std::snprintf(g_custom_hand_buf, sizeof(g_custom_hand_buf), "%s", hand.to_string_code().c_str());
    g_custom_error.clear();
}

void render_hand_editor(Hand& preview, bool& parsed, Suit void_suit, float cw) {
    const auto& p = palette();
    heading("当前手牌预览 · " + std::to_string(preview.total_concealed()) + " 张");
    ImGui::PushFont(small_font());
    wrapped(p.ink_secondary, preview.total_concealed() ? "点手牌可删去一张，建议用 14 张复盘。" : "输入牌串，或点下方选牌板添牌。");
    ImGui::PopFont();
    const auto grid = tile_grid(cw, false);
    TileVisualOptions opts;
    opts.width = grid.width; opts.height = grid.height; opts.interactive = true;
    const auto tiles = preview.to_sorted_tiles();
    for (size_t i = 0; i < tiles.size(); ++i) {
        if (i % grid.cols != 0) ImGui::SameLine(0, grid.gap);
        opts.is_void_suit = tile_suit(tiles[i]) == void_suit;
        if (draw_tile_widget(("cust_prev_" + std::to_string(i)).c_str(), tiles[i], opts) && preview.remove(tiles[i])) store_hand(preview);
    }
    ImGui::Spacing();
    wrapped(p.ink_primary, "手牌牌串");
    const float clear_w = std::min(button_width("清空"), cw);
    const float input_w = cw - clear_w - ImGui::GetStyle().ItemSpacing.x;
    const bool stacked = input_w < ImGui::GetFontSize() * 6.5f;
    ImGui::SetNextItemWidth(stacked ? cw : input_w);
    if (ImGui::InputTextWithHint("##hand_input", "如 34567m 78p", g_custom_hand_buf, sizeof(g_custom_hand_buf))) {
        const auto h = parse_hand(g_custom_hand_buf);
        parsed = h.has_value() || g_custom_hand_buf[0] == '\0';
        preview = h.value_or(Hand{});
        g_custom_error.clear();
    }
    if (!stacked) ImGui::SameLine();
    if (accepted_tap(ImGui::Button("清空###custom_clear", ImVec2(clear_w, action_height())))) {
        preview = Hand{};
        store_hand(preview);
        parsed = true;
    }
    if (!parsed) wrapped(p.sem_danger, "手牌无法解析。请检查花色后缀，同一种牌不能超过四张。");
}

void render_picker(Hand& preview, bool parsed, float cw) {
    const auto& ctx = LayoutContext::current();
    const auto& p = palette();
    ImGui::Spacing();
    heading("可视化选牌板");
    const float button_w = std::min((cw - ImGui::GetStyle().ItemSpacing.x) * 0.5f, std::max(button_width("+ 添牌"), 98.0f * ctx.density));
    if (choice("+ 添牌###custom_add", !g_custom_remove, button_w)) g_custom_remove = false;
    ImGui::SameLine();
    if (choice("- 删牌###custom_remove", g_custom_remove, button_w)) g_custom_remove = true;
    ImGui::PushFont(small_font());
    if (g_custom_remove) wrapped(p.ink_secondary, "点选牌板中已有的牌，每次删一张。");
    else if (preview.total_concealed() >= 14) wrapped(p.ink_secondary, "已满 14 张。点预览删一张后可继续添牌。");
    else wrapped(p.ink_secondary, ctx.pointer == PointerMode::Touch ? "点选牌板添一张，牌下数字为已有张数。" : "点选牌板添一张，也可右键删一张。");
    ImGui::PopFont();
    const auto grid = tile_grid(cw, true);
    TileVisualOptions opts;
    opts.width = grid.width; opts.height = grid.height; opts.interactive = true;
    for (int s = 0; s < 3; ++s) {
        for (int r = 1; r <= 9; ++r) {
            if ((r - 1) % grid.cols != 0) ImGui::SameLine(0, grid.gap);
            const TileId t = make_tile(static_cast<Suit>(s), r);
            const bool can_remove = preview.counts[t] > 0;
            const bool can_add = parsed && preview.total_concealed() < 14 && preview.counts[t] < 4;
            opts.dimmed = g_custom_remove ? !can_remove : !can_add;
            ImGui::BeginGroup();
            const bool clicked = draw_tile_widget(("cb_pick_" + std::to_string(t)).c_str(), t, opts);
            const bool right = ctx.pointer == PointerMode::Mouse && ImGui::IsItemClicked(ImGuiMouseButton_Right);
            if ((right || (clicked && g_custom_remove)) && can_remove && preview.remove(t)) store_hand(preview);
            else if (clicked && !g_custom_remove && can_add && preview.add(t)) store_hand(preview);
            if (preview.counts[t] > 0) {
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
                ImGui::PushFont(small_font());
                ImGui::TextColored(p.ink_secondary, "x%d", static_cast<int>(preview.counts[t]));
                ImGui::PopFont();
                ImGui::PopStyleVar();
            }
            ImGui::EndGroup();
        }
        if (s != 2) ImGui::Spacing();
    }
}

void load_builder_scenario(AppController& app, bool needs_void) {
    const auto h = parse_hand(g_custom_hand_buf);
    if (!h || h->total_concealed() < 4 || h->total_concealed() > 14) {
        g_custom_error = "请输入 4 至 14 张有效手牌；建议用 14 张进行完整何切分析。";
        return;
    }
    auto riv = parse_tile_list(g_custom_river_buf);
    if (g_custom_river_buf[0] && riv.empty()) {
        g_custom_error = "无法解析牌河。请补上花色后缀（如 1m 9p），或清空牌河。";
        return;
    }
    const auto rules = app.active_ruleset();
    if (!rules) { g_custom_error = "请先选择可用规则。"; return; }
    const auto space = rules->tile_space();
    auto counts = h->counts;
    for (const auto t : h->to_sorted_tiles()) {
        if (!space.allows(t)) { g_custom_error = "当前规则不使用这门牌，请修改手牌。"; return; }
    }
    for (const auto t : riv) {
        if (!space.allows(t)) { g_custom_error = "当前规则不使用这门牌，请修改牌河。"; return; }
        if (counts[t] >= 4) {
            g_custom_error = tile_to_zh(t) + "在手牌与牌河中合计超过四张，请删去多余的牌。";
            return;
        }
        ++counts[t];
    }
    g_custom_error.clear();
    TableScenario sc;
    sc.id = "custom_" + std::to_string(now_epoch_seconds());
    sc.title = "自由摆牌复盘";
    sc.prompt_hint = "选择你准备打出的牌，或查看引擎的攻守双维度复盘";
    sc.turn = g_custom_turn;
    sc.phase = turn_to_phase(g_custom_turn);
    sc.self_void_suit = needs_void ? static_cast<Suit>(g_custom_void_suit) : Suit::None;
    sc.self_hand = *h;
    sc.self_hand.drawn_tile = sc.self_hand.to_sorted_tiles().back();
    constexpr std::array names = {"下家", "对家", "上家"};
    for (size_t i = 0; i < sc.opponents.size(); ++i) {
        auto& opp = sc.opponents[i];
        opp.seat = static_cast<int>(i) + 1; opp.name = names[i];
        opp.void_suit = needs_void ? static_cast<Suit>(i) : Suit::None;
    }
    for (size_t i = 0; i < riv.size(); ++i) sc.opponents[i % 3].discards.push_back({riv[i], static_cast<int>(i / 3) + 1});
    if (g_custom_opp_early_void) sc.opponents[0].void_cleared_turn = 2;
    app.load_custom_scenario(std::move(sc), false);
}

void render_parameters(AppController& app, bool needs_void, float cw) {
    const auto& p = palette();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (needs_void) {
        wrapped(p.ink_primary, "我方定缺");
        constexpr std::array labels = {"缺万", "缺筒", "缺条"};
        const float bw = button_width(labels[0]);
        const int cols = std::clamp(static_cast<int>((cw + ImGui::GetStyle().ItemSpacing.x) / (bw + ImGui::GetStyle().ItemSpacing.x)), 1, 3);
        for (int i = 0; i < 3; ++i) {
            if (i % cols) ImGui::SameLine();
            if (choice(labels[i], g_custom_void_suit == i, std::min(bw, cw))) g_custom_void_suit = i;
        }
    }
    wrapped(p.ink_primary, "当前巡目");
    ImGui::SetNextItemWidth(std::min(cw, 310.0f * LayoutContext::current().density));
    ImGui::SliderInt("##custom_turn", &g_custom_turn, 1, 16, "第 %d 巡");
    // Do not mutate bound state on a release rejected as a scroll gesture.
    bool early = g_custom_opp_early_void;
    const char* warning = "模拟对手 2 巡天缺警戒";
    if (ImGui::CalcTextSize(warning).x + action_height() + ImGui::GetStyle().ItemInnerSpacing.x <= cw) {
        if (accepted_tap(ImGui::Checkbox(warning, &early))) g_custom_opp_early_void = early;
    } else {
        wrapped(p.ink_primary, warning);
        if (accepted_tap(ImGui::Checkbox("启用警戒###custom_early_void", &early))) g_custom_opp_early_void = early;
    }
    wrapped(p.ink_primary, "场现牌河（可选）");
    ImGui::SetNextItemWidth(cw);
    if (ImGui::InputTextWithHint("##river_input", "如 1m 9m 7777p", g_custom_river_buf, sizeof(g_custom_river_buf))) g_custom_error.clear();
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Button, p.accent_primary);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, p.accent_hover);
    ImGui::PushStyleColor(ImGuiCol_Text, p.accent_ink);
    const char* label = "载入牌桌开始复盘";
    const auto& ctx = LayoutContext::current();
    const float w = ctx.compact() ? cw : std::min(cw, std::max(210.0f * ctx.density, button_width(label)));
    if (accepted_tap(ImGui::Button(label, ImVec2(w, std::max(action_height(), 44.0f * ctx.density))))) load_builder_scenario(app, needs_void);
    ImGui::PopStyleColor(3);
    if (!g_custom_error.empty()) wrapped(p.sem_danger, g_custom_error);
}

bool matches_filter(const TableAuditRow& r) {
    return g_audit_filter == 0 || (g_audit_filter == 1 ? r.layer != KbLayer::GeneralBuiltin : r.layer == KbLayer::GeneralBuiltin);
}

const char* audit_status(TableAuditStatus status) {
    switch (status) {
        case TableAuditStatus::Match: return "一致";
        case TableAuditStatus::Mismatch: return "差异";
        case TableAuditStatus::TodoOrIncomplete: return "待补全";
        case TableAuditStatus::Skipped: return "已跳过";
    }
    return "已跳过";
}

const ImVec4& audit_color(TableAuditStatus status) {
    return status == TableAuditStatus::Match ? palette().sem_optimal : (status == TableAuditStatus::Mismatch ? palette().sem_flaw : palette().ink_secondary);
}

std::string note_text(const TableAuditRow& r) {
    std::string s = r.note_tiles.empty() ? "（原文未填）" : r.note_tiles;
    if (r.note_kinds >= 0) s += " · " + std::to_string(r.note_kinds) + "门";
    if (r.note_count >= 0) s += " · " + std::to_string(r.note_count) + "张";
    return s;
}

std::string engine_text(const TableAuditRow& r) {
    if (r.status == TableAuditStatus::TodoOrIncomplete || r.status == TableAuditStatus::Skipped) return "未验算";
    // Audit rows without a computed set can also be unparseable/partial, not necessarily a proven zero.
    if (r.computed_tiles.empty()) return "未列出计算结果";
    return r.computed_tiles + " · " + std::to_string(r.computed_kinds) +
           "门/" + std::to_string(r.computed_count) + "张 · 优质 " + std::to_string(r.computed_good_kinds) + "门";
}

void audit_controls(AppController& app, float cw, bool compact) {
    const auto& p = palette();
    constexpr std::array short_labels = {"全部###audit_all", "雀理手札###audit_personal", "通用进阶###audit_builtin"};
    constexpr std::array full_labels = {"全部来源###audit_all", "仅雀理手札###audit_personal", "仅通用进阶知识库###audit_builtin"};
    const auto& labels = compact ? short_labels : full_labels;
    ImGui::PushFont(small_font());
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    float used = 0.0f;
    auto place = [&](float width) {
        if (used > 0 && used + spacing + width <= cw) { ImGui::SameLine(); used += spacing; }
        else used = 0.0f;
        used += width;
    };
    for (int i = 0; i < 3; ++i) {
        const float bw = std::min(cw, button_width(labels[i]));
        place(bw);
        if (choice(labels[i], g_audit_filter == i, bw)) g_audit_filter = i;
    }
    const float verify_w = std::min(cw, button_width("重新验算"));
    place(verify_w);
    if (accepted_tap(ImGui::Button("重新验算", ImVec2(verify_w, action_height())))) app.run_table_audit();
    std::array<int, 4> counts = {};
    for (const auto& r : app.audit_rows()) if (matches_filter(r)) ++counts[static_cast<size_t>(r.status)];
    if (compact) used = 0.0f;
    for (size_t i = 0; i < counts.size(); ++i) {
        if (i == static_cast<size_t>(TableAuditStatus::Skipped) && !counts[i]) continue;
        auto status = static_cast<TableAuditStatus>(i);
        auto label = std::string(audit_status(status)) + " " + std::to_string(counts[i]);
        place(ImGui::CalcTextSize(label.c_str()).x);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(audit_color(status), "%s", label.c_str());
    }
    ImGui::PopFont();
    if (counts == std::array<int, 4>{}) wrapped(p.ink_secondary, "当前来源没有可校验牌例。可切换来源或重新验算。");
}

void audit_detail(const TableAuditRow& r, size_t index) {
    const auto& p = palette();
    const float d = LayoutContext::current().density;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f * d, 6.0f * d));
    ImGui::BeginChild(("##audit_detail_" + std::to_string(index)).c_str(), ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const auto source = r.layer == KbLayer::GeneralBuiltin ? p.kb_general : p.kb_personal;
    wrapped(source, r.source_file);
    if (!r.section.empty()) wrapped(p.ink_secondary, r.section);
    heading("笔记原文");
    wrapped(p.ink_primary, note_text(r));
    heading("引擎精确验算");
    wrapped(p.ink_primary, engine_text(r));
    if (!r.message.empty()) wrapped(audit_color(r.status), r.message);
    ImGui::EndChild();
}

void audit_card(const TableAuditRow& r, size_t index, float width) {
    const auto& p = palette();
    const auto& ctx = LayoutContext::current();
    const float d = ctx.density, pad = 8.0f * d;
    const float text_w = std::max(1.0f, width - 2.0f * pad - 22.0f * d);
    auto* bf = bold_font();
    auto* sf = small_font();
    const auto title = (r.structure_name.empty() ? std::string("牌组结构") : r.structure_name) + " · " + (r.raw_hand_expr.empty() ? "原文未填" : r.raw_hand_expr);
    const auto source = kb_layer_badge(r.layer);
    const char* status = audit_status(r.status);
    const float title_h = bf->CalcTextSizeA(bf->FontSize, FLT_MAX, text_w, title.c_str()).y;
    const float source_w = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, source.c_str()).x;
    const float source_h = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, text_w, source.c_str()).y;
    const auto ss = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, status);
    const float pill_w = ss.x + 12.0f * d, pill_h = ss.y + 4.0f * d;
    const bool inline_status = source_w + 6.0f * d + pill_w <= text_w;
    const float info_h = inline_status ? std::max(source_h, pill_h) : source_h + 4.0f * d + pill_h;
    const float h = std::max(ctx.min_tap_target(), 2.0f * pad + info_h + 4.0f * d + title_h);
    const auto pos = ImGui::GetCursorScreenPos();
    const auto label = "##audit_row_" + std::to_string(index);
    auto* storage = ImGui::GetStateStorage();
    const auto id = ImGui::GetID(label.c_str());
    bool open = storage->GetBool(id);
    if (accepted_tap(ImGui::InvisibleButton(label.c_str(), ImVec2(width, h), ImGuiButtonFlags_EnableNav))) {
        open = !open;
        storage->SetBool(id, open);
    }
    auto* dl = ImGui::GetWindowDrawList();
    const bool hover = ImGui::IsItemHovered() && ctx.pointer == PointerMode::Mouse;
    if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    const ImVec2 end(pos.x + width, pos.y + h);
    dl->AddRectFilled(pos, end, ImGui::GetColorU32(hover || open ? p.card_hover : p.card_bg), 9.0f * d);
    if (ImGui::IsItemFocused()) dl->AddRect(pos, end, ImGui::GetColorU32(p.accent_primary), 9.0f * d);
    const auto source_color = r.layer == KbLayer::GeneralBuiltin ? p.kb_general : p.kb_personal;
    dl->AddText(sf, sf->FontSize, ImVec2(pos.x + pad, pos.y + pad + (inline_status ? (pill_h - ss.y) * 0.5f : 0.0f)),
                ImGui::GetColorU32(source_color), source.c_str(), nullptr, text_w);
    const float sx = pos.x + pad + (inline_status ? source_w + 6.0f * d : 0.0f);
    const float sy = pos.y + pad + (inline_status ? 0.0f : source_h + 4.0f * d);
    const auto status_color = audit_color(r.status);
    auto tint = status_color; tint.w = 0.16f;
    dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + pill_w, sy + pill_h), ImGui::GetColorU32(tint), pill_h * 0.5f);
    dl->AddText(sf, sf->FontSize, ImVec2(sx + 6.0f * d, sy + 2.0f * d), ImGui::GetColorU32(status_color), status);
    dl->AddText(bf, bf->FontSize, ImVec2(pos.x + pad, pos.y + pad + info_h + 4.0f * d), ImGui::GetColorU32(p.ink_primary), title.c_str(), nullptr, text_w);
    const ImVec2 mid(end.x - pad - 6.0f * d, pos.y + h * 0.5f);
    const float dx = 4.0f * d, dy = (open ? -1.0f : 1.0f) * 3.0f * d;
    dl->AddLine(ImVec2(mid.x - dx, mid.y - dy), ImVec2(mid.x, mid.y + dy), ImGui::GetColorU32(p.ink_secondary), 1.6f * d);
    dl->AddLine(ImVec2(mid.x, mid.y + dy), ImVec2(mid.x + dx, mid.y - dy), ImGui::GetColorU32(p.ink_secondary), 1.6f * d);
    if (open) audit_detail(r, index);
}

void audit_table(AppController& app, float width) {
    const auto& p = palette();
    const auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_ScrollY |
                       ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings;
    const float h = std::max(1.0f, ImGui::GetContentRegionAvail().y);
    if (!ImGui::BeginTable("##audit_tbl", 6, flags, ImVec2(width, h))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("来源", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn("牌组结构", ImGuiTableColumnFlags_WidthStretch, 1.5f);
    ImGui::TableSetupColumn("结构名称", ImGuiTableColumnFlags_WidthStretch, 1.3f);
    ImGui::TableSetupColumn("笔记原文", ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn("引擎精确验算", ImGuiTableColumnFlags_WidthStretch, 2.25f);
    ImGui::TableSetupColumn("状态与说明", ImGuiTableColumnFlags_WidthStretch, 1.95f);
    ImGui::TableHeadersRow();
    for (const auto& r : app.audit_rows()) {
        if (!matches_filter(r)) continue;
        ImGui::TableNextRow();
        ImGui::TableNextColumn(); wrapped(r.layer == KbLayer::GeneralBuiltin ? p.kb_general : p.kb_personal, r.source_file);
        ImGui::TableNextColumn(); wrapped(p.ink_primary, r.raw_hand_expr);
        ImGui::TableNextColumn(); wrapped(p.ink_primary, r.structure_name);
        ImGui::TableNextColumn(); wrapped(p.ink_primary, note_text(r));
        ImGui::TableNextColumn(); wrapped(p.ink_primary, engine_text(r));
        ImGui::TableNextColumn(); wrapped(audit_color(r.status), r.message);
    }
    ImGui::EndTable();
}

} // namespace

void render_custom_builder_view(AppController& app) {
    draw_scene_header(app, "自由摆牌与实战复盘", "自由摆牌", "custom");
    if (begin_tool_body("##custom_card", 920.0f, 32.0f, 26.0f)) {
        const float cw = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const auto rules = app.active_ruleset();
        const bool needs_void = rules && rules->requires_void_suit();
        const auto hand = parse_hand(g_custom_hand_buf);
        bool parsed = hand.has_value() || g_custom_hand_buf[0] == '\0';
        Hand preview = hand.value_or(Hand{});
        render_hand_editor(preview, parsed, needs_void ? static_cast<Suit>(g_custom_void_suit) : Suit::None, cw);
        render_picker(preview, parsed, cw);
        render_parameters(app, needs_void, cw);
    }
    end_tool_body();
}

void render_table_audit_view(AppController& app) {
    const auto& ctx = LayoutContext::current();
    const float scene_w = ImGui::GetContentRegionAvail().x;
    draw_scene_header(app, "笔记牌例精确验算报告（严格只读）", "笔记牌例校验", "audit");
    if (begin_tool_body("##audit_card", 0.0f, 20.0f, 18.0f)) {
        const float cw = std::max(1.0f, ImGui::GetContentRegionAvail().x);
        const bool compact = scene_w < 760.0f * ctx.density || cw < 39.0f * ImGui::GetFontSize() || ctx.viewport == ViewportClass::CompactLandscape;
        audit_controls(app, cw, compact);
        if (compact) {
            ImGui::PushFont(small_font());
            wrapped(palette().ink_secondary, "点牌例查看原文与引擎验算。笔记仅供读取。");
            ImGui::PopFont();
            for (size_t i = 0; i < app.audit_rows().size(); ++i) {
                const auto& r = app.audit_rows()[i];
                if (matches_filter(r)) audit_card(r, i, cw);
            }
        } else {
            audit_table(app, cw);
        }
    }
    end_tool_body();
}

} // namespace mt::ui
