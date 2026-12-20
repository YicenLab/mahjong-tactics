#include "test_framework.hpp"

#include "app/app_controller.hpp"
#include "coach/beginner_course.hpp"
#include "ui/beginner_course_view.hpp"
#include "ui/lobby_view.hpp"
#include "ui/memory_dojo_view.hpp"
#include "ui/puzzle_bank_view.hpp"
#include "ui/table_view.hpp"
#include "ui/theme.hpp"

#include <imgui_internal.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string_view>

namespace {

struct CourseTestDirectory {
    std::filesystem::path root = std::filesystem::temp_directory_path() /
        ("mt_course_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    CourseTestDirectory() { MT_ASSERT(std::filesystem::create_directory(root)); }
    ~CourseTestDirectory() {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }
};

ImGuiWindow* active_window_with(std::string_view fragment) {
    for (auto* window : ImGui::GetCurrentContext()->Windows) {
        if (window->LastFrameActive == ImGui::GetFrameCount() &&
            std::string_view(window->Name).find(fragment) != std::string_view::npos) {
            return window;
        }
    }
    return nullptr;
}

ImGuiID button_id(std::string_view window_name, const char* label) {
    const auto* window = active_window_with(window_name);
    MT_ASSERT(window != nullptr);
    return ImHashStr(label, 0, window->ID);
}

template <typename RenderFn>
std::string render_scene_frame(mt::AppController& app, RenderFn&& fn, ImGuiID activate = 0) {
    ImGui::NewFrame();
    if (activate != 0) {
        auto& context = *ImGui::GetCurrentContext();
        context.NavActivateId = activate;
        context.NavActivateDownId = activate;
    }

    ImGui::LogToBuffer();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##course_test_root", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    fn(app);
    ImGui::End();
    std::string text = ImGui::GetCurrentContext()->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    MT_ASSERT(ImGui::GetDrawData()->TotalVtxCount > 0);
    return text;
}

std::string render_dojo(mt::AppController& app, ImGuiID activate = 0) {
    return render_scene_frame(app, [](mt::AppController& a) { mt::ui::render_memory_dojo_view(a); }, activate);
}

} // namespace

MT_TEST(unified_memory_dojo_supports_study_guides_flashcards_and_srs_sync) {
    using namespace mt;
    CourseTestDirectory scratch;
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    const auto synth_personal = scratch.root / "userdata/personal_kb";
    std::filesystem::create_directories(synth_personal);
    {
        std::ofstream ofs(synth_personal / AppConfig::utf8_to_path("00 听牌牌型.md"), std::ios::binary);
        ofs << "### 复合型听牌\n\n"
               "两面与对倒组合优先保留多面听口。\n\n"
               "| 牌组结构 | 名称 | 门数 | 听牌集合 |\n"
               "| --- | --- | --- | --- |\n"
               "| 4567万 | 四连牌型 | 2 | 47万 |\n";
    }
    {
        std::ofstream ofs(synth_personal / AppConfig::utf8_to_path("麻将必须记牌型.md"), std::ios::binary);
        ofs << "# 麻将必须记牌型\n\n## 四人抬轿\n\n"
               "| 牌型 | 听牌 | 进张 | 类别 | 结构 | 优先 | 风险 | 说明 |\n"
               "| --- | --- | --- | --- | --- | --- | --- | --- |\n"
               "| 45筒+78条 | 36筒、69条 | 4门16张 | 复合 | 双两面 | 高 | 低 | 常见高效听牌模型 |\n";
    }
    AppController app(scratch.root);
    app.config().knowledge.personal_live_dir = synth_personal;
    app.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
    app.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
    app.config().knowledge.enable_personal_live_override = true;
    app.initialize();

    const std::string card_id = "seed_b_cm_beginner_01_tiles_1";
    MT_ASSERT(app.deck_repo().get_card(card_id).has_value());
    const auto progress_before = app.deck_repo().get_progress(card_id);
    MT_ASSERT_EQ(progress_before.repetitions, 0);

    std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> context(ImGui::CreateContext(), ImGui::DestroyContext);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.DisplaySize = ImVec2(1200, 760);
    ui::load_chinese_fonts(1.0f, {}, source_root / "data/fonts");
    ui::apply_game_theme();
    MT_ASSERT(io.Fonts->Build());

    // 1. Lobby Beginner Entry opens MemoryDojo on Beginner deck in StudyGuide mode
    MT_ASSERT_EQ(ui::beginner_lesson_count(app), 5u);
    ui::open_beginner_course_view(app);
    MT_ASSERT(app.scene() == AppScene::MemoryDojo);
    auto theory_text = render_dojo(app);
    MT_ASSERT(theory_text.find("记忆牌组 · 讲义与闪卡") != std::string::npos);
    MT_ASSERT(theory_text.find("认识万、筒、条与牌谱记法") != std::string::npos);
    MT_ASSERT(theory_text.find("三门数牌各有几个点数") == std::string::npos);
    MT_ASSERT(active_window_with("/##beginner_course") != nullptr);
    MT_ASSERT(active_window_with("/##flashcard_surface") == nullptr);

    auto* reading_panel = active_window_with("/##theory");
    MT_ASSERT(reading_panel != nullptr);
    ImGui::SetScrollY(reading_panel, 100000.0f);
    render_dojo(app);
    const float reading_scroll = reading_panel->Scroll.y;
    MT_ASSERT(reading_scroll > 0.0f);
    render_dojo(app, button_id("/##theory", "本课自测"));

    // 2. In-chapter quiz reveals with Space, grades with keyboard/buttons, and persists SM-2 progress
    auto test_text = render_dojo(app);
    MT_ASSERT(test_text.find("第 1 / 7 题") != std::string::npos);
    MT_ASSERT(test_text.find("每种四张，共 108 张") == std::string::npos);
    io.AddKeyEvent(ImGuiKey_Space, true);
    render_dojo(app);
    io.AddKeyEvent(ImGuiKey_Space, false);
    test_text = render_dojo(app);
    MT_ASSERT(test_text.find("每种四张，共 108 张") != std::string::npos);

    // Grade first card as mastered via keyboard shortcut '2'
    io.AddKeyEvent(ImGuiKey_2, true);
    render_dojo(app);
    io.AddKeyEvent(ImGuiKey_2, false);

    for (int i = 2; i <= 7; ++i) {
        test_text = render_dojo(app);
        MT_ASSERT(test_text.find("第 " + std::to_string(i) + " / 7 题") != std::string::npos);
        render_dojo(app, button_id("/##lesson_quiz", "显示答案 (Space)"));
        render_dojo(app, button_id("/##lesson_quiz", "###quiz_again"));
    }
    test_text = render_dojo(app);
    MT_ASSERT(test_text.find("答对 1 / 7 题") != std::string::npos);
    render_dojo(app, button_id("/##lesson_quiz", "重测本课"));
    test_text = render_dojo(app);
    MT_ASSERT(test_text.find("第 1 / 7 题") != std::string::npos);

    // Returning preserves exact reading scroll position and persisted SM-2 mastery
    theory_text = render_dojo(app, button_id("/##beginner_course", "返回本课"));
    MT_ASSERT(theory_text.find("认识万、筒、条与牌谱记法") != std::string::npos);
    const auto* returned_panel = active_window_with("/##theory");
    MT_ASSERT(returned_panel != nullptr);
    MT_ASSERT_EQ(returned_panel->Scroll.y, reading_scroll);
    const auto progress_after = app.deck_repo().get_progress(card_id);
    MT_ASSERT(progress_after.revision > progress_before.revision);
    MT_ASSERT_EQ(progress_after.repetitions, 1);
    MT_ASSERT_EQ(progress_after.correct_count, 1);

    // Horizontal step-bar switches directly to Lesson 2
    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_1"));
    auto lesson2_text = render_dojo(app);
    MT_ASSERT(lesson2_text.find("胡牌骨架与七对") != std::string::npos);
    MT_ASSERT(lesson2_text.find("识别五种基本听口与多面听") != std::string::npos);

    // Unified segmented toggle switches smoothly to SRS Flashcards on the same deck
    render_dojo(app, button_id("/##dojo_card", "###mode_srs"));
    render_dojo(app);
    MT_ASSERT(active_window_with("/##flashcard_surface") != nullptr);
    MT_ASSERT(active_window_with("/##beginner_course") == nullptr);

    // 3. MemoryDojo opens straight into SRS flashcards ("全部牌组")
    ui::open_memory_dojo_view(app);
    MT_ASSERT(app.scene() == AppScene::MemoryDojo);
    render_dojo(app);
    MT_ASSERT(active_window_with("/##flashcard_surface") != nullptr);
    MT_ASSERT(active_window_with("/##beginner_course") == nullptr);

    // Clicking "查看原文讲义 →" on a flashcard jumps straight into its source deck & study guide
    const auto due_all = app.deck_repo().due_cards("");
    MT_ASSERT(!due_all.empty());
    MT_ASSERT(deck_has_study_guide(due_all.front().deck_id));
    render_dojo(app, button_id("/##flashcard_surface", "###open_source_guide"));
    render_dojo(app);
    MT_ASSERT(active_window_with("/##beginner_course") != nullptr);
    MT_ASSERT(active_window_with("/##flashcard_surface") == nullptr);

    // 4. Selecting unpracticed Advanced & Personal KB decks opens their Study Guides first
    render_dojo(app, button_id("/##dojo_decks", "##deck_deck_builtin_advanced"));
    render_dojo(app);
    MT_ASSERT(active_window_with("/##beginner_course") != nullptr);
    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_0"));
    auto adv_text = render_dojo(app);
    MT_ASSERT(adv_text.find("孤立牌价值排序与序盘舍牌顺序") != std::string::npos);

    // Regression: chapter 8 (02_读牌河与筋壁防守.md) has tile trays nested inside ### 核心结论 box.
    // Must not trigger nested draw-list channel overwrite leaving a blank box or hiding preceding heading.
    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_8"));
    auto ch8_text = render_dojo(app);
    MT_ASSERT(ch8_text.find("川麻读牌河、壁牌与六级安全度防守") != std::string::npos);
    {
        auto* theory_win = active_window_with("/##theory");
        MT_ASSERT(theory_win != nullptr);
        ImDrawList* dl = theory_win->DrawList;
        MT_ASSERT(dl != nullptr);
        MT_ASSERT(dl->_Splitter._Count <= 1 && dl->_Splitter._Current == 0);

        const ImU32 box_col = ImGui::ColorConvertFloat4ToU32(ui::palette().card_bg);
        const ImU32 ink_col = ImGui::ColorConvertFloat4ToU32(ui::palette().ink_primary);
        int first_box_idx = -1;
        int first_ink_idx = -1;
        for (int idx = 0; idx < dl->IdxBuffer.Size; ++idx) {
            const ImU32 c = dl->VtxBuffer[dl->IdxBuffer[idx]].col;
            if (first_box_idx < 0 && c == box_col) first_box_idx = idx;
            if (first_ink_idx < 0 && c == ink_col) first_ink_idx = idx;
        }
        MT_ASSERT(first_box_idx >= 0);
        MT_ASSERT(first_ink_idx >= 0 && first_ink_idx < first_box_idx);

        // Advance past the contiguous takeaway card_bg rect indices (solid + AA feather vertices).
        int first_box_end = first_box_idx;
        while (first_box_end < dl->IdxBuffer.Size &&
               (dl->VtxBuffer[dl->IdxBuffer[first_box_end]].col & 0x00FFFFFFu) == (box_col & 0x00FFFFFFu)) {
            ++first_box_end;
        }
        int takeaway_ink_idx = -1;
        for (int idx = first_box_end; idx < dl->IdxBuffer.Size; ++idx) {
            if (dl->VtxBuffer[dl->IdxBuffer[idx]].col == ink_col) {
                takeaway_ink_idx = idx;
                break;
            }
        }
        MT_ASSERT(takeaway_ink_idx > first_box_end);
    }

    render_dojo(app, button_id("/##dojo_decks", "##deck_deck_personal_tenpai"));
    render_dojo(app);
    MT_ASSERT(active_window_with("/##beginner_course") != nullptr);
    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_0"));
    auto tenpai_text = render_dojo(app);
    MT_ASSERT(tenpai_text.find("00 听牌牌型") != std::string::npos);
    MT_ASSERT(tenpai_text.find("复合型听牌") != std::string::npos);
    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_1"));
    tenpai_text = render_dojo(app);
    MT_ASSERT(tenpai_text.find("四人抬轿") != std::string::npos);

    // 5. Narrow viewport & high font scale (440x640 @ 1.45x): zero horizontal overflow on dense 8-column table
    io.DisplaySize = ImVec2(440, 640);
    ui::load_chinese_fonts(1.45f, {}, source_root / "data/fonts");
    ui::apply_game_theme();
    MT_ASSERT(io.Fonts->Build());
    render_dojo(app);
    render_dojo(app);
    MT_ASSERT(active_window_with("/##dojo_decks") == nullptr);
    const auto* narrow_tenpai = active_window_with("/##theory");
    MT_ASSERT(narrow_tenpai != nullptr);
    MT_ASSERT(narrow_tenpai->Pos.x + narrow_tenpai->Size.x <= io.DisplaySize.x);
    MT_ASSERT_EQ(narrow_tenpai->ScrollMax.x, 0.0f);

    // Narrow viewport on General ruleset Beginner StudyGuide (Lessons 1 & 2) + verify ruleset-scoped flashcard counts
    const int sichuan_adv_cards = app.deck_repo().compute_stats("deck_builtin_advanced").total_cards;
    ui::open_beginner_course_view(app);
    app.switch_ruleset("general");
    MT_ASSERT_EQ(ui::beginner_lesson_count(app), 3u);
    MT_ASSERT_EQ(app.deck_repo().compute_stats("deck_builtin_beginner").total_cards, 21);
    const int general_adv_cards = app.deck_repo().compute_stats("deck_builtin_advanced").total_cards;
    MT_ASSERT(general_adv_cards > 0 && general_adv_cards < sichuan_adv_cards);
    render_dojo(app);
    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_0"));
    theory_text = render_dojo(app);
    MT_ASSERT(theory_text.find("川麻开局与血战") == std::string::npos);
    MT_ASSERT(theory_text.find("认识万、筒、条与牌谱记法") != std::string::npos);
    const auto* narrow_b1 = active_window_with("/##theory");
    MT_ASSERT(narrow_b1 != nullptr);
    MT_ASSERT(narrow_b1->Pos.x + narrow_b1->Size.x <= io.DisplaySize.x);
    MT_ASSERT_EQ(narrow_b1->ScrollMax.x, 0.0f);

    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_1"));
    theory_text = render_dojo(app);
    MT_ASSERT(theory_text.find("识别五种基本听口与多面听") != std::string::npos);
    const auto* narrow_b2 = active_window_with("/##theory");
    MT_ASSERT(narrow_b2 != nullptr);
    MT_ASSERT(narrow_b2->Pos.x + narrow_b2->Size.x <= io.DisplaySize.x);
    MT_ASSERT_EQ(narrow_b2->ScrollMax.x, 0.0f);

    // 6. Missing builtin KB shows clean recovery guidance
    app.config().knowledge.general_builtin_dir = scratch.root / "missing";
    app.reload_knowledge_base();
    theory_text = render_dojo(app);
    MT_ASSERT(theory_text.find("未找到入门课程") != std::string::npos);
}

MT_TEST(puzzle_bank_lobby_to_table_focus_hint_and_narrow_viewport) {
    using namespace mt;
    CourseTestDirectory scratch;
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    std::filesystem::create_directories(scratch.root / "data/puzzles");
    std::filesystem::copy_file(source_root / "data/puzzles/chaidada_puzzles.json",
                               scratch.root / "data/puzzles/chaidada_puzzles.json");

    AppController app(scratch.root);
    app.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
    app.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
    app.config().knowledge.enable_personal_live_override = false;
    app.initialize();
    MT_ASSERT(app.puzzle_repo().visible_total() >= 3);

    std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> context(ImGui::CreateContext(), ImGui::DestroyContext);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.DisplaySize = ImVec2(1280, 820);
    ui::load_chinese_fonts(1.0f, {}, source_root / "data/fonts");
    ui::apply_game_theme();
    MT_ASSERT(io.Fonts->Build());

    // 1. Lobby renders 2x2 cards and clicking ##card_puzzles opens PuzzleBank
    render_scene_frame(app, [](AppController& a) { ui::render_lobby_view(a); });
    render_scene_frame(app, [](AppController& a) { ui::render_lobby_view(a); },
                       button_id("/##lobby_scroll", "##card_puzzles"));
    MT_ASSERT(app.scene() == AppScene::PuzzleBank);

    // 2. Render PuzzleBankView at narrow 440x640 @ 1.45x viewport -> zero horizontal overflow
    io.DisplaySize = ImVec2(440, 640);
    ui::load_chinese_fonts(1.45f, {}, source_root / "data/fonts");
    ui::apply_game_theme();
    MT_ASSERT(io.Fonts->Build());
    render_scene_frame(app, [](AppController& a) { ui::render_puzzle_bank_view(a); });
    render_scene_frame(app, [](AppController& a) { ui::render_puzzle_bank_view(a); });
    const auto* grid_win = active_window_with("/##puzzle_grid_scroll");
    MT_ASSERT(grid_win != nullptr);
    MT_ASSERT_EQ(grid_win->ScrollMax.x, 0.0f);

    // 3. Switch back to wide viewport, enter first puzzle, toggle 4-to-1 focus hint, solve & render CoachDrawer
    io.DisplaySize = ImVec2(1360, 840);
    ui::load_chinese_fonts(1.0f, {}, source_root / "data/fonts");
    ui::apply_game_theme();
    MT_ASSERT(io.Fonts->Build());

    const auto first = app.puzzle_repo().first_recommended_puzzle(false);
    MT_ASSERT(first.has_value());
    app.start_puzzle_level(first->id, false);
    MT_ASSERT(app.scene() == AppScene::MatchTable);
    MT_ASSERT(!app.puzzle_focus_hint);

    render_scene_frame(app, [](AppController& a) { ui::render_table_view(a); });
    const std::string toggle_lbl = "4选1聚焦提示：关 (H)##puzzle_focus_toggle";
    render_scene_frame(app, [](AppController& a) { ui::render_table_view(a); },
                       button_id("/##puzzle_stage_card", toggle_lbl.c_str()));
    MT_ASSERT(app.puzzle_focus_hint);

    std::string table_txt = render_scene_frame(app, [](AppController& a) { ui::render_table_view(a); });
    MT_ASSERT(table_txt.find("聚焦候选：") != std::string::npos);

    app.submit_discard(first->best_tiles.front());
    MT_ASSERT(app.has_revealed());
    MT_ASSERT_EQ(app.puzzle_repo().compute_stats().passed, 1);

    // Render multiple frames so CoachDrawer animates open and draws Curated Explanation + Candidate Table
    for (int f = 0; f < 8; ++f) {
        io.DeltaTime = 0.05f;
        table_txt = render_scene_frame(app, [](AppController& a) { ui::render_table_view(a); });
    }
    MT_ASSERT(table_txt.find("精选题解") != std::string::npos);
    MT_ASSERT(table_txt.find("牌型拆解") != std::string::npos);
    MT_ASSERT(table_txt.find("最优思路") != std::string::npos);
    MT_ASSERT(table_txt.find("误手对比") != std::string::npos);
    MT_ASSERT(active_window_with("/##puzzle_note_card") != nullptr);
}

MT_TEST(winc_ink_and_dusk_violet_themes_render_floating_island_backdrop) {
    using namespace mt;
    const auto& themes = ui::list_themes();
    MT_ASSERT_EQ(themes.size(), 8u);

    auto find_theme = [&](const std::string& id) -> const ui::ThemePreset* {
        for (const auto& t : themes) {
            if (t.id == id) return &t;
        }
        return nullptr;
    };

    const auto* indigo = find_theme("indigo_night");
    const auto* ink = find_theme("ink_blue");
    const auto* violet = find_theme("dusk_violet");
    const auto* stealth = find_theme("stealth");
    MT_ASSERT(indigo != nullptr && indigo->name == "青花曜夜" && !indigo->palette.floating_island_stage);
    MT_ASSERT(ink != nullptr && ink->name == "墨蓝夜航" && ink->palette.floating_island_stage);
    MT_ASSERT(violet != nullptr && violet->name == "幕紫烟霞" && violet->palette.floating_island_stage);
    MT_ASSERT(stealth != nullptr && stealth->name == "潜影隐墨" && stealth->palette.stealth_mode && !stealth->palette.floating_island_stage);

    auto luma = [](const ImVec4& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; };
    auto vec4_eq = [](const ImVec4& a, const ImVec4& b) {
        return std::abs(a.x - b.x) < 1e-4f && std::abs(a.y - b.y) < 1e-4f &&
               std::abs(a.z - b.z) < 1e-4f && std::abs(a.w - b.w) < 1e-4f;
    };
    MT_ASSERT(luma(ink->palette.tile_face) < 0.35f);
    MT_ASSERT(ink->palette.tile_border.w > 0.0f);
    MT_ASSERT(!vec4_eq(ink->palette.tile_ink_dark, indigo->palette.tile_ink_dark));
    MT_ASSERT(!vec4_eq(ink->palette.tile_ink_red, indigo->palette.tile_ink_red));
    MT_ASSERT(!vec4_eq(ink->palette.tile_ink_green, indigo->palette.tile_ink_green));
    MT_ASSERT(!vec4_eq(ink->palette.tile_ink_navy, indigo->palette.tile_ink_navy));

    // Other themes (including dusk_violet) keep light traditional tile face & ink tokens unchanged
    MT_ASSERT(luma(indigo->palette.tile_face) > 0.8f);
    MT_ASSERT(luma(violet->palette.tile_face) > 0.8f);
    MT_ASSERT(vec4_eq(violet->palette.tile_ink_dark, indigo->palette.tile_ink_dark));
    MT_ASSERT(vec4_eq(violet->palette.tile_ink_red, indigo->palette.tile_ink_red));
    MT_ASSERT(vec4_eq(violet->palette.tile_ink_green, indigo->palette.tile_ink_green));
    MT_ASSERT(vec4_eq(violet->palette.tile_ink_navy, indigo->palette.tile_ink_navy));

    CourseTestDirectory scratch;
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    const auto synth_personal = scratch.root / "userdata/personal_kb";
    std::filesystem::create_directories(synth_personal);
    {
        std::ofstream ofs(synth_personal / AppConfig::utf8_to_path("00 听牌牌型.md"), std::ios::binary);
        ofs << "### 复合型听牌\n\n"
               "两面与对倒组合优先保留多面听口。\n\n"
               "| 牌组结构 | 名称 | 门数 | 听牌集合 |\n"
               "| --- | --- | --- | --- |\n"
               "| 4567万 | 四连牌型 | 2 | 47万 |\n";
    }
    {
        std::ofstream ofs(synth_personal / AppConfig::utf8_to_path("麻将必须记牌型.md"), std::ios::binary);
        ofs << "# 麻将必须记牌型\n\n## 四人抬轿\n\n"
               "| 牌型 | 听牌 | 进张 | 类别 | 结构 | 优先 | 风险 | 说明 |\n"
               "| --- | --- | --- | --- | --- | --- | --- | --- |\n"
               "| 45筒+78条 | 36筒、69条 | 4门16张 | 复合 | 双两面 | 高 | 低 | 常见高效听牌模型 |\n";
    }
    AppController app(scratch.root);
    app.config().knowledge.personal_live_dir = synth_personal;
    app.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
    app.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
    app.config().knowledge.enable_personal_live_override = true;
    app.initialize();
    app.start_drill(DrillMode::RandomMatch, PhaseFilter::Any, false);

    std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> context(ImGui::CreateContext(), ImGui::DestroyContext);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 800);
    ui::load_chinese_fonts(1.0f, {}, source_root / "data/fonts");
    MT_ASSERT(io.Fonts->Build());

    for (const char* theme_id : {"ink_blue", "dusk_violet"}) {
        ui::set_theme(theme_id);
        MT_ASSERT(ui::current_theme_id() == theme_id);
        MT_ASSERT(ui::palette().floating_island_stage);
        render_scene_frame(app, [](AppController& a) { ui::render_lobby_view(a); });
        render_scene_frame(app, [](AppController& a) { ui::render_table_view(a); });
    }

    ui::set_theme("indigo_night");
}

MT_TEST(quick_note_callout_and_overview_guide_render_cleanly_at_narrow_scale) {
    using namespace mt;
    CourseTestDirectory scratch;
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    const auto synth_personal = scratch.root / "userdata/personal_kb";
    std::filesystem::create_directories(synth_personal);
    {
        std::ofstream ofs(synth_personal / AppConfig::utf8_to_path("00 雀理牌效-川麻.md"), std::ios::binary);
        ofs << "# 00 雀理牌效-川麻\n\n"
               "<!-- mt: 牌组=核心牌型; 权重=60 -->\n\n"
               "开篇速记导览（实战前 30 秒速览）：\n\n"
               "| 维度 | 核心速记框架（实战 1 秒推导） |\n"
               "| --- | --- |\n"
               "| 拆搭五开关 | 定缺张多优先、六搭不拆三、缺将拆大肚、四对碰牌、一进听超 4 门 12 张切木筒理论 |\n\n"
               "## 一、开局与拆搭\n\n"
               "### 1.1 定缺与出缺顺序\n\n"
               "<!-- mt: 牌组=核心牌型; 标签=定缺决策; 权重=95 -->\n\n"
               "速记：定缺看「张多 > 成牌 > 对子 > 搭子」，差一张看成牌。\n\n"
               "正文补充说明：行牌阶段有缺先清缺。\n\n"
               "## 二、必记牌型\n\n"
               "### 2.1 四人抬轿\n\n"
               "<!-- mt: 牌组=核心牌型; 标签=四人抬轿; 权重=96 -->\n\n"
               "速记：双面+双面 8 门 28 张，换卡搭减 1 门 4 张。\n\n"
               "| 牌组结构 | 名称 | 进张集合 | 进张门数 | 纯摸机会数 |\n"
               "| --- | --- | --- | --- | --- |\n"
               "| 45筒+78条 | 双面搭+双面搭 | 3456筒+6789条 | 8 | 28 |\n";
    }

    AppController app(scratch.root);
    app.config().knowledge.personal_live_dir = synth_personal;
    app.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
    app.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
    app.config().knowledge.enable_personal_live_override = true;
    app.initialize();

    std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> context(ImGui::CreateContext(), ImGui::DestroyContext);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1280, 800);
    ui::load_chinese_fonts(1.0f, {synth_personal}, source_root / "data/fonts");
    ui::apply_game_theme();
    MT_ASSERT(io.Fonts->Build());

    render_dojo(app);
    MT_ASSERT_EQ(ui::deck_lesson_label(app, "deck_builtin_beginner", 0), std::string("一、认牌与行牌"));
    MT_ASSERT_EQ(ui::deck_lesson_label(app, "deck_builtin_beginner", 1), std::string("二、胡牌与听牌"));
    MT_ASSERT_EQ(ui::deck_lesson_label(app, "deck_personal_tenpai", 0), std::string("速记导览"));
    MT_ASSERT_EQ(ui::deck_lesson_label(app, "deck_personal_tenpai", 1), std::string("一、开局与拆搭"));

    render_dojo(app, button_id("/##dojo_decks", "##deck_deck_personal_tenpai"));
    const auto overview_text = render_dojo(app);
    MT_ASSERT(overview_text.find("速记导览") != std::string::npos);
    MT_ASSERT(overview_text.find("拆搭五开关") != std::string::npos);

    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_1"));
    const auto chapter1_text = render_dojo(app);
    MT_ASSERT(chapter1_text.find("定缺看「张多 > 成牌 > 对子 > 搭子」") != std::string::npos);
    // Raw "速记：" prefix is stripped inside the pill-badged callout card
    MT_ASSERT(chapter1_text.find("速记：定缺看") == std::string::npos);

    // Narrow high-scale verification (440x640 @ 1.45x): allow 3 frames for resize + vertical scrollbar toggle to settle.
    io.DisplaySize = ImVec2(440, 640);
    ui::load_chinese_fonts(1.45f, {synth_personal}, source_root / "data/fonts");
    ui::apply_game_theme();
    MT_ASSERT(io.Fonts->Build());

    render_dojo(app);
    render_dojo(app);
    render_dojo(app);
    const auto* narrow_ch1 = active_window_with("/##theory");
    MT_ASSERT(narrow_ch1 != nullptr);
    MT_ASSERT(narrow_ch1->Pos.x + narrow_ch1->Size.x <= io.DisplaySize.x);
    MT_ASSERT_EQ(narrow_ch1->ScrollMax.x, 0.0f);

    render_dojo(app, button_id("/##beginner_course", "##lesson_pill_0"));
    render_dojo(app);
    render_dojo(app);
    render_dojo(app);
    const auto* narrow_ov = active_window_with("/##theory");
    MT_ASSERT(narrow_ov != nullptr);
    MT_ASSERT(narrow_ov->Pos.x + narrow_ov->Size.x <= io.DisplaySize.x);
    MT_ASSERT_EQ(narrow_ov->ScrollMax.x, 0.0f);
}
