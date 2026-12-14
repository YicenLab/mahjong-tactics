#include "ui/memory_dojo_view.hpp"
#include "coach/beginner_course.hpp"
#include "ui/beginner_course_view.hpp"
#include "ui/theme.hpp"
#include "ui/layout_context.hpp"
#include "ui/tile_renderer.hpp"
#include "ui/ui_state.hpp"
#include "ui/ui_widgets.hpp"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace mt::ui {

namespace {

enum class DojoMode : uint8_t {
    Flashcards = 0,
    StudyGuide = 1,
};

constexpr char kAllDecksLabel[] = "全部牌组（混合复习）";

DojoMode get_dojo_mode(const DojoUiState& st) {
    return st.mode == static_cast<uint8_t>(DojoMode::StudyGuide) ? DojoMode::StudyGuide : DojoMode::Flashcards;
}

void set_dojo_mode(DojoUiState& st, DojoMode m) {
    st.mode = static_cast<uint8_t>(m);
}

inline ImFont* safe_font(ImFont* f) { return widgets::font_or_default(f); }

bool deck_has_any_progress(const AppController& app, const std::string& deck_id) {
    for (const auto& card : app.deck_repo().list_cards(deck_id)) {
        if (app.deck_repo().get_progress(card.uuid).repetitions > 0) return true;
    }
    return false;
}

void select_deck(const AppController& app,
                 const std::string& id,
                 std::optional<DojoMode> forced_mode = std::nullopt,
                 const std::string& jump_doc = "") {
    auto& dojo = ui_state_for(app).dojo;
    dojo.bound = true;
    dojo.selected_deck_id = id;
    dojo.card_flipped = false;

    if (!deck_has_study_guide(id)) {
        set_dojo_mode(dojo, DojoMode::Flashcards);
        return;
    }

    if (forced_mode.has_value()) {
        set_dojo_mode(dojo, *forced_mode);
    } else {
        // Smart default: unpracticed knowledge decks open Study Guide first; practiced decks jump straight to SRS.
        set_dojo_mode(dojo, deck_has_any_progress(app, id) ? DojoMode::Flashcards : DojoMode::StudyGuide);
    }
    reset_study_guide_view(app, id, jump_doc);
}

void bind_dojo(const AppController& app) {
    auto& dojo = ui_state_for(app).dojo;
    if (dojo.bound) return;
    dojo.bound = true;
    select_deck(app, "", DojoMode::Flashcards);
}

void draw_compact_deck_picker(AppController& app, const std::vector<StudyDeck>& decks, float width) {
    auto& dojo = ui_state_for(app).dojo;
    const auto selected = std::find_if(decks.begin(), decks.end(), [&](const StudyDeck& deck) {
        return deck.uuid == dojo.selected_deck_id;
    });
    const char* label = selected == decks.end() ? kAllDecksLabel : selected->name.c_str();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const auto& layout = LayoutContext::current();
    ImVec2 padding = ImGui::GetStyle().FramePadding;
    padding.y = std::max(padding.y, (layout.min_tap_target() - ImGui::GetFontSize()) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, padding);
    const float sync_width = std::max(layout.min_tap_target(), ImGui::CalcTextSize("同步").x + padding.x * 2.0f);

    ImGui::SetNextItemWidth(std::max(1.0f, width - spacing - sync_width));
    if (ImGui::BeginCombo("##dojo_deck_picker", label)) {
        if (accepted_tap(ImGui::Selectable("全部牌组（混合复习）###deck_", dojo.selected_deck_id.empty(), 0, ImVec2(0, layout.min_tap_target())))) {
            select_deck(app, "", DojoMode::Flashcards);
        }
        for (const auto& deck : decks) {
            const auto option = deck.name + "###deck_" + deck.uuid;
            if (accepted_tap(ImGui::Selectable(option.c_str(), deck.uuid == dojo.selected_deck_id, 0, ImVec2(0, layout.min_tap_target())))) {
                select_deck(app, deck.uuid);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    bool synced = accepted_tap(ImGui::Button("同步###dojo_sync_compact", ImVec2(sync_width, 0)));
    if (synced) app.trigger_sync_now();
    ImGui::PopStyleVar();
    if (layout.pointer == PointerMode::Mouse && ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (!app.last_toast().empty()) ImGui::SetTooltip("%s", app.last_toast().c_str());
    }
    auto* state = ImGui::GetStateStorage();
    const auto notice = ImGui::GetID("##dojo_sync_notice");
    if (synced) state->SetFloat(notice, static_cast<float>(ImGui::GetTime()) + 4.0f);
    if (layout.pointer == PointerMode::Touch && state->GetFloat(notice) > ImGui::GetTime()) {
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() * 0.04f);
        ImGui::TextWrapped("%s", app.last_toast().c_str());
    }
}

void draw_deck_rail(AppController& app, const std::vector<StudyDeck>& decks, float width, float height) {
    const auto& pal = palette();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.drawer_bg);
    ImGui::PushStyleColor(ImGuiCol_Border, pal.hairline);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0f, 16.0f});
    ImGui::BeginChild("##dojo_decks", ImVec2(width, height), ImGuiChildFlags_Borders);
    ImGui::PopStyleVar();
    const float inner = ImGui::GetContentRegionAvail().x;
    ImGui::BeginGroup();

    auto draw_deck_item = [&](const std::string& id, const char* name, CardSourceLayer layer) {
        const auto st = app.deck_repo().compute_stats(id);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float iw = inner;
        ImFont* bf = safe_font(fonts().bold);
        ImFont* sf = safe_font(fonts().small);
        const float ih = std::max(68.0f, bf->FontSize + sf->FontSize + 30.0f);
        if (accepted_tap(ImGui::InvisibleButton(("##deck_" + id).c_str(), ImVec2(iw, ih), ImGuiButtonFlags_EnableNav))) {
            select_deck(app, id);
        }
        const bool selected = ui_state_for(app).dojo.selected_deck_id == id;
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec4 bg = selected ? pal.card_hover : (hovered ? pal.card_bg : ImVec4(0, 0, 0, 0));
        dl->AddRectFilled(pos, ImVec2(pos.x + iw, pos.y + ih), ImGui::ColorConvertFloat4ToU32(bg), 10.0f);

        const ImVec4 dot_col = layer == CardSourceLayer::PersonalKb ? pal.kb_personal
                              : layer == CardSourceLayer::BuiltinKb ? pal.kb_general : pal.sem_optimal;
        dl->AddCircleFilled(ImVec2(pos.x + 14.0f, pos.y + 12.0f + bf->FontSize * 0.5f), 4.0f,
                            ImGui::ColorConvertFloat4ToU32(dot_col));

        dl->PushClipRect(pos, ImVec2(pos.x + iw - 8.0f, pos.y + ih), true);
        dl->AddText(bf, bf->FontSize, ImVec2(pos.x + 26.0f, pos.y + 12.0f),
                    ImGui::ColorConvertFloat4ToU32(selected ? pal.accent_primary : pal.ink_primary), name);
        char sub[80];
        if (deck_has_study_guide(id)) {
            std::snprintf(sub, sizeof(sub), "讲义+闪卡 · 待复习 %d · 已掌握 %d/%d",
                          st.due_cards, st.mastered_cards, st.total_cards);
        } else {
            std::snprintf(sub, sizeof(sub), "待复习 %d  ·  已掌握 %d / %d",
                          st.due_cards, st.mastered_cards, st.total_cards);
        }
        dl->AddText(sf, sf->FontSize * 0.88f, ImVec2(pos.x + 26.0f, pos.y + 18.0f + bf->FontSize),
                    ImGui::ColorConvertFloat4ToU32(pal.ink_secondary), sub);
        dl->PopClipRect();
    };

    draw_deck_item("", kAllDecksLabel, CardSourceLayer::PersonalKb);
    for (const auto& deck : decks) {
        draw_deck_item(deck.uuid, deck.name.c_str(), deck.source_layer);
    }

    ImGui::Dummy(ImVec2(0, 14.0f));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    if (accepted_tap(ImGui::Button("同步记忆进度（远端预留）", ImVec2(inner, std::max(38.0f, LayoutContext::current().min_tap_target()))))) {
        app.trigger_sync_now();
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopStyleVar();
    if (!app.last_toast().empty()) {
        ImGui::Spacing();
        ImGui::PushFont(safe_font(fonts().small));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(pal.ink_secondary, "%s", app.last_toast().c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
    }

    ImGui::EndGroup();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void draw_mode_segmented_bar(AppController& app, float avail_w, float scale) {
    auto& dojo = ui_state_for(app).dojo;
    const auto& pal = palette();
    ImFont* sf = safe_font(fonts().small);
    ImFont* bf = safe_font(fonts().bold);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const size_t n_lessons = deck_lesson_count(app, dojo.selected_deck_id);
    const auto st = app.deck_repo().compute_stats(dojo.selected_deck_id);
    char guide_lbl[64];
    char srs_lbl[64];
    std::snprintf(guide_lbl, sizeof(guide_lbl), "讲义阅读 (%zu 篇)###mode_guide", n_lessons);
    std::snprintf(srs_lbl, sizeof(srs_lbl), "闪卡复习 (%d 待复习)###mode_srs", st.due_cards);

    const float pad_x = std::min(28.0f, avail_w * 0.06f);
    const float inner_w = std::max(1.0f, avail_w - pad_x * 2.0f);
    const float track_w = std::min(inner_w, 460.0f * scale);
    const float inset = 3.0f;
    const float seg_h = std::max({34.0f, sf->FontSize + 14.0f, LayoutContext::current().min_tap_target() + 2.0f * inset});
    const float seg_w = std::max(1.0f, (track_w - inset * 2.0f) * 0.5f);

    ImGui::SetCursorPos(ImVec2(pad_x, 14.0f));
    const ImVec2 tp0 = ImGui::GetCursorScreenPos();
    const ImVec2 tp1(tp0.x + track_w, tp0.y + seg_h);
    dl->AddRectFilled(tp0, tp1, ImGui::ColorConvertFloat4ToU32(pal.rail_bg), seg_h * 0.5f);
    dl->AddRect(tp0, tp1, ImGui::ColorConvertFloat4ToU32(pal.hairline), seg_h * 0.5f, 0, 1.0f);

    auto draw_seg = [&](const char* full_id, const char* visible_text, const char* short_text, bool active, float offset_x) -> bool {
        const ImVec2 sp0(tp0.x + inset + offset_x, tp0.y + inset);
        const ImVec2 sp1(sp0.x + seg_w, tp1.y - inset);
        ImGui::SetCursorScreenPos(sp0);
        const bool clicked = accepted_tap(ImGui::InvisibleButton(full_id, ImVec2(seg_w, seg_h - inset * 2.0f),
                                                                 ImGuiButtonFlags_EnableNav));
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        if (active) {
            dl->AddRectFilled(sp0, sp1, ImGui::ColorConvertFloat4ToU32(pal.accent_primary), (seg_h - inset * 2.0f) * 0.5f);
        } else if (hov) {
            dl->AddRectFilled(sp0, sp1, ImGui::ColorConvertFloat4ToU32(pal.card_hover), (seg_h - inset * 2.0f) * 0.5f);
        }

        ImFont* lf = active ? bf : sf;
        const float fs = sf->FontSize;
        if (lf->CalcTextSizeA(fs, FLT_MAX, 0, visible_text).x + 16.0f > seg_w) visible_text = short_text;
        const ImVec2 tsz = lf->CalcTextSizeA(fs, FLT_MAX, 0.0f, visible_text);
        const float tx = sp0.x + std::max(8.0f, (seg_w - tsz.x) * 0.5f);
        const float ty = sp0.y + ((seg_h - inset * 2.0f) - fs) * 0.5f;
        const ImU32 tc = ImGui::ColorConvertFloat4ToU32(
            active ? pal.accent_ink : (hov ? pal.ink_primary : pal.ink_secondary));
        dl->PushClipRect(sp0, sp1, true);
        dl->AddText(lf, fs, ImVec2(tx, ty), tc, visible_text);
        dl->PopClipRect();
        return clicked;
    };

    const std::string_view guide_full(guide_lbl);
    const std::string_view srs_full(srs_lbl);
    const std::string guide_vis_str(guide_full.substr(0, guide_full.find("###")));
    const std::string srs_vis_str(srs_full.substr(0, srs_full.find("###")));

    if (draw_seg(guide_lbl, guide_vis_str.c_str(), "讲义阅读", get_dojo_mode(dojo) == DojoMode::StudyGuide, 0.0f)) {
        set_dojo_mode(dojo, DojoMode::StudyGuide);
        reset_study_guide_view(app, dojo.selected_deck_id);
    }
    if (draw_seg(srs_lbl, srs_vis_str.c_str(), "闪卡复习", get_dojo_mode(dojo) == DojoMode::Flashcards, seg_w)) {
        set_dojo_mode(dojo, DojoMode::Flashcards);
        dojo.card_flipped = false;
    }

    ImGui::SetCursorPos(ImVec2(pad_x, 14.0f + seg_h + 12.0f));
    ImGui::Separator();
}

void render_flashcards_pane(AppController& app, float card_w, float scale) {
    auto& dojo = ui_state_for(app).dojo;
    const auto& pal = palette();
    const float pad_x = std::min(28.0f, card_w * 0.06f);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, 22.0f));
    if (ImGui::BeginChild("##flashcard_surface", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
        const float cw = std::max(1.0f, std::floor(ImGui::GetContentRegionAvail().x) - 1.0f);
        const float ch = ImGui::GetContentRegionAvail().y;
        auto due = app.deck_repo().due_cards(dojo.selected_deck_id);

        if (due.empty()) {
            const float cx = cw * 0.5f;
            const char* done_h = "当前牌组今日已全部完成！";
            const char* done_s = "你可以切换其他牌组，或回到实战牌桌继续刷题收藏错题。";
            ImFont* hf = safe_font(fonts().heading);
            const ImVec2 hsz = hf->CalcTextSizeA(hf->FontSize, FLT_MAX, 0.0f, done_h);
            const float block_y = std::max(28.0f, ch * 0.30f);

            ImGui::SetCursorPos(ImVec2(pad_x + std::max(0.0f, cx - std::min(hsz.x, cw) * 0.5f), block_y));
            ImGui::PushFont(hf);
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(pal.sem_optimal, "%s", done_h);
            ImGui::PopTextWrapPos();
            ImGui::PopFont();

            const ImVec2 ssz = ImGui::CalcTextSize(done_s);
            ImGui::SetCursorPos(ImVec2(pad_x + std::max(0.0f, cx - std::min(ssz.x, cw) * 0.5f),
                                      block_y + hsz.y + 14.0f));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(pal.ink_secondary, "%s", done_s);
            ImGui::PopTextWrapPos();

            if (deck_has_study_guide(dojo.selected_deck_id)) {
                const float bw = std::min(cw, 210.0f * scale);
                const float bh = std::max(42.0f, LayoutContext::current().min_tap_target());
                ImGui::SetCursorPos(ImVec2(pad_x + std::max(0.0f, cx - bw * 0.5f),
                                          ImGui::GetCursorPosY() + 20.0f));
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
                ImGui::PushStyleColor(ImGuiCol_Button, pal.card_bg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.card_hover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.card_active);
                ImGui::PushStyleColor(ImGuiCol_Text, pal.ink_primary);
                if (accepted_tap(ImGui::Button("阅读本组讲义 →###empty_open_guide", ImVec2(bw, bh)))) {
                    set_dojo_mode(dojo, DojoMode::StudyGuide);
                    reset_study_guide_view(app, dojo.selected_deck_id);
                }
                if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::PopStyleColor(4);
                ImGui::PopStyleVar();
            }
        } else {
            const auto& card = due.front();
            const auto prog = app.deck_repo().get_progress(card.uuid);
            const float fc_w = std::min(cw, 760.0f * scale);
            const float fc_offset = std::max(0.0f, (cw - fc_w) * 0.5f);
            if (fc_offset > 1.0f) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + fc_offset);

            ImGui::BeginGroup();

            // Top source badge + queue progress + link to source study guide
            const ImVec4 s_col = (card.source_layer == CardSourceLayer::PersonalKb)
                                     ? pal.kb_personal
                                     : (card.source_layer == CardSourceLayer::BuiltinKb ? pal.kb_general : pal.sem_optimal);
            const char* s_lbl = (card.source_layer == CardSourceLayer::PersonalKb)
                                    ? "[雀理手札]"
                                    : (card.source_layer == CardSourceLayer::BuiltinKb
                                           ? (card.deck_id == "deck_builtin_beginner" ? "[新手入门 · 内置]"
                                                                                      : "[通用进阶 · 知识库]")
                                           : "[我的实战错题本]");
            draw_pill_badge(s_lbl, s_col, 0.18f);
            ImGui::SameLine(0.0f, 10.0f);
            ImFont* sf = safe_font(fonts().small);
            char meta_buf[192];
            std::snprintf(meta_buf, sizeof(meta_buf), "%s   ·   待复习剩余 %zu 张",
                          card.source_doc.c_str(), due.size());
            ImGui::PushFont(sf);
            ImGui::AlignTextToFramePadding();
            ImGui::PushTextWrapPos(pad_x + fc_offset + fc_w);
            ImGui::TextColored(pal.ink_secondary, "%s", meta_buf);
            ImGui::PopTextWrapPos();
            ImGui::PopFont();

            if (!card.source_doc.empty() && deck_has_study_guide(card.deck_id)) {
                const char* link_vis = "查看原文讲义 →";
                const float link_w = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, link_vis).x + 22.0f;
                const float link_h = std::max(LayoutContext::current().min_tap_target(), sf->FontSize + 10.0f);
                const float cur_end = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
                const float right_edge = pad_x + fc_offset + fc_w;
                if (cur_end + 12.0f + link_w <= right_edge) {
                    ImGui::SameLine(0.0f, right_edge - cur_end - link_w);
                } else {
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                }

                ImGui::PushFont(sf);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, link_h * 0.5f);
                ImGui::PushStyleColor(ImGuiCol_Button, pal.card_bg);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.card_hover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.card_active);
                ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_primary);
                if (accepted_tap(ImGui::Button("查看原文讲义 →###open_source_guide", ImVec2(link_w, link_h)))) {
                    select_deck(app, card.deck_id, DojoMode::StudyGuide, card.source_doc);
                }
                if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::PopStyleColor(4);
                ImGui::PopStyleVar();
                ImGui::PopFont();
            }

            ImGui::Dummy(ImVec2(0, 14.0f));
            ImGui::PushFont(safe_font(fonts().heading));
            ImGui::PushTextWrapPos(pad_x + fc_offset + fc_w);
            ImGui::TextColored(pal.ink_primary, "%s", card.title.c_str());
            ImGui::PopTextWrapPos();
            ImGui::PopFont();

            ImGui::Dummy(ImVec2(0, 10.0f));
            ImGui::PushTextWrapPos(pad_x + fc_offset + fc_w);
            ImGui::TextColored(pal.ink_secondary, "%s", card.question.c_str());
            ImGui::PopTextWrapPos();

            // Vector Mahjong Hand rendered cleanly on flashcard front!
            if (!card.hand_code.empty()) {
                if (auto parsed = parse_hand(card.hand_code); parsed.has_value()) {
                    ImGui::Dummy(ImVec2(0, 18.0f));
                    const float tw = std::min(46.0f * scale, std::max(24.0f, (fc_w - 24.0f) / 14.0f));
                    const int max_row = std::max(1, static_cast<int>((fc_w + 3.0f) / (tw + 3.0f)));
                    draw_tile_strip("fc_front", parsed->to_sorted_tiles(), tw, tw * 1.40f, card.void_suit, max_row);
                }
            } else {
                auto q_samples = extract_tile_samples(card.question, false);
                if (!q_samples.empty()) {
                    ImGui::Dummy(ImVec2(0, 16.0f));
                    const float tw = std::min(38.0f * scale, std::max(22.0f, fc_w - 16.0f));
                    const int max_row = std::max(1, static_cast<int>((fc_w + 3.0f) / (tw + 3.0f)));
                    for (size_t k = 0; k < q_samples.size(); ++k) {
                        if (k > 0) ImGui::Dummy(ImVec2(0, 8.0f));
                        const std::string pfx = "fc_q_" + std::to_string(k);
                        draw_tile_strip(pfx.c_str(), q_samples[k].tiles, tw, tw * 1.40f, Suit::None, max_row);
                    }
                }
            }

            ImGui::Dummy(ImVec2(0, 22.0f));

            // Keyboard shortcuts when in dojo
            const auto& ov = ui_state_for(app).overlays;
            if (!ov.settings_open && !ov.pause_menu_open && !ov.ruleset_picker_open) {
                if (!dojo.card_flipped && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
                    dojo.card_flipped = true;
                } else if (dojo.card_flipped) {
                    if (ImGui::IsKeyPressed(ImGuiKey_1, false)) { app.grade_memory_card(card.uuid, ReviewGrade::Again); dojo.card_flipped = false; }
                    else if (ImGui::IsKeyPressed(ImGuiKey_2, false)) { app.grade_memory_card(card.uuid, ReviewGrade::Hard); dojo.card_flipped = false; }
                    else if (ImGui::IsKeyPressed(ImGuiKey_3, false)) { app.grade_memory_card(card.uuid, ReviewGrade::Good); dojo.card_flipped = false; }
                    else if (ImGui::IsKeyPressed(ImGuiKey_4, false)) { app.grade_memory_card(card.uuid, ReviewGrade::Easy); dojo.card_flipped = false; }
                }
            }

            if (!dojo.card_flipped) {
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
                ImGui::PushStyleColor(ImGuiCol_Button, pal.accent_primary);
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.accent_hover);
                ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.accent_active);
                ImGui::PushStyleColor(ImGuiCol_Text, pal.accent_ink);
                const auto& layout = LayoutContext::current();
                const char* label = layout.show_shortcuts() ? "显示答案 (Space)" : "显示答案";
                if (accepted_tap(ImGui::Button(label, ImVec2(std::min(fc_w, 220.0f * scale), std::max(44.0f, layout.min_tap_target()))))) {
                    dojo.card_flipped = true;
                }
                if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::PopStyleColor(4);
                ImGui::PopStyleVar();
            } else {
                ImGui::Dummy({fc_w, 1.0f});
                const auto rule_end = ImGui::GetItemRectMax();
                ImGui::GetWindowDrawList()->AddLine({rule_end.x - fc_w, rule_end.y}, rule_end, ImGui::GetColorU32(pal.hairline));
                ImGui::Dummy(ImVec2(0, 14.0f));

                if (!card.answer_tiles.empty()) {
                    auto ans_list = parse_tile_list(card.answer_tiles);
                    if (!ans_list.empty()) {
                        ImGui::PushFont(safe_font(fonts().bold));
                        ImGui::TextColored(pal.sem_optimal, "核心牌解：");
                        ImGui::PopFont();
                        ImGui::Spacing();
                        const float tw = std::min(38.0f * scale, std::max(22.0f, fc_w - 16.0f));
                        const int max_row = std::max(1, static_cast<int>((fc_w + 3.0f) / (tw + 3.0f)));
                        draw_tile_strip("fc_ans", ans_list, tw, tw * 1.40f, Suit::None, max_row);
                        ImGui::Dummy(ImVec2(0, 12.0f));
                    }
                }

                ImGui::PushTextWrapPos(pad_x + fc_offset + fc_w);
                ImGui::TextColored(pal.ink_primary, "%s", card.answer_text.c_str());
                ImGui::PopTextWrapPos();

                // 4 SM-2 Grading Buttons with live next-interval preview (responsive 4x1 or 2x2)
                ImGui::Dummy(ImVec2(0, 22.0f));
                struct GradeBtn { ReviewGrade g; const char* key; const char* name; ImVec4 col; ImVec4 bg; };
                const GradeBtn btns[4] = {
                    {ReviewGrade::Again, "1", "忘记", pal.sem_danger,     pal.sem_danger_bg},
                    {ReviewGrade::Hard,  "2", "模糊", pal.sem_flaw,       pal.sem_flaw_bg},
                    {ReviewGrade::Good,  "3", "记住", pal.sem_acceptable, pal.sem_accept_bg},
                    {ReviewGrade::Easy,  "4", "熟练", pal.sem_optimal,    pal.sem_optimal_bg}
                };
                const bool two_by_two = fc_w < 520.0f * scale;
                const float gbw = two_by_two ? std::max(1.0f, (fc_w - 10.0f) * 0.5f)
                                             : std::max(1.0f, (fc_w - 30.0f) / 4.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
                for (int i = 0; i < 4; ++i) {
                    if (two_by_two) {
                        if (i == 2) ImGui::Dummy(ImVec2(0, 8.0f));
                        else if (i == 1 || i == 3) ImGui::SameLine(0.0f, 10.0f);
                    } else if (i > 0) {
                        ImGui::SameLine(0.0f, 10.0f);
                    }
                    const auto& layout = LayoutContext::current();
                    const std::string prefix = layout.show_shortcuts() ? std::string(btns[i].key) + " " : "";
                    const std::string lbl = prefix + btns[i].name + " (" +
                                            SrsScheduler::preview_interval_label(prog, btns[i].g) + ")";
                    ImGui::PushStyleColor(ImGuiCol_Button, btns[i].bg);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.card_hover);
                    ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.card_active);
                    ImGui::PushStyleColor(ImGuiCol_Text, btns[i].col);
                    if (accepted_tap(ImGui::Button(lbl.c_str(), ImVec2(gbw, std::max(44.0f, layout.min_tap_target()))))) {
                        app.grade_memory_card(card.uuid, btns[i].g);
                        dojo.card_flipped = false;
                    }
                    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::PopStyleColor(4);
                }
                ImGui::PopStyleVar();
            }

            ImGui::EndGroup();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

} // namespace

void open_memory_dojo_view(AppController& app) {
    select_deck(app, "", DojoMode::Flashcards);
    app.set_scene(AppScene::MemoryDojo);
}

void open_beginner_course_view(AppController& app) {
    select_deck(app, "deck_builtin_beginner", DojoMode::StudyGuide);
    app.set_scene(AppScene::MemoryDojo);
}

void render_memory_dojo_view(AppController& app) {
    bind_dojo(app);
    const auto& pal = palette();
    const ImVec2 total = ImGui::GetContentRegionAvail();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Keep the title clear of the two controls as the window or font scale changes.
    const float edge = 20.0f;
    const float header_y = 16.0f;
    ImFont* small_font = safe_font(fonts().small);
    ImFont* heading_font = safe_font(fonts().heading);
    const float back_width = std::max(112.0f, small_font->FontSize * 6.6f);
    const float tap = LayoutContext::current().min_tap_target();
    const float back_height = std::max({36.0f, small_font->FontSize * 2.0f, tap});
    const ImVec2 gear(std::max(36.0f, tap), tap);
    const float settings_x = total.x - edge - gear.x;
    const char* title = "记忆牌组 · 讲义与闪卡";
    const float title_width = heading_font->CalcTextSizeA(heading_font->FontSize, FLT_MAX, 0.0f, title).x;
    const float inline_title_x = edge + back_width + 16.0f;
    const bool inline_title = inline_title_x + title_width + 12.0f <= settings_x;
    const float title_y = inline_title ? header_y + (back_height - heading_font->FontSize) * 0.5f
                                       : header_y + back_height + 10.0f;

    ImGui::SetCursorPos(ImVec2(edge, header_y));
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (accepted_tap(ImGui::InvisibleButton("##dojo_back", ImVec2(back_width, back_height)))) {
            auto& dojo = ui_state_for(app).dojo;
            dojo.card_flipped = false;
            reset_study_guide_view(app, dojo.selected_deck_id);
            app.set_scene(AppScene::HomeLobby);
        }
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        dl->AddRectFilled(p, ImVec2(p.x + back_width, p.y + back_height),
                          ImGui::ColorConvertFloat4ToU32(hov ? pal.felt_hud_hover : pal.felt_hud_bg),
                          back_height * 0.5f);
        const ImU32 ic = ImGui::ColorConvertFloat4ToU32(hov ? pal.felt_text_main : pal.felt_text_muted);
        draw_icon_back(dl, ImVec2(p.x + 18.0f, p.y + back_height * 0.5f), 11.0f, ic);
        dl->AddText(small_font, small_font->FontSize,
                    ImVec2(p.x + 32.0f, p.y + (back_height - small_font->FontSize) * 0.5f), ic, "返回大厅");
    }

    ImGui::SetCursorPos(ImVec2(inline_title ? inline_title_x : edge, title_y));
    ImGui::PushFont(heading_font);
    ImGui::PushTextWrapPos(total.x - edge);
    ImGui::TextColored(pal.felt_text_main, "%s", title);
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    const float title_bottom = ImGui::GetCursorPosY();

    ImGui::SetCursorPos(ImVec2(settings_x, header_y));
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        if (accepted_tap(ImGui::InvisibleButton("##dojo_cfg", gear))) ui_state_for(app).overlays.settings_open = true;
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        draw_icon_gear(dl, ImVec2(p.x + gear.x * 0.5f, p.y + gear.y * 0.5f), 7.5f,
                       ImGui::ColorConvertFloat4ToU32(hov ? pal.felt_text_main : pal.felt_text_muted));
    }

    const float s = std::clamp(ui_scale(), 1.0f, 1.35f);
    const float body_y = std::max({66.0f, header_y + back_height + 14.0f,
                                   title_bottom + 4.0f});
    const float body_h = std::max(1.0f, total.y - body_y - 16.0f);
    const float left_w = std::clamp(295.0f * s, 280.0f, 385.0f);
    const bool compact = total.x < left_w + 58.0f + ImGui::GetFontSize() * 26.0f;
    const auto decks = app.deck_repo().list_decks();

    float stage_x = edge;
    float stage_y = body_y;
    ImGui::SetCursorPos(ImVec2(edge, body_y));
    if (compact) {
        draw_compact_deck_picker(app, decks, total.x - edge * 2.0f);
        stage_y = ImGui::GetCursorPosY() + 8.0f;
    } else {
        draw_deck_rail(app, decks, left_w, body_h);
        stage_x = left_w + 38.0f;
    }

    const float stage_w = std::max(1.0f, total.x - stage_x - edge);
    const float stage_h = std::max(1.0f, total.y - stage_y - 16.0f);
    ImGui::SetCursorPos(ImVec2(stage_x, stage_y));
    if (!ImGui::BeginChild("##dojo_stage", ImVec2(stage_w, stage_h), false,
                           ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::EndChild();
        return;
    }

    // Unified centered floating rounded card across BOTH Study Guide and Flashcards modes.
    const float card_w = compact ? stage_w : std::min(std::max(1.0f, stage_w - 24.0f), 900.0f * s);
    const float card_h = compact ? stage_h : std::max(1.0f, stage_h - 10.0f);
    const float card_x = std::max(0.0f, (stage_w - card_w) * 0.5f);
    ImGui::SetCursorPos(ImVec2(card_x, compact ? 0.0f : 4.0f));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.drawer_bg);
    ImGui::PushStyleColor(ImGuiCol_Border, pal.hairline);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    if (ImGui::BeginChild("##dojo_card", ImVec2(card_w, card_h),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        auto& dojo = ui_state_for(app).dojo;
        const bool has_guide = deck_has_study_guide(dojo.selected_deck_id);
        if (has_guide) {
            draw_mode_segmented_bar(app, card_w, s);
        }

        if (has_guide && get_dojo_mode(dojo) == DojoMode::StudyGuide) {
            render_study_guide_content(app, dojo.selected_deck_id, [&]() {
                set_dojo_mode(dojo, DojoMode::Flashcards);
                dojo.card_flipped = false;
            });
        } else {
            render_flashcards_pane(app, card_w, s);
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    ImGui::EndChild();
}

} // namespace mt::ui
