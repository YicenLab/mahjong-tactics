#include "ui/beginner_course_view.hpp"
#include "ui/beginner_course_internal.hpp"

#include "app/app_controller.hpp"
#include "coach/beginner_course.hpp"
#include "sync/srs_scheduler.hpp"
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
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mt::ui {

namespace {

using course_detail::draw_tile_samples_tray;
using course_detail::draw_topic;
using course_detail::heading;
using course_detail::primary_action;
using course_detail::safe_font;
using course_detail::secondary_action;
using course_detail::styled_button;
using course_detail::wrapped_text;

void ensure_cache(const AppController& app, StudyGuideUiState& guide) {
    if (guide.generation != app.kb_generation()) {
        std::unordered_map<std::string, std::string> prev_files;
        for (const auto& [did, lessons] : guide.lessons_by_deck) {
            auto it = guide.selected_by_deck.find(did);
            if (it != guide.selected_by_deck.end() && it->second < lessons.size()) {
                prev_files[did] = lessons[it->second].source_file;
            }
        }
        guide.lessons_by_deck.clear();
        guide.selected_by_deck.clear();
        for (const auto& [did, file] : prev_files) {
            auto& rebuilt = guide.lessons_by_deck[did] = build_deck_lessons(app.knowledge_base(), did);
            size_t idx = 0;
            for (size_t i = 0; i < rebuilt.size(); ++i) {
                if (rebuilt[i].source_file == file) {
                    idx = i;
                    break;
                }
            }
            guide.selected_by_deck[did] = idx;
        }
        guide.quiz.start(0);
        guide.generation = app.kb_generation();
    }
}

const std::vector<BeginnerLesson>& get_deck_lessons(const AppController& app, const std::string& deck_id) {
    auto& guide = ui_state_for(app).study_guide;
    ensure_cache(app, guide);
    auto it = guide.lessons_by_deck.find(deck_id);
    if (it == guide.lessons_by_deck.end()) {
        it = guide.lessons_by_deck.emplace(deck_id, build_deck_lessons(app.knowledge_base(), deck_id)).first;
    }
    size_t& sel = guide.selected_by_deck[deck_id];
    if (sel >= it->second.size()) sel = 0;
    return it->second;
}

size_t lesson_practiced_count(const AppController& app, const BeginnerLesson& lesson) {
    size_t practiced = 0;
    for (const auto& card : lesson.flashcards) {
        const auto prog = app.deck_repo().get_progress(card.uuid);
        if (prog.repetitions > 0) ++practiced;
    }
    return practiced;
}

std::string to_chinese_numeral(size_t n) {
    static constexpr const char* kDigits[] = {"", "一", "二", "三", "四", "五", "六", "七", "八", "九"};
    if (n == 0 || n >= 100) return std::to_string(n);
    if (n < 10) return kDigits[n];
    const size_t tens = n / 10;
    const size_t ones = n % 10;
    std::string out;
    if (tens > 1) out += kDigits[tens];
    out += "十";
    if (ones > 0) out += kDigits[ones];
    return out;
}

bool title_has_own_number(std::string_view title) {
    if (title == "速记导览") return true;
    if (title.rfind("第", 0) == 0) return true;
    // ASCII numeric prefix like "1. " / "01 " / "1、"
    size_t digit_end = 0;
    while (digit_end < title.size() && title[digit_end] >= '0' && title[digit_end] <= '9') ++digit_end;
    if (digit_end > 0 && digit_end < title.size()) {
        const std::string_view rest = title.substr(digit_end);
        if (rest.front() == '.' || rest.front() == ' ' || rest.rfind("、", 0) == 0) return true;
    }
    // Chinese numeral prefix like "一、" / "十一、"
    static constexpr std::string_view kCnDigits[] = {"一", "二", "三", "四", "五", "六", "七", "八", "九", "十"};
    size_t pos = 0;
    while (pos < title.size()) {
        bool matched = false;
        for (const auto d : kCnDigits) {
            if (title.compare(pos, d.size(), d) == 0) {
                pos += d.size();
                matched = true;
                break;
            }
        }
        if (!matched) break;
    }
    return pos > 0 && title.compare(pos, 3, "、") == 0;
}

std::string format_lesson_pill_label(const std::vector<BeginnerLesson>& lessons, size_t index) {
    const std::string& title = lessons[index].title;
    if (title_has_own_number(title)) return title;
    size_t seq = 0;
    for (size_t i = 0; i <= index; ++i) {
        if (lessons[i].title != "速记导览") ++seq;
    }
    return to_chinese_numeral(seq) + "、" + title;
}

void draw_lesson_step_bar(const AppController& app,
                          const std::string& deck_id,
                          const std::vector<BeginnerLesson>& lessons,
                          size_t& selected,
                          float avail_w) {
    const auto& pal = palette();
    ImFont* sf = safe_font(fonts().small);
    ImFont* bf = safe_font(fonts().bold);
    const auto& layout = LayoutContext::current();
    const float pill_h = std::max(layout.min_tap_target(), sf->FontSize + 10.0f);
    // Several decks have dozens of chapters. Don't spend the whole phone viewport on navigation.
    if (layout.compact() && (layout.pointer == PointerMode::Touch || lessons.size() > 6 ||
                             layout.viewport == ViewportClass::CompactLandscape)) {
        const auto& lesson = lessons[selected];
        const std::string label = std::to_string(selected + 1) + " / " + std::to_string(lessons.size()) + " · " + lesson.title;
        ImVec2 padding = ImGui::GetStyle().FramePadding;
        padding.y = std::max(padding.y, (pill_h - ImGui::GetFontSize()) * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, padding);
        ImGui::SetNextItemWidth(avail_w);
        if (ImGui::BeginCombo("##lesson_picker", label.c_str())) {
            for (size_t i = 0; i < lessons.size(); ++i) {
                const std::string item = format_lesson_pill_label(lessons, i) + "###lesson_item_" + std::to_string(i);
                if (accepted_tap(ImGui::Selectable(item.c_str(), i == selected, 0, ImVec2(0, pill_h)))) selected = i;
                if (i == selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopStyleVar();
        return;
    }
    const float gap_x = 7.0f;
    const float gap_y = 6.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    float line_x = 0.0f;
    size_t total_cards = 0;
    size_t total_practiced = 0;

    for (size_t i = 0; i < lessons.size(); ++i) {
        const auto& lesson = lessons[i];
        const size_t practiced = lesson_practiced_count(app, lesson);
        const bool completed = !lesson.flashcards.empty() && practiced >= lesson.flashcards.size();
        total_cards += lesson.flashcards.size();
        total_practiced += practiced;

        const bool active = (i == selected);
        const std::string label = format_lesson_pill_label(lessons, i);
        ImFont* lf = active ? bf : sf;
        const float font_sz = sf->FontSize;
        const float text_w = lf->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, label.c_str()).x;
        const float check_extra = completed ? 18.0f : 0.0f;
        const float pill_w = std::min(avail_w, text_w + 24.0f + check_extra);

        if (i > 0 && line_x + gap_x + pill_w <= avail_w) {
            ImGui::SameLine(0.0f, gap_x);
            line_x += gap_x + pill_w;
        } else {
            if (i > 0) ImGui::Dummy(ImVec2(0.0f, gap_y * 0.3f));
            line_x = pill_w;
        }

        const ImVec2 p = ImGui::GetCursorScreenPos();
        const std::string uid = "##lesson_pill_" + std::to_string(i);
        if (accepted_tap(ImGui::InvisibleButton(uid.c_str(), ImVec2(pill_w, pill_h), ImGuiButtonFlags_EnableNav))) {
            selected = i;
        }
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        const ImVec4 bg = active ? pal.accent_primary : (hov ? pal.card_hover : pal.card_bg);
        dl->AddRectFilled(p, ImVec2(p.x + pill_w, p.y + pill_h), ImGui::ColorConvertFloat4ToU32(bg), pill_h * 0.5f);
        if (!active) {
            dl->AddRect(p, ImVec2(p.x + pill_w, p.y + pill_h), ImGui::ColorConvertFloat4ToU32(pal.hairline),
                        pill_h * 0.5f, 0, 1.0f);
        }

        const ImU32 text_col = ImGui::ColorConvertFloat4ToU32(
            active ? pal.accent_ink : (hov ? pal.ink_primary : pal.ink_secondary));
        dl->PushClipRect(p, ImVec2(p.x + pill_w - 6.0f, p.y + pill_h), true);
        dl->AddText(lf, font_sz, ImVec2(p.x + 12.0f, p.y + (pill_h - font_sz) * 0.5f), text_col, label.c_str());
        if (completed) {
            const ImU32 chk_col = ImGui::ColorConvertFloat4ToU32(active ? pal.accent_ink : pal.sem_optimal);
            draw_icon_check(dl, ImVec2(p.x + pill_w - 14.0f, p.y + pill_h * 0.5f), 5.2f, chk_col);
        }
        dl->PopClipRect();
    }

    if (total_cards > 0) {
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        const char* prog_label = (deck_id == "deck_builtin_beginner") ? "课程掌握进度" : "本组讲义掌握进度";
        ImGui::PushFont(sf);
        ImGui::TextColored(pal.ink_secondary, "%s %zu / %zu 题", prog_label, total_practiced, total_cards);
        ImGui::PopFont();
        const float ratio = static_cast<float>(total_practiced) / static_cast<float>(total_cards);
        const ImVec2 bar_p0 = ImGui::GetCursorScreenPos();
        const float bar_h = 4.0f;
        ImGui::Dummy(ImVec2(avail_w, bar_h));
        dl->AddRectFilled(bar_p0, ImVec2(bar_p0.x + avail_w, bar_p0.y + bar_h),
                          ImGui::ColorConvertFloat4ToU32(pal.card_bg), 2.0f);
        if (ratio > 0.0f) {
            const ImVec4 fill_col = (total_practiced >= total_cards) ? pal.sem_optimal : pal.accent_primary;
            dl->AddRectFilled(bar_p0, ImVec2(bar_p0.x + avail_w * std::clamp(ratio, 0.0f, 1.0f), bar_p0.y + bar_h),
                              ImGui::ColorConvertFloat4ToU32(fill_col), 2.0f);
        }
    }
}

// A separate scroll panel for each deck + chapter preserves its exact reading position across quiz & mode switches.
void draw_lesson(AppController& app,
                 const std::string& deck_id,
                 const std::vector<BeginnerLesson>& lessons,
                 size_t& selected,
                 float gap,
                 const std::function<void()>& on_switch_to_srs) {
    const auto& pal = palette();
    const auto& lesson = lessons[selected];
    const size_t practiced = lesson_practiced_count(app, lesson);
    const float s = std::clamp(ui_scale(), 1.0f, 1.35f);
    const std::string scroll_id = deck_id + "::" + lesson.source_file;
    const bool is_beginner = (deck_id == "deck_builtin_beginner");

    ImGui::PushID(scroll_id.c_str());
    const float pad_x = std::min(28.0f, ImGui::GetContentRegionAvail().x * 0.06f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, gap * 1.4f));
    if (ImGui::BeginChild("##theory", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        heading(lesson.title, fonts().heading, pal.ink_primary);
        if (!lesson.flashcards.empty()) {
            ImGui::PushFont(safe_font(fonts().small));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(practiced >= lesson.flashcards.size() ? pal.sem_optimal : pal.ink_secondary,
                               "第 %zu / %zu %s   ·   本篇自测已掌握 %zu / %zu 题",
                               selected + 1, lessons.size(), is_beginner ? "课" : "篇",
                               practiced, lesson.flashcards.size());
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0.0f, gap * 1.1f));

        for (size_t i = 0; i < lesson.topics.size(); ++i) {
            if (i != 0) {
                ImGui::Dummy(ImVec2(0.0f, gap * 0.8f));
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0.0f, gap * 1.2f));
            }
            ImGui::PushID(static_cast<int>(i));
            draw_topic(lesson.topics[i], gap);
            ImGui::PopID();
        }

        ImGui::Dummy(ImVec2(0.0f, gap));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, gap * 1.2f));

        const float btn_h = std::max(42.0f, safe_font(fonts().body)->FontSize * 2.1f);
        const float avail = ImGui::GetContentRegionAvail().x;
        const bool stack_actions = avail < 340.0f * s;
        const float primary_w = stack_actions ? avail : std::min(180.0f * s, avail * 0.45f);
        const float secondary_w = stack_actions ? avail : std::min(196.0f * s, avail * 0.48f);

        ImGui::BeginDisabled(lesson.flashcards.empty());
        if (primary_action("本课自测", ImVec2(primary_w, btn_h))) {
            auto& guide = ui_state_for(app).study_guide;
            guide.quiz.start(lesson.flashcards.size());
            guide.reset_quiz_scroll = true;
        }
        ImGui::EndDisabled();

        if (!stack_actions) ImGui::SameLine(0.0f, 12.0f);
        else ImGui::Dummy(ImVec2(0.0f, 8.0f));

        if (selected + 1 < lessons.size()) {
            const char* next_lbl = is_beginner ? "下一课 →" : "下一篇 →";
            if (secondary_action(next_lbl, ImVec2(secondary_w, btn_h))) {
                ++selected;
            }
        } else if (is_beginner) {
            if (secondary_action("开始实战练习 →", ImVec2(secondary_w, btn_h))) {
                app.start_drill(DrillMode::RandomMatch, PhaseFilter::Any, false);
            }
        } else if (on_switch_to_srs) {
            if (secondary_action("进入整组闪卡复习 →", ImVec2(secondary_w, btn_h))) {
                on_switch_to_srs();
            }
        }

        if (lesson.flashcards.empty()) {
            ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));
            wrapped_text("本篇暂无闪卡。", pal.ink_secondary);
        }
        ImGui::Dummy(ImVec2(0.0f, gap));
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

void draw_quiz(AppController& app,
               const std::string& deck_id,
               const std::vector<BeginnerLesson>& lessons,
               size_t& selected,
               float gap,
               const std::function<void()>& on_switch_to_srs) {
    auto& ui = ui_state_for(app);
    auto& guide = ui.study_guide;
    const auto& ov = ui.overlays;
    const auto& pal = palette();
    const auto& lesson = lessons[selected];
    const float s = std::clamp(ui_scale(), 1.0f, 1.35f);
    const bool is_beginner = (deck_id == "deck_builtin_beginner");
    if (std::exchange(guide.reset_quiz_scroll, false)) ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));

    const float pad_x = std::min(28.0f, ImGui::GetContentRegionAvail().x * 0.06f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, gap * 1.4f));
    if (ImGui::BeginChild("##lesson_quiz", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float btn_h = std::max(44.0f, safe_font(fonts().body)->FontSize * 2.2f);

        if (guide.quiz.complete()) {
            const auto total = guide.quiz.total();
            const auto correct = guide.quiz.correct();
            const bool all_good = (correct == total && total > 0);

            ImGui::Dummy(ImVec2(0.0f, gap * 1.5f));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 icon_p = ImGui::GetCursorScreenPos();
            const float icon_r = 14.0f;
            ImGui::Dummy(ImVec2(icon_r * 2.0f, icon_r * 2.0f));
            const ImVec4 badge_col = all_good ? pal.sem_optimal : pal.accent_primary;
            ImVec4 circle_bg = badge_col;
            circle_bg.w = 0.18f;
            const ImVec2 center(icon_p.x + icon_r, icon_p.y + icon_r);
            dl->AddCircleFilled(center, icon_r, ImGui::ColorConvertFloat4ToU32(circle_bg), 24);
            draw_icon_check(dl, center, 7.5f, ImGui::ColorConvertFloat4ToU32(badge_col));

            ImGui::Dummy(ImVec2(0.0f, gap));
            heading("本课自测完成", fonts().heading, badge_col);
            ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));

            const std::string score_buf = "答对 " + std::to_string(correct) + " / " + std::to_string(total) +
                                          " 题   ·   已同步至记忆牌组复习计划";
            wrapped_text(score_buf, pal.ink_secondary);

            ImGui::Dummy(ImVec2(0.0f, gap * 2.0f));
            const bool stack = avail < 380.0f * s;
            const float w1 = stack ? avail : std::min(200.0f * s, avail * 0.48f);
            const float w2 = stack ? avail : std::min(150.0f * s, avail * 0.35f);

            if (selected + 1 < lessons.size()) {
                const char* next_lbl = is_beginner ? "进入下一课 →" : "进入下一篇 →";
                if (primary_action(next_lbl, ImVec2(w1, btn_h))) {
                    ++selected;
                    guide.quiz.start(0);
                }
            } else if (is_beginner) {
                if (primary_action("开始实战练习 →", ImVec2(w1, btn_h))) {
                    guide.quiz.start(0);
                    app.start_drill(DrillMode::RandomMatch, PhaseFilter::Any, false);
                }
            } else if (on_switch_to_srs) {
                if (primary_action("进入整组闪卡复习 →", ImVec2(w1, btn_h))) {
                    guide.quiz.start(0);
                    on_switch_to_srs();
                }
            }

            if (!stack) ImGui::SameLine(0.0f, 12.0f);
            else ImGui::Dummy(ImVec2(0.0f, 8.0f));

            if (secondary_action("重测本课", ImVec2(w2, btn_h))) {
                guide.quiz.start(lesson.flashcards.size());
                guide.reset_quiz_scroll = true;
            }
        } else {
            const size_t idx = guide.quiz.answered();
            const auto& card = lesson.flashcards[idx];
            const auto prog = app.deck_repo().get_progress(card.uuid);

            heading(card.question, fonts().heading, pal.ink_primary);

            if (!card.hand_code.empty()) {
                if (auto parsed = parse_hand(card.hand_code); parsed.has_value()) {
                    ImGui::Dummy(ImVec2(0.0f, gap));
                    const float tw = std::min(40.0f * s, std::max(22.0f, (avail - 24.0f) / 14.0f));
                    const int max_row = std::max(1, static_cast<int>((avail + 3.0f) / (tw + 3.0f)));
                    draw_tile_strip("quiz_hand", parsed->to_sorted_tiles(), tw, tw * 1.40f, card.void_suit, max_row);
                }
            } else if (idx < lesson.flashcard_tile_samples.size() && !lesson.flashcard_tile_samples[idx].empty()) {
                ImGui::Dummy(ImVec2(0.0f, gap));
                draw_tile_samples_tray("quiz_samples", lesson.flashcard_tile_samples[idx], avail, 36.0f * s, 50.0f * s);
            }

            ImGui::Dummy(ImVec2(0.0f, gap * 1.6f));

            const bool shortcuts_allowed = !ov.settings_open && !ov.pause_menu_open && !ov.ruleset_picker_open;

            if (guide.quiz.revealed()) {
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0.0f, gap * 1.2f));

                if (!card.answer_tiles.empty()) {
                    auto ans_tiles = parse_tile_list(card.answer_tiles);
                    if (!ans_tiles.empty()) {
                        ImGui::PushFont(safe_font(fonts().bold));
                        ImGui::TextColored(pal.sem_optimal, "参考牌例：");
                        ImGui::PopFont();
                        ImGui::Dummy(ImVec2(0.0f, 4.0f));
                        const float tw = std::min(36.0f * s, std::max(22.0f, avail - 12.0f));
                        const int max_row = std::max(1, static_cast<int>((avail + 3.0f) / (tw + 3.0f)));
                        draw_tile_strip("quiz_ans", ans_tiles, tw, tw * 1.40f, Suit::None, max_row);
                        ImGui::Dummy(ImVec2(0.0f, gap));
                    }
                }

                wrapped_text(card.answer_text, pal.ink_primary);
                ImGui::Dummy(ImVec2(0.0f, gap * 1.8f));

                const bool keys = LayoutContext::current().show_shortcuts();
                const std::string again_lbl = std::string(keys ? "1 还不熟 (" : "还不熟 (") +
                    SrsScheduler::preview_interval_label(prog, ReviewGrade::Again) + ")###quiz_again";
                const std::string good_lbl = std::string(keys ? "2 已掌握 (" : "已掌握 (") +
                    SrsScheduler::preview_interval_label(prog, ReviewGrade::Good) + ")###quiz_good";

                const bool stack_btns = avail < 360.0f * s;
                const float bw = stack_btns ? avail : (avail - 12.0f) * 0.5f;

                bool chose_again = styled_button(again_lbl.c_str(), ImVec2(bw, btn_h),
                                                 pal.sem_flaw_bg, pal.card_hover, pal.card_active, pal.sem_flaw);
                if (!stack_btns) ImGui::SameLine(0.0f, 12.0f);
                else ImGui::Dummy(ImVec2(0.0f, 8.0f));
                bool chose_good = styled_button(good_lbl.c_str(), ImVec2(bw, btn_h),
                                                pal.sem_optimal_bg, pal.card_hover, pal.card_active, pal.sem_optimal);

                if (shortcuts_allowed) {
                    if (ImGui::IsKeyPressed(ImGuiKey_1, false)) chose_again = true;
                    else if (ImGui::IsKeyPressed(ImGuiKey_2, false)) chose_good = true;
                }

                if (chose_good || chose_again) {
                    app.grade_memory_card(card.uuid, chose_good ? ReviewGrade::Good : ReviewGrade::Again);
                    guide.quiz.answer(chose_good);
                    guide.reset_quiz_scroll = true;
                }
            } else {
                const float bw = std::min(avail, 220.0f * s);
                const bool clicked = primary_action(LayoutContext::current().show_shortcuts() ? "显示答案 (Space)" : "显示答案",
                                                    ImVec2(bw, btn_h));
                const bool space = shortcuts_allowed && ImGui::IsKeyPressed(ImGuiKey_Space, false);
                if (clicked || space) guide.quiz.reveal();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

} // namespace

void reset_study_guide_view(const AppController& app,
                            const std::string& deck_id,
                            const std::string& jump_to_source_doc) {
    auto& guide = ui_state_for(app).study_guide;
    guide.active_deck_id = deck_id;
    guide.quiz.start(0);
    const auto& lessons = get_deck_lessons(app, deck_id);
    if (!jump_to_source_doc.empty()) {
        for (size_t i = 0; i < lessons.size(); ++i) {
            if (lessons[i].source_file == jump_to_source_doc) {
                guide.selected_by_deck[deck_id] = i;
                break;
            }
        }
    }
}

std::size_t deck_lesson_count(const AppController& app, const std::string& deck_id) {
    return get_deck_lessons(app, deck_id).size();
}

std::string deck_lesson_label(const AppController& app, const std::string& deck_id, std::size_t index) {
    const auto& lessons = get_deck_lessons(app, deck_id);
    if (index >= lessons.size()) return {};
    return format_lesson_pill_label(lessons, index);
}

std::size_t beginner_lesson_count(const AppController& app) {
    return deck_lesson_count(app, "deck_builtin_beginner");
}

void render_study_guide_content(AppController& app,
                                const std::string& deck_id,
                                const std::function<void()>& on_switch_to_srs) {
    auto& guide = ui_state_for(app).study_guide;
    if (guide.active_deck_id != deck_id) {
        guide.active_deck_id = deck_id;
        guide.quiz.start(0);
    }

    const auto& lessons = get_deck_lessons(app, deck_id);
    size_t& selected = guide.selected_by_deck[deck_id];
    if (selected >= lessons.size()) selected = 0;

    const auto& pal = palette();
    ImFont* small_font = safe_font(fonts().small);
    ImGui::PushFont(safe_font(fonts().body));
    const float gap = ImGui::GetFontSize() * 0.6f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    if (ImGui::BeginChild("##beginner_course", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const float region_w = ImGui::GetContentRegionAvail().x;
        const float chrome_pad_x = std::min(28.0f, region_w * 0.06f);
        const float chrome_w = std::max(1.0f, region_w - chrome_pad_x * 2.0f);

        if (lessons.empty()) {
            ImGui::SetCursorPos(ImVec2(chrome_pad_x, 20.0f));
            ImGui::BeginGroup();
            const char* empty_msg = (deck_id == "deck_builtin_beginner")
                ? "未找到入门课程。请检查程序目录中的内置知识库，再从设置重新加载。"
                : "未找到当前牌组的讲义文档。请检查知识库目录或从设置重新加载。";
            wrapped_text(empty_msg, pal.ink_secondary);
            ImGui::EndGroup();
        } else {
            bool exited_quiz = false;
            if (guide.quiz.total() != 0) {
                const auto& lesson = lessons[selected];
                ImGui::SetCursorPos(ImVec2(chrome_pad_x, 12.0f));
                ImGui::BeginGroup();

                const float back_h = std::max(30.0f, small_font->FontSize + 10.0f);
                if (secondary_action("返回本课", ImVec2(0.0f, back_h))) {
                    guide.quiz.start(0);
                    exited_quiz = true;
                }
                const std::string header_label = lesson.title + " · 本课自测";
                const float lbl_w = safe_font(fonts().bold)->CalcTextSizeA(
                    safe_font(fonts().bold)->FontSize, FLT_MAX, 0.0f, header_label.c_str()).x;
                if (ImGui::GetItemRectSize().x + 16.0f + lbl_w <= chrome_w) {
                    ImGui::SameLine(0.0f, 16.0f);
                    ImGui::AlignTextToFramePadding();
                } else {
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                }
                ImGui::PushFont(safe_font(fonts().bold));
                ImGui::PushTextWrapPos(chrome_pad_x + chrome_w);
                ImGui::TextColored(pal.ink_primary, "%s", header_label.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopFont();

                ImGui::Dummy(ImVec2(0.0f, 8.0f));
                ImGui::PushFont(small_font);
                if (guide.quiz.complete()) {
                    ImGui::TextColored(pal.sem_optimal, "自测已完成   ·   答对 %zu / %zu 题",
                                       guide.quiz.correct(), guide.quiz.total());
                } else {
                    ImGui::TextColored(pal.ink_secondary, "第 %zu / %zu 题   ·   本轮已掌握 %zu 题",
                                       guide.quiz.answered() + 1, guide.quiz.total(), guide.quiz.correct());
                }
                ImGui::PopFont();

                const float ratio = guide.quiz.total() > 0
                                        ? static_cast<float>(guide.quiz.answered()) / static_cast<float>(guide.quiz.total())
                                        : 0.0f;
                const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                const float bh = 4.0f;
                ImGui::Dummy(ImVec2(chrome_w, bh));
                ImDrawList* cdl = ImGui::GetWindowDrawList();
                cdl->AddRectFilled(bp0, ImVec2(bp0.x + chrome_w, bp0.y + bh),
                                   ImGui::ColorConvertFloat4ToU32(pal.card_bg), 2.0f);
                if (ratio > 0.0f) {
                    const ImVec4 col = guide.quiz.complete() ? pal.sem_optimal : pal.accent_primary;
                    cdl->AddRectFilled(bp0, ImVec2(bp0.x + chrome_w * std::clamp(ratio, 0.0f, 1.0f), bp0.y + bh),
                                       ImGui::ColorConvertFloat4ToU32(col), 2.0f);
                }
                ImGui::EndGroup();

                ImGui::Dummy(ImVec2(0.0f, 10.0f));
                ImGui::Separator();
            }

            if (guide.quiz.total() != 0) {
                draw_quiz(app, deck_id, lessons, selected, gap, on_switch_to_srs);
            } else {
                if (!exited_quiz) {
                    ImGui::SetCursorPos(ImVec2(chrome_pad_x, 12.0f));
                    ImGui::BeginGroup();
                    draw_lesson_step_bar(app, deck_id, lessons, selected, chrome_w);
                    ImGui::EndGroup();

                    ImGui::Dummy(ImVec2(0.0f, 10.0f));
                    ImGui::Separator();
                }
                draw_lesson(app, deck_id, lessons, selected, gap, on_switch_to_srs);
            }
        }
    }
    ImGui::EndChild();

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

} // namespace mt::ui
