#include "test_framework.hpp"

#include "app/app_controller.hpp"
#include "app/config.hpp"
#include "coach/beginner_course.hpp"
#include "coach/knowledge_base.hpp"
#include "coach/offline_coach.hpp"
#include "coach/prompt_builder.hpp"
#include "core/sichuan_ruleset.hpp"
#include "sync/deck_repository.hpp"
#include "sync/srs_scheduler.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>

using namespace mt;

namespace {

struct SyntheticPersonalKbDir {
    std::filesystem::path dir = std::filesystem::temp_directory_path() /
        ("mt_synth_pkb_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    SyntheticPersonalKbDir() {
        std::filesystem::create_directories(dir);
        auto write = [&](const char* name, const char* content) {
            std::ofstream ofs(dir / AppConfig::utf8_to_path(name), std::ios::binary);
            ofs << content;
        };
        write("00 听牌牌型.md",
              "### 复合型听牌\n\n"
              "两面与对倒组合时优先保留多面听口。\n\n"
              "| 牌组结构 | 名称 | 门数 | 听牌集合 |\n"
              "| --- | --- | --- | --- |\n"
              "| 4567万 | 四连牌型 | 2 | 47万 |\n");
        write("麻将必须记牌型.md",
              "# 麻将必须记牌型\n\n"
              "## 四人抬轿\n\n"
              "| 牌型 | 听口 | 门数 |\n"
              "| --- | --- | --- |\n"
              "| 45筒+78条 | 36筒、69条 | 4门16张 |\n\n"
              "| 牌型 | 备注 |\n"
              "| --- | --- |\n"
              "|  |  |\n"
              "| 23345667万 | 5门14张 |\n\n"
              "## 七人抬轿\n\n"
              "| 牌型 | 口诀 | 听牌 | 类别 | 结构 | 优先 | 风险 | 说明 |\n"
              "| --- | --- | --- | --- | --- | --- | --- | --- |\n"
              "| 2345678万 | 七连张 | 147万 | 复合 | 连顺 | 高 | 低 | 第一行<br>第二行 |\n");
        write("麻将口诀.md",
              "# 麻将口诀\n\n"
              "## 六搭不拆三\n\n"
              "手牌六搭不拆三，优先拆边张保留对搭与两面。\n");
        write("麻将选叫.md",
              "# 麻将选叫\n\n"
              "## 好形选听\n\n"
              "两面听口优先于单钓与边张。\n");
        write("盯防对象.md",
              "# 盯防对象\n\n"
              "## 早期清一色信号\n\n"
              "早巡连续舍出非缺门中张时需提高警惕。\n");
    }

    ~SyntheticPersonalKbDir() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

MT_TEST(three_tier_kb_portable_overlay_and_dedup) {
    std::filesystem::path root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    SyntheticPersonalKbDir synth_pkb;
    KbConfig cfg;
    // Simulate running on another PC where an external personal notes folder does not exist
    cfg.enable_personal_live_override = true;
    cfg.personal_live_dir = root / "non_existent_notes_dir";
    cfg.personal_builtin_dir = synth_pkb.dir;
    cfg.general_builtin_dir = root / "data" / "builtin_kb";

    KnowledgeBase kb;
    kb.reload(cfg, "sichuan");

    // Must gracefully fall back to built-in personal_kb snapshot!
    MT_ASSERT(!kb.diagnostics().personal_live_active);
    MT_ASSERT_EQ(kb.diagnostics().personal_file_count, 5);
    MT_ASSERT(kb.diagnostics().personal_entry_count > 0);
    MT_ASSERT(kb.diagnostics().general_file_count >= 10);
    MT_ASSERT(kb.diagnostics().general_entry_count >= 14);

    // Verify the 4 newly added Sichuan advanced KB topics query & seed flashcards properly
    for (const char* tag : {"swap_three_strategy", "peng_discipline", "gang_wind_rain",
                            "endgame_chajiao", "endgame_last_four", "river_cut_reading", "exact_counting_ev"}) {
        auto q = kb.query_by_tags({tag}, "sichuan", KbMountMode::PersonalFirstWithBuiltin);
        MT_ASSERT(!q.primary.empty());
    }
    auto seeds = kb.extract_seed_flashcards();
    int builtin_cards = 0;
    for (const auto& c : seeds) {
        if (c.source_layer == CardSourceLayer::BuiltinKb) ++builtin_cards;
    }
    MT_ASSERT(builtin_cards >= 20);

    // 1. Tag covered by Personal KB ("six_blocks_keep_three"): Personal primary, General supplementary!
    auto q1 = kb.query_by_tags({"six_blocks_keep_three"}, "sichuan", KbMountMode::PersonalFirstWithBuiltin);
    MT_ASSERT(!q1.primary.empty());
    MT_ASSERT_EQ(static_cast<int>(q1.primary.front().layer), static_cast<int>(KbLayer::PersonalBuiltin));
    MT_ASSERT(!q1.supplementary.empty());
    MT_ASSERT_EQ(static_cast<int>(q1.supplementary.front().layer), static_cast<int>(KbLayer::GeneralBuiltin));

    // 2. Tag NOT in Personal KB ("dingque_decision"): General Builtin promotes straight to primary!
    auto q2 = kb.query_by_tags({"dingque_decision"}, "sichuan", KbMountMode::PersonalFirstWithBuiltin);
    MT_ASSERT(!q2.primary.empty());
    MT_ASSERT_EQ(static_cast<int>(q2.primary.front().layer), static_cast<int>(KbLayer::GeneralBuiltin));

    // 3. PersonalOnly mode must exclude GeneralBuiltin
    auto q3 = kb.query_by_tags({"dingque_decision"}, "sichuan", KbMountMode::PersonalOnly);
    MT_ASSERT(q3.primary.empty());

    // 4. Default config must use portable relative paths (userdata/personal_kb, userdata/puzzles, data/builtin_kb, userdata)
    AppConfig def_cfg = AppConfig::make_default(root);
    MT_ASSERT(def_cfg.knowledge.personal_live_dir.is_relative());
    MT_ASSERT(def_cfg.knowledge.personal_builtin_dir.is_relative());
    MT_ASSERT(def_cfg.knowledge.general_builtin_dir.is_relative());
    MT_ASSERT(def_cfg.puzzles.custom_dir.is_relative());
    MT_ASSERT_EQ(AppConfig::path_to_utf8(def_cfg.knowledge.personal_live_dir), std::string("userdata/personal_kb"));
    MT_ASSERT_EQ(AppConfig::path_to_utf8(def_cfg.puzzles.custom_dir), std::string("userdata/puzzles"));
    MT_ASSERT_EQ(def_cfg.userdata_dir, std::string("userdata"));

    // 5. When live dir points to the same folder as builtin personal_kb, load cleanly as PersonalBuiltin
    KbConfig same_cfg;
    same_cfg.enable_personal_live_override = true;
    same_cfg.personal_live_dir = synth_pkb.dir;
    same_cfg.personal_builtin_dir = synth_pkb.dir;
    same_cfg.general_builtin_dir = root / def_cfg.knowledge.general_builtin_dir;
    KnowledgeBase kb_same;
    kb_same.reload(same_cfg, "sichuan");
    MT_ASSERT(!kb_same.diagnostics().personal_live_active);
    MT_ASSERT_EQ(kb_same.diagnostics().personal_file_count, 5);
}

MT_TEST(beginner_flashcards_use_their_own_deck_and_keep_stable_ids) {
    std::filesystem::path root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    SyntheticPersonalKbDir synth_pkb;
    KbConfig cfg;
    cfg.enable_personal_live_override = false;
    cfg.personal_builtin_dir = synth_pkb.dir;
    cfg.general_builtin_dir = root / "data" / "builtin_kb";

    const std::string beginner_deck = "deck_builtin_beginner";
    LocalJsonDeckRepository repo(root);
    repo.ensure_default_decks();
    const auto decks = repo.list_decks();
    MT_ASSERT_EQ(decks.size(), 5u);
    MT_ASSERT_EQ(decks[0].uuid, "deck_builtin_beginner");
    MT_ASSERT_EQ(decks[1].uuid, "deck_builtin_advanced");
    MT_ASSERT_EQ(decks[2].uuid, "deck_personal_tenpai");
    MT_ASSERT_EQ(decks[3].uuid, "deck_personal_koujue");
    MT_ASSERT_EQ(decks[4].uuid, "deck_user_mistakes");

    KnowledgeBase kb;
    auto beginner_ids = [&](const char* ruleset_id) {
        kb.reload(cfg, ruleset_id);
        std::set<std::string> ids;
        size_t personal_card_count = 0;
        std::set<std::string> advanced_ids;
        for (const auto& card : kb.extract_seed_flashcards()) {
            if (card.source_layer == CardSourceLayer::PersonalKb) ++personal_card_count;
            if (card.deck_id == "deck_builtin_advanced") advanced_ids.insert(card.uuid);
            if (card.deck_id != beginner_deck) continue;
            MT_ASSERT(!card.question.empty());
            MT_ASSERT(!card.answer_text.empty());
            MT_ASSERT(ids.insert(card.uuid).second);
        }
        // Advanced builtin seed cards use stable per-entry UUIDs independent of personal card count.
        MT_ASSERT(personal_card_count > 0);
        MT_ASSERT(advanced_ids.contains("seed_b_cm_isolated_tile_order_1"));
        return ids;
    };

    auto general = beginner_ids("general");
    auto sichuan = beginner_ids("sichuan");
    MT_ASSERT(general.contains("seed_b_cm_beginner_01_tiles_1"));
    MT_ASSERT(!general.contains("seed_b_sc_beginner_01_exchange_1"));
    MT_ASSERT(sichuan.contains("seed_b_sc_beginner_01_exchange_1"));
    for (const auto& id : general) MT_ASSERT(sichuan.contains(id));
}

MT_TEST(beginner_lessons_preserve_theory_order_and_only_use_matching_quiz_cards) {
    const auto root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    KbConfig cfg;
    cfg.enable_personal_live_override = false;
    cfg.personal_builtin_dir = root / "data" / "personal_kb";
    cfg.general_builtin_dir = root / "data" / "builtin_kb";

    const char* lesson_titles[] = {
        "认牌与行牌", "胡牌与听牌", "拆搭与攻守", "川麻开局与血战", "川麻番型与结算",
    };
    const std::size_t quiz_sizes[] = {7, 8, 6, 6, 6};

    KnowledgeBase kb;
    MT_ASSERT(build_beginner_lessons(kb).empty());
    for (const std::string ruleset : {"sichuan", "general"}) {
        kb.reload(cfg, ruleset);
        const auto lessons = build_beginner_lessons(kb);
        MT_ASSERT_EQ(lessons.size(), ruleset == "sichuan" ? 5u : 3u);

        std::set<std::string> card_ids;
        for (std::size_t index = 0; index < lessons.size(); ++index) {
            const auto& lesson = lessons[index];
            MT_ASSERT_EQ(lesson.title, lesson_titles[index]);
            MT_ASSERT_EQ(lesson.topics.size(), 3u);
            MT_ASSERT_EQ(lesson.flashcards.size(), quiz_sizes[index]);
            for (const auto& topic : lesson.topics) {
                MT_ASSERT(!topic.heading.empty());
                MT_ASSERT(!topic.blocks.empty());
                for (const auto& block : topic.blocks) {
                    MT_ASSERT(block.text.find("记忆闪卡") == std::string::npos);
                    MT_ASSERT(!block.text.starts_with("Q:") && !block.text.starts_with("A:"));
                    MT_ASSERT(block.text.find("**") == std::string::npos);
                }
            }
            for (const auto& card : lesson.flashcards) {
                MT_ASSERT_EQ(card.source_doc, lesson.source_file);
                MT_ASSERT_EQ(card.deck_id, "deck_builtin_beginner");
                MT_ASSERT(!card.question.empty() && !card.answer_text.empty());
                MT_ASSERT(card_ids.insert(card.uuid).second);
            }
        }
        MT_ASSERT_EQ(card_ids.size(), ruleset == "sichuan" ? 33u : 21u);

        const auto& waits_topic = lessons[1].topics[1];
        MT_ASSERT_EQ(waits_topic.heading, "二、识别五种基本听口与多面听");
        const auto table = std::ranges::find(waits_topic.blocks, BeginnerBlockKind::Table, &BeginnerBlock::kind);
        MT_ASSERT(table != waits_topic.blocks.end());
        MT_ASSERT_EQ(table->rows.size(), 7u);
        MT_ASSERT_EQ(table->rows.front().size(), 5u);
        MT_ASSERT_EQ(table->rows.front()[2], "听牌集合");
        MT_ASSERT_EQ(table->rows[1][0], "123789m 12355p 45s");
        MT_ASSERT_EQ(table->rows[1][2], "36s");
        MT_ASSERT_EQ(table->table_cell_samples.size(), 7u);
        MT_ASSERT_EQ(table->table_cell_samples[1][0].size(), 1u);
        MT_ASSERT_EQ(table->table_cell_samples[1][0][0].tiles.size(), 13u);
        MT_ASSERT_EQ(table->table_cell_samples[1][2].size(), 1u);
        MT_ASSERT_EQ(table->table_cell_samples[1][2][0].tiles.size(), 2u);

        // Verify strict tile-code parsing (ASCII + Chinese suits) & flashcard multi-shape separation
        MT_ASSERT_EQ(parse_strict_tile_code("123m 55p 789s").size(), 8u);
        MT_ASSERT_EQ(parse_strict_tile_code("45筒+78条").size(), 4u);
        MT_ASSERT_EQ(parse_strict_tile_code("34567万+78筒").size(), 7u);
        MT_ASSERT_EQ(parse_strict_tile_code("11234556万").size(), 8u);
        MT_ASSERT(parse_strict_tile_code("123m 是一万").empty());
        MT_ASSERT(parse_strict_tile_code("??????").empty());
        MT_ASSERT(parse_strict_tile_code("36万（2门8张）").empty());
        MT_ASSERT_EQ(lessons[0].flashcard_tile_samples.size(), lessons[0].flashcards.size());
        MT_ASSERT_EQ(lessons[0].flashcard_tile_samples[1].size(), 1u);
        MT_ASSERT_EQ(lessons[0].flashcard_tile_samples[1][0].tiles.size(), 8u);
        MT_ASSERT_EQ(lessons[1].flashcards[2].uuid, "seed_b_cm_beginner_04_win_3");
        MT_ASSERT_EQ(lessons[1].flashcard_tile_samples[3].size(), 3u); // 45s, 12s, 46s kept separate
    }
}

MT_TEST(study_guide_parser_covers_all_knowledge_decks_and_personal_kb) {
    const auto root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    SyntheticPersonalKbDir synth_pkb;
    KbConfig cfg;
    cfg.enable_personal_live_override = false;
    cfg.personal_builtin_dir = synth_pkb.dir;
    cfg.general_builtin_dir = root / "data" / "builtin_kb";

    MT_ASSERT(deck_has_study_guide("deck_builtin_beginner"));
    MT_ASSERT(deck_has_study_guide("deck_builtin_advanced"));
    MT_ASSERT(deck_has_study_guide("deck_personal_tenpai"));
    MT_ASSERT(deck_has_study_guide("deck_personal_koujue"));
    MT_ASSERT(!deck_has_study_guide("deck_user_mistakes"));
    MT_ASSERT(!deck_has_study_guide(""));

    KnowledgeBase kb;
    kb.reload(cfg, "sichuan");
    const auto adv_sc = build_deck_lessons(kb, "deck_builtin_advanced");
    MT_ASSERT_EQ(adv_sc.size(), 11u);
    MT_ASSERT_EQ(adv_sc.front().source_file, "01_孤立牌与五搭六搭进阶.md");
    MT_ASSERT_EQ(adv_sc[3].source_file, "04_换三张博弈与情报反推.md");
    MT_ASSERT_EQ(adv_sc[4].source_file, "01_定缺决策树.md");
    MT_ASSERT_EQ(adv_sc[5].source_file, "08_川麻局势把握与缺门格局.md");
    MT_ASSERT_EQ(adv_sc.back().source_file, "06_残局查大叫退税与海底防炮.md");
    bool has_ev_mindset_topic = false;
    bool has_wall_math_topic = false;
    for (const auto& lesson : adv_sc) {
        MT_ASSERT(!lesson.topics.empty());
        MT_ASSERT(!lesson.flashcards.empty());
        for (const auto& topic : lesson.topics) {
            if (topic.heading.find("期望收益（EV）思维") != std::string::npos) has_ev_mindset_topic = true;
            if (topic.heading.find("牌墙数学基准") != std::string::npos) has_wall_math_topic = true;
        }
    }
    MT_ASSERT(has_ev_mindset_topic);
    MT_ASSERT(has_wall_math_topic);

    const auto tenpai = build_deck_lessons(kb, "deck_personal_tenpai");
    MT_ASSERT_EQ(tenpai.size(), 2u);
    MT_ASSERT_EQ(tenpai[0].title, "听牌牌型");
    MT_ASSERT_EQ(tenpai[1].title, "麻将必须记牌型");
    MT_ASSERT(!tenpai[0].flashcards.empty());
    MT_ASSERT(!tenpai[1].flashcards.empty());

    // Verify <br> normalization, empty table row skip, and Chinese-suit table tile extraction
    // Note: parse_personal_markdown creates one topic per `## ` heading; `### ` subheadings stay inside it.
    MT_ASSERT_EQ(tenpai[1].topics[0].heading, "四人抬轿");
    MT_ASSERT_EQ(tenpai[1].topics[1].heading, "七人抬轿");

    const auto& seven_table_topic = tenpai[1].topics[1];
    const auto tbl = std::ranges::find(seven_table_topic.blocks, BeginnerBlockKind::Table, &BeginnerBlock::kind);
    MT_ASSERT(tbl != seven_table_topic.blocks.end());
    MT_ASSERT_EQ(tbl->rows[1].size(), 8u);
    MT_ASSERT(tbl->rows[1][7].find('\n') != std::string::npos);
    MT_ASSERT(tbl->rows[1][7].find("<br") == std::string::npos);
    MT_ASSERT(!tbl->table_cell_samples[1][0].empty());
    MT_ASSERT_EQ(tbl->table_cell_samples[1][0][0].tiles.size(), 7u);

    const auto& four_table_topic = tenpai[1].topics[0];
    const auto first_four_tbl = std::ranges::find(four_table_topic.blocks, BeginnerBlockKind::Table, &BeginnerBlock::kind);
    MT_ASSERT(first_four_tbl != four_table_topic.blocks.end());
    const auto kar_tbl = std::ranges::find(first_four_tbl + 1, four_table_topic.blocks.end(),
                                           BeginnerBlockKind::Table, &BeginnerBlock::kind);
    MT_ASSERT(kar_tbl != four_table_topic.blocks.end());
    MT_ASSERT_EQ(kar_tbl->rows.size(), 2u); // Header + 1 non-empty row (empty markdown row skipped)

    const auto koujue = build_deck_lessons(kb, "deck_personal_koujue");
    MT_ASSERT_EQ(koujue.size(), 3u);
    MT_ASSERT_EQ(koujue[0].source_file, "麻将口诀.md");
    MT_ASSERT_EQ(koujue[1].source_file, "麻将选叫.md");
    MT_ASSERT_EQ(koujue[2].source_file, "盯防对象.md");
    MT_ASSERT(build_deck_lessons(kb, "deck_user_mistakes").empty());

    kb.reload(cfg, "general");
    MT_ASSERT_EQ(build_deck_lessons(kb, "deck_builtin_advanced").size(), 3u);
}

MT_TEST(beginner_quiz_scores_revealed_answers_once_and_can_restart) {
    BeginnerQuiz quiz;
    quiz.reveal();
    quiz.answer(true);
    MT_ASSERT(!quiz.revealed() && !quiz.complete());

    quiz.start(2);
    quiz.answer(true);
    MT_ASSERT_EQ(quiz.answered(), 0u);
    quiz.reveal();
    MT_ASSERT(quiz.revealed());
    quiz.answer(true);
    quiz.answer(true);
    MT_ASSERT_EQ(quiz.answered(), 1u);
    MT_ASSERT_EQ(quiz.correct(), 1u);
    MT_ASSERT(!quiz.revealed() && !quiz.complete());

    quiz.reveal();
    quiz.answer(false);
    MT_ASSERT(quiz.complete());
    MT_ASSERT_EQ(quiz.total(), 2u);
    MT_ASSERT_EQ(quiz.correct(), 1u);
    quiz.reveal();
    quiz.answer(true);
    MT_ASSERT(!quiz.revealed());
    MT_ASSERT_EQ(quiz.answered(), 2u);

    quiz.start(2);
    MT_ASSERT(!quiz.complete() && !quiz.revealed());
    MT_ASSERT_EQ(quiz.answered(), 0u);
    MT_ASSERT_EQ(quiz.correct(), 0u);
    quiz.start(0);
    MT_ASSERT_EQ(quiz.total(), 0u);
    MT_ASSERT(!quiz.complete());
}

MT_TEST(offline_coach_and_ground_truth_prompt) {
    std::filesystem::path root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    SyntheticPersonalKbDir synth_pkb;
    KbConfig cfg;
    cfg.enable_personal_live_override = false;
    cfg.personal_builtin_dir = synth_pkb.dir;
    cfg.general_builtin_dir = root / "data" / "builtin_kb";

    KnowledgeBase kb;
    kb.reload(cfg, "sichuan");
    SichuanRuleset rules;

    TableScenario sc;
    sc.id = "t1";
    sc.title = "测试四人抬轿";
    sc.turn = 6;
    sc.self_void_suit = Suit::Wan;
    sc.self_hand = parse_hand("111p 999p 111s 45p 78s 2s").value();
    sc.opponents[0].seat = 1; sc.opponents[0].name = "下家"; sc.opponents[0].void_suit = Suit::Wan;
    sc.opponents[1].seat = 2; sc.opponents[1].name = "对家"; sc.opponents[1].void_suit = Suit::Tong;
    sc.opponents[2].seat = 3; sc.opponents[2].name = "上家"; sc.opponents[2].void_suit = Suit::Tiao;

    auto rev = OfflineCoach::review_discard(sc, make_tile(Suit::Tiao, 2), rules, kb, KbMountMode::PersonalFirstWithBuiltin);
    MT_ASSERT_EQ(static_cast<int>(rev.grade), static_cast<int>(VerdictGrade::Optimal));
    MT_ASSERT(!rev.kb_citations.primary.empty());

    auto msgs = PromptBuilder::build_initial_messages(sc, rev);
    MT_ASSERT_EQ(msgs.size(), size_t{2});
    MT_ASSERT(msgs[0].content.find("Ground Truth") != std::string::npos);
    MT_ASSERT(msgs[1].content.find("8门") != std::string::npos);
}

MT_TEST(srs_sm2_schedule_and_persistence) {
    ReviewProgress p;
    p.card_uuid = "card_1";

    auto p1 = SrsScheduler::apply_review(p, ReviewGrade::Good, 100000);
    MT_ASSERT_EQ(p1.repetitions, 1);
    MT_ASSERT_EQ(p1.interval_days, 1);
    MT_ASSERT(p1.dirty);

    auto p2 = SrsScheduler::apply_review(p1, ReviewGrade::Good, 200000);
    MT_ASSERT_EQ(p2.repetitions, 2);
    MT_ASSERT_EQ(p2.interval_days, 6);

    auto p3 = SrsScheduler::apply_review(p2, ReviewGrade::Again, 300000);
    MT_ASSERT_EQ(p3.repetitions, 0);
    MT_ASSERT_EQ(p3.interval_days, 0);
    MT_ASSERT_EQ(p3.wrong_count, 1);
    MT_ASSERT_EQ(p3.next_review_at, int64_t{300600});

    // Persistence round-trip in temp directory
    auto tmp_dir = std::filesystem::temp_directory_path() / "mt_test_srs_repo";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    {
        LocalJsonDeckRepository repo(tmp_dir);
        MemoryCard card;
        card.uuid = "card_1";
        card.deck_id = "deck_user_mistakes";
        card.title = "测试错题";
        card.hand_code = "45p 78s";
        card.dirty = true;
        repo.upsert_card(card);
        repo.save_progress(p2);
        MT_ASSERT(repo.save());
    }
    {
        LocalJsonDeckRepository repo2(tmp_dir);
        MT_ASSERT(repo2.load());
        auto loaded = repo2.get_card("card_1");
        MT_ASSERT(loaded.has_value());
        MT_ASSERT_EQ(loaded->title, std::string("测试错题"));
        auto lp = repo2.get_progress("card_1");
        MT_ASSERT_EQ(lp.interval_days, 6);
        MT_ASSERT_EQ(lp.repetitions, 2);
    }
    std::filesystem::remove_all(tmp_dir, ec);
}

MT_TEST(deck_ruleset_scoping_and_legacy_label_migration_are_lossless) {
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    const auto tmp_dir = std::filesystem::temp_directory_path() /
        ("mt_scope_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "userdata", ec);

    // Seed a legacy persisted store containing the old Sichuan-specific deck label & unscoped legacy cards
    {
        LocalJsonDeckRepository legacy(tmp_dir / "userdata");
        StudyDeck old_adv;
        old_adv.uuid = "deck_builtin_advanced";
        old_adv.name = "通用进阶 · 川麻与牌理";
        old_adv.description = "源自《通用进阶》定缺与换三张闪卡";
        old_adv.source_layer = CardSourceLayer::BuiltinKb;
        legacy.upsert_deck(old_adv);
        MT_ASSERT(legacy.save());
    }

    int adv_sichuan_count = 0;
    {
        AppController app(tmp_dir);
        app.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
        app.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
        app.config().knowledge.enable_personal_live_override = false;
        app.config().ruleset_id = "sichuan";
        app.initialize();

        const auto decks = app.deck_repo().list_decks();
        MT_ASSERT_EQ(decks[1].uuid, "deck_builtin_advanced");
        MT_ASSERT_EQ(decks[1].name, "通用进阶 · 牌理与实战");
        MT_ASSERT(decks[1].description.find("定缺") == std::string::npos);

        MT_ASSERT_EQ(app.deck_repo().compute_stats("deck_builtin_beginner").total_cards, 33);
        adv_sichuan_count = app.deck_repo().compute_stats("deck_builtin_advanced").total_cards;
        MT_ASSERT(adv_sichuan_count >= 25);

        // Grade a Sichuan beginner card and bookmark a Sichuan drill scenario as mistake
        app.grade_memory_card("seed_b_sc_beginner_01_exchange_1", ReviewGrade::Good);
        app.start_drill(DrillMode::Dingque, PhaseFilter::Any, false);
        app.submit_dingque(Suit::Wan);
        MT_ASSERT(app.bookmark_current_to_mistakes());
        MT_ASSERT_EQ(app.deck_repo().compute_stats("deck_user_mistakes").total_cards, 1);

        // Switching to General must filter out Sichuan cards cleanly (3 lessons -> 21 beginner cards)
        app.switch_ruleset("general");
        MT_ASSERT_EQ(app.deck_repo().compute_stats("deck_builtin_beginner").total_cards, 21);
        const int adv_general_count = app.deck_repo().compute_stats("deck_builtin_advanced").total_cards;
        MT_ASSERT(adv_general_count > 0 && adv_general_count < adv_sichuan_count);
        MT_ASSERT_EQ(app.deck_repo().compute_stats("deck_user_mistakes").total_cards, 0);
        app.save_config();
    }

    // Re-load from disk and verify Sichuan cards, mistakes, and SRS progress were NEVER dropped!
    {
        AppController reloaded(tmp_dir);
        reloaded.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
        reloaded.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
        reloaded.config().knowledge.enable_personal_live_override = false;
        reloaded.initialize();
        MT_ASSERT_EQ(reloaded.deck_repo().compute_stats("deck_builtin_beginner").total_cards, 21);

        reloaded.switch_ruleset("sichuan");
        MT_ASSERT_EQ(reloaded.deck_repo().compute_stats("deck_builtin_beginner").total_cards, 33);
        MT_ASSERT_EQ(reloaded.deck_repo().compute_stats("deck_builtin_advanced").total_cards, adv_sichuan_count);
        MT_ASSERT_EQ(reloaded.deck_repo().compute_stats("deck_user_mistakes").total_cards, 1);
        MT_ASSERT_EQ(reloaded.deck_repo().get_progress("seed_b_sc_beginner_01_exchange_1").repetitions, 1);
    }

    std::filesystem::remove_all(tmp_dir, ec);
}

MT_TEST(single_file_master_kb_chinese_tags_leaf_chunking_and_two_melds_audit) {
    // 1. Verify Chinese tag alias resolution & space-tolerant tile code parsing
    MT_ASSERT_EQ(resolve_canonical_tag_id("对对胡转章"), std::string("duiduihu_pivot"));
    MT_ASSERT_EQ(resolve_canonical_tag_id("单调将"), std::string("tanki_priority"));
    MT_ASSERT_EQ(resolve_canonical_tag_id("筋线口诀"), std::string("suji_147_258_369"));
    MT_ASSERT_EQ(resolve_canonical_tag_id("先拆边后拆卡"), std::string("edge_before_kanchan"));
    MT_ASSERT_EQ(resolve_canonical_tag_id("精算与期望"), std::string("exact_counting_ev"));
    MT_ASSERT_EQ(resolve_canonical_tag_id("siren_taijiao"), std::string("siren_taijiao"));
    MT_ASSERT_EQ(resolve_personal_deck_id("核心牌型"), std::string("deck_personal_tenpai"));
    MT_ASSERT_EQ(resolve_personal_deck_id("口诀策略"), std::string("deck_personal_koujue"));

    MT_ASSERT_EQ(parse_strict_tile_code("34567 万 + 78 筒").size(), 7u);
    MT_ASSERT_EQ(parse_strict_tile_code("45 筒 +78 条").size(), 4u);
    MT_ASSERT(parse_strict_tile_code("34 56万").empty());

    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    const auto tmp_dir = std::filesystem::temp_directory_path() /
        ("mt_master_kb_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    std::filesystem::create_directories(tmp_dir, ec);

    const std::string master_doc =
        "# 00 雀理手札-川麻\n\n"
        "口径总说明：纯摸机会数与含碰机会数本质不同。\n\n"
        "## 一、必记牌型\n\n"
        "### 1.1 四人抬轿\n\n"
        "<!-- mt: 牌组=核心牌型; 标签=四人抬轿,一进听分级; 权重=96 -->\n\n"
        "| 牌组结构 | 结构名称 | 进张集合 | 进张门数 | 纯摸机会数 | 含碰机会数 |\n"
        "| --- | --- | --- | --- | --- | --- |\n"
        "| 45 筒 + 78 条 | 双面搭+双面搭 | 3456筒+6789条 | 8 | 28 | 28 |\n\n"
        "### 1.2 强靠成牌结构\n\n"
        "<!-- mt: 牌组=核心牌型; 标签=强靠对,重叠进张; 权重=90; 验算=两副面子 -->\n\n"
        "| 分类 | 局部手牌 | 出牌 | 靠成牌进张 | 门数 | 纯摸机会数 | 含碰机会数 |\n"
        "| --- | --- | --- | --- | --- | --- | --- |\n"
        "| 321结构 | 333445条 | 原始结构 | 23456条 | 5 | 14 | 20 |\n"
        "| 321结构 | 33344条 | 出5条 | 4条 | 1 | 2 | 8 |\n"
        "| 321结构 | 33345条 | 出4条 | 36条 | 2 | 5 | 5 |\n\n"
        "## 二、听牌与选叫\n\n"
        "### 2.1 复合型听牌\n\n"
        "<!-- mt: 牌组=核心牌型; 标签=听牌牌型,多面听形; 权重=98 -->\n\n"
        "| 牌组结构 | 结构名称 | 听牌集合 | 听牌门数 | 纯摸机会数 |\n"
        "| --- | --- | --- | --- | --- |\n"
        "| 2223345万 | 暗刻+边肚 | 1346万 | 4 | 13 |\n\n"
        "### 2.2 单调将选择原则\n\n"
        "<!-- mt: 牌组=口诀策略; 标签=单调将; 权重=96 -->\n\n"
        "中盘有缺门优势优先留缺门，尾盘看拦截密度。\n\n"
        "#### 进阶路线图\n\n"
        "```mermaid\n"
        "flowchart LR\n"
        "    A[二进听] --> B[一进听]\n"
        "```\n\n"
        "## 三、实战决策\n\n"
        "### 3.1 清一色可行性评估\n\n"
        "<!-- mt: 牌组=口诀策略; 标签=清一色转章; 权重=96 -->\n\n"
        "目标花色 8 张以上为硬门槛。\n";

    {
        std::ofstream ofs(tmp_dir / AppConfig::utf8_to_path("00 雀理手札-川麻.md"), std::ios::binary);
        ofs << master_doc;
    }

    KbConfig cfg;
    cfg.enable_personal_live_override = true;
    cfg.personal_live_dir = tmp_dir;
    cfg.personal_builtin_dir = source_root / "data/personal_kb";
    cfg.general_builtin_dir = source_root / "data/builtin_kb";

    KnowledgeBase kb;
    kb.reload(cfg, "sichuan");
    MT_ASSERT(kb.diagnostics().personal_live_active);
    MT_ASSERT_EQ(kb.diagnostics().personal_file_count, 1);
    MT_ASSERT_EQ(kb.diagnostics().personal_entry_count, 6); // preamble + 5 leaf ### sections

    // Leaf-level precision: querying 单调将 / tanki_priority hits ONLY 2.2 first (not the whole chapter)
    const auto q_tanki = kb.query_by_tags({"单调将"}, "sichuan", KbMountMode::PersonalOnly);
    MT_ASSERT_EQ(q_tanki.primary.size(), 1u);
    MT_ASSERT_EQ(q_tanki.primary.front().heading, std::string("2.2 单调将选择原则"));
    MT_ASSERT(q_tanki.primary.front().body.find("<!--") == std::string::npos);

    const auto q_qing = kb.query_by_tags({"qingyise_pivot"}, "sichuan", KbMountMode::PersonalOnly);
    MT_ASSERT_EQ(q_qing.primary.size(), 1u);
    MT_ASSERT_EQ(q_qing.primary.front().heading, std::string("3.1 清一色可行性评估"));

    // Table audit must validate BOTH standard rows (45筒+78条, 2223345万) AND 验算=两副面子 rows (321)!
    SichuanRuleset rules;
    const auto audit = kb.verify_all_tables(rules);
    int personal_matches = 0;
    int personal_mismatches = 0;
    for (const auto& row : audit) {
        if (row.layer == KbLayer::PersonalLive) {
            if (row.status == TableAuditStatus::Match) ++personal_matches;
            else ++personal_mismatches;
        }
    }
    MT_ASSERT_EQ(personal_matches, 5);
    MT_ASSERT_EQ(personal_mismatches, 0);

    // Single-file master guide splits cleanly into BOTH decks and promotes chapters into lesson tabs!
    const auto tenpai_lessons = build_deck_lessons(kb, "deck_personal_tenpai");
    MT_ASSERT_EQ(tenpai_lessons.size(), 2u);
    MT_ASSERT_EQ(tenpai_lessons[0].title, std::string("一、必记牌型"));
    MT_ASSERT_EQ(tenpai_lessons[1].title, std::string("二、听牌与选叫"));
    MT_ASSERT(!tenpai_lessons[0].flashcards.empty());
    MT_ASSERT(!tenpai_lessons[1].flashcards.empty());
    // Spaced tile cell "45 筒 + 78 条" must still produce vector tile samples!
    const auto tbl_it = std::ranges::find(tenpai_lessons[0].topics[0].blocks, BeginnerBlockKind::Table, &BeginnerBlock::kind);
    MT_ASSERT(tbl_it != tenpai_lessons[0].topics[0].blocks.end());
    MT_ASSERT_EQ(tbl_it->table_cell_samples[1][0].size(), 1u);
    MT_ASSERT_EQ(tbl_it->table_cell_samples[1][0][0].tiles.size(), 4u);

    const auto koujue_lessons = build_deck_lessons(kb, "deck_personal_koujue");
    MT_ASSERT(koujue_lessons.size() >= 2u);
    // Verify #### and ```mermaid rendered cleanly without raw code markers
    bool saw_minor_sub = false;
    bool saw_mermaid_arrow = false;
    for (const auto& lesson : koujue_lessons) {
        for (const auto& topic : lesson.topics) {
            for (const auto& blk : topic.blocks) {
                MT_ASSERT(blk.text.find("```") == std::string::npos);
                MT_ASSERT(blk.text.find("flowchart") == std::string::npos);
                MT_ASSERT(blk.text.find("<!--") == std::string::npos);
                if (blk.kind == BeginnerBlockKind::Subheading && blk.nested && blk.text == "进阶路线图") {
                    saw_minor_sub = true;
                }
                if (blk.kind == BeginnerBlockKind::Bullet && blk.text.find("二进听 → 一进听") != std::string::npos) {
                    saw_mermaid_arrow = true;
                }
            }
        }
    }
    MT_ASSERT(saw_minor_sub);
    MT_ASSERT(saw_mermaid_arrow);

    // Stable flashcard UUIDs: inserting a new section above must NOT alter existing card UUIDs!
    std::string tenpai_card_uuid_before;
    for (const auto& c : kb.extract_seed_flashcards()) {
        if (c.hand_code == "2223345m") tenpai_card_uuid_before = c.uuid;
    }
    MT_ASSERT(!tenpai_card_uuid_before.empty());

    {
        std::ofstream ofs(tmp_dir / AppConfig::utf8_to_path("00 雀理手札-川麻.md"), std::ios::binary);
        ofs << "# 00 雀理手札-川麻\n\n## 零、新增前置章\n\n### 0.1 占位原则\n\n<!-- mt: 牌组=口诀策略; 标签=定缺决策 -->\n\n占位说明。\n\n"
            << master_doc.substr(master_doc.find("## 一、"));
    }
    kb.reload(cfg, "sichuan");
    std::string tenpai_card_uuid_after;
    for (const auto& c : kb.extract_seed_flashcards()) {
        if (c.hand_code == "2223345m") tenpai_card_uuid_after = c.uuid;
    }
    MT_ASSERT_EQ(tenpai_card_uuid_before, tenpai_card_uuid_after);

    std::filesystem::remove_all(tmp_dir, ec);
}

MT_TEST(two_volume_personal_kb_refresh_pruning_peng_metric_and_overview_tab) {
    const auto tmp_root = std::filesystem::temp_directory_path() /
        ("mt_two_vol_kb_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto pkb_dir = tmp_root / "userdata/personal_kb";
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    std::filesystem::create_directories(pkb_dir);

    // Phase 1: seed legacy split notes so we can verify stale-card pruning vs reviewed-card preservation
    {
        std::ofstream ofs(pkb_dir / AppConfig::utf8_to_path("旧笔记.md"), std::ios::binary);
        ofs << "## 旧口诀一\n\n未复习旧条目的内容。\n\n"
               "## 旧口诀二\n\n已复习旧条目的内容。\n";
    }

    AppController app(tmp_root);
    app.config().knowledge.personal_live_dir = pkb_dir;
    app.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
    app.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
    app.config().knowledge.enable_personal_live_override = true;
    app.initialize();

    std::string unreviewed_old_uuid;
    std::string reviewed_old_uuid;
    for (const auto& c : app.deck_repo().list_cards("")) {
        if (c.source_doc == "旧笔记.md" && c.title == "旧口诀一") unreviewed_old_uuid = c.uuid;
        if (c.source_doc == "旧笔记.md" && c.title == "旧口诀二") reviewed_old_uuid = c.uuid;
    }
    MT_ASSERT(!unreviewed_old_uuid.empty());
    MT_ASSERT(!reviewed_old_uuid.empty());

    ReviewProgress prog = app.deck_repo().get_progress(reviewed_old_uuid);
    prog.repetitions = 1;
    prog.interval_days = 1;
    app.deck_repo().save_progress(prog);

    // Phase 2: replace with Plan A two-volume layout (with overview guides, quick-notes, dual-metric & Qingyise tables)
    std::error_code ec;
    std::filesystem::remove(pkb_dir / AppConfig::utf8_to_path("旧笔记.md"), ec);
    {
        std::ofstream ofs(pkb_dir / AppConfig::utf8_to_path("00 雀理牌效-川麻.md"), std::ios::binary);
        ofs << "# 00 雀理牌效-川麻\n\n"
               "<!-- mt: 牌组=核心牌型; 权重=60 -->\n\n"
               "开篇速记导览（实战前 30 秒速览）：\n\n"
               "| 维度 | 核心速记框架 |\n"
               "| --- | --- |\n"
               "| 拆搭五开关 | 定缺、数搭、四张形、对子数、绝对听牌红线 |\n\n"
               "## 一、必记牌型\n\n"
               "### 1.1 强靠对结构\n\n"
               "<!-- mt: 牌组=核心牌型; 标签=强靠对,边肚与大肚; 权重=94 -->\n\n"
               "速记：含双对 221/212 靠碰称王（含碰 20/24）。\n\n"
               "| 牌组结构 | 结构名称 | 进张集合 | 进张门数 | 纯摸机会数 | 含碰机会数 |\n"
               "| --- | --- | --- | --- | --- | --- |\n"
               "| 45566筒 | 221结构 | 356筒 | 3 | 8 | 20 |\n"
               "| 34456条 | 1211结构 | 3467条 | 4 | 12 | 12 |\n\n"
               "## 二、多面听与清一色\n\n"
               "### 2.1 清一色高面听\n\n"
               "<!-- mt: 牌组=核心牌型; 标签=听牌牌型,多面听形,清一色转章; 权重=94 -->\n\n"
               "速记：唯九莲宝灯真听 9 门，余张均为 23 张。\n\n"
               "| 牌组结构 | 结构名称 | 听牌集合 | 听牌门数 | 纯摸机会数 | 辨析 |\n"
               "| --- | --- | --- | --- | --- | --- |\n"
               "| 1112345678999筒 | 九莲宝灯 | 123456789筒 | 9 | 23 | 唯一九门 |\n"
               "| 2344445677778筒 | 二到八配四七暗刻 | 235689筒 | 6 | 19 | 易错六门 |\n";
    }
    {
        std::ofstream ofs(pkb_dir / AppConfig::utf8_to_path("01 博弈算牌-川麻.md"), std::ios::binary);
        ofs << "# 01 博弈算牌-川麻\n\n"
               "<!-- mt: 牌组=口诀策略; 权重=60 -->\n\n"
               "开篇速记导览（实战前 30 秒速览）：\n\n"
               "| 维度 | 核心速记框架 |\n"
               "| --- | --- |\n"
               "| 阶段与止损 | 前中后末四阶段动态切换攻防 |\n\n"
               "## 一、阶段与攻防\n\n"
               "### 1.1 牌局四阶段划分\n\n"
               "<!-- mt: 牌组=口诀策略; 标签=残局查叫,防守退避; 权重=92 -->\n\n"
               "速记：川麻 108 张余 55 张，分前中后末四期。\n\n"
               "正文初版说明。\n\n"
               "## 二、控牌与盯防\n\n"
               "### 2.1 分类控牌技巧\n\n"
               "<!-- mt: 牌组=口诀策略; 标签=高危生张,防守退避; 权重=93 -->\n\n"
               "速记：中盘不见幺九防对，末期不见二八防拆 5 诱骗。\n\n"
               "分类控牌正文。\n";
    }

    app.reload_knowledge_base();

    // Unreviewed stale seed card pruned; reviewed stale seed card preserved
    MT_ASSERT(!app.deck_repo().get_card(unreviewed_old_uuid).has_value());
    MT_ASSERT(app.deck_repo().get_card(reviewed_old_uuid).has_value());
    MT_ASSERT_EQ(app.deck_repo().get_progress(reviewed_old_uuid).repetitions, 1);

    // Table audit passes 100% on dual-metric and 13-tile Qingyise rows
    SichuanRuleset sc_rules;
    const auto audit = app.knowledge_base().verify_all_tables(sc_rules);
    int personal_audit_rows = 0;
    for (const auto& row : audit) {
        MT_ASSERT(row.status == TableAuditStatus::Match);
        if (row.layer == KbLayer::PersonalLive) ++personal_audit_rows;
    }
    MT_ASSERT_EQ(personal_audit_rows, 4);

    // Flashcard answers surface 含碰机会数 ONLY when it differs from 纯摸机会数
    bool saw_221_dual = false;
    bool saw_1211_pure = false;
    std::string stage_card_uuid;
    for (const auto& c : app.deck_repo().list_cards("")) {
        if (c.hand_code == "45566p") {
            MT_ASSERT(c.answer_text.find("纯摸 8 张 / 含碰 20 机会") != std::string::npos);
            saw_221_dual = true;
        } else if (c.hand_code == "34456s") {
            MT_ASSERT(c.answer_text.find("纯摸 12 张") != std::string::npos);
            MT_ASSERT(c.answer_text.find("含碰") == std::string::npos);
            saw_1211_pure = true;
        } else if (c.source_doc == "01 博弈算牌-川麻.md" && c.title == "1.1 牌局四阶段划分") {
            stage_card_uuid = c.uuid;
            MT_ASSERT(c.answer_text.find("正文初版说明") != std::string::npos);
        }
    }
    MT_ASSERT(saw_221_dual);
    MT_ASSERT(saw_1211_pure);
    MT_ASSERT(!stage_card_uuid.empty());

    // Both decks dynamically adopt their single-file note titles
    std::string tenpai_deck_name;
    std::string koujue_deck_name;
    for (const auto& d : app.deck_repo().list_decks()) {
        if (d.uuid == "deck_personal_tenpai") tenpai_deck_name = d.name;
        if (d.uuid == "deck_personal_koujue") koujue_deck_name = d.name;
    }
    MT_ASSERT_EQ(tenpai_deck_name, std::string("雀理牌效-川麻"));
    MT_ASSERT_EQ(koujue_deck_name, std::string("博弈算牌-川麻"));

    // Both decks split cleanly into 3 tabs starting with "速记导览"
    const auto tenpai_lessons = build_deck_lessons(app.knowledge_base(), "deck_personal_tenpai");
    MT_ASSERT_EQ(tenpai_lessons.size(), 3u);
    MT_ASSERT_EQ(tenpai_lessons[0].title, std::string("速记导览"));
    MT_ASSERT_EQ(tenpai_lessons[1].title, std::string("一、必记牌型"));
    MT_ASSERT_EQ(tenpai_lessons[2].title, std::string("二、多面听与清一色"));

    const auto koujue_lessons = build_deck_lessons(app.knowledge_base(), "deck_personal_koujue");
    MT_ASSERT_EQ(koujue_lessons.size(), 3u);
    MT_ASSERT_EQ(koujue_lessons[0].title, std::string("速记导览"));
    MT_ASSERT_EQ(koujue_lessons[1].title, std::string("一、阶段与攻防"));
    MT_ASSERT_EQ(koujue_lessons[2].title, std::string("二、控牌与盯防"));

    // Phase 3: editing a note refreshes matching card answer_text while preserving SRS progress
    ReviewProgress stage_prog = app.deck_repo().get_progress(stage_card_uuid);
    stage_prog.repetitions = 3;
    stage_prog.interval_days = 7;
    app.deck_repo().save_progress(stage_prog);
    {
        std::ofstream ofs(pkb_dir / AppConfig::utf8_to_path("01 博弈算牌-川麻.md"), std::ios::binary);
        ofs << "# 01 博弈算牌-川麻\n\n"
               "<!-- mt: 牌组=口诀策略; 权重=60 -->\n\n"
               "开篇速记导览（实战前 30 秒速览）：\n\n"
               "## 一、阶段与攻防\n\n"
               "### 1.1 牌局四阶段划分\n\n"
               "<!-- mt: 牌组=口诀策略; 标签=残局查叫,防守退避; 权重=92 -->\n\n"
               "速记：更新后的四阶段速记要点。\n\n"
               "## 二、控牌与盯防\n\n"
               "### 2.1 分类控牌技巧\n\n"
               "<!-- mt: 牌组=口诀策略; 标签=高危生张,防守退避; 权重=93 -->\n\n"
               "速记：中盘不见幺九防对。\n";
    }
    app.reload_knowledge_base();
    const auto refreshed = app.deck_repo().get_card(stage_card_uuid);
    MT_ASSERT(refreshed.has_value());
    MT_ASSERT(refreshed->answer_text.find("更新后的四阶段速记要点") != std::string::npos);
    MT_ASSERT_EQ(app.deck_repo().get_progress(stage_card_uuid).repetitions, 3);
    MT_ASSERT_EQ(app.deck_repo().get_progress(stage_card_uuid).interval_days, 7);

    // Citation summaries must NEVER leak raw Markdown table pipes, <br>, backticks, or dangling table intros;
    // and 222677万 11123778条 must NOT falsely trigger 边肚 (from 11123), 七人抬轿 (has 2 pairs), or peng chapters.
    for (const auto& e : app.knowledge_base().all_entries()) {
        MT_ASSERT(e.summary.find("| ") == std::string::npos);
        MT_ASSERT(e.summary.find("<br>") == std::string::npos);
        MT_ASSERT(e.summary.find('`') == std::string::npos);
        MT_ASSERT(e.summary.find("如下：") == std::string::npos);
        MT_ASSERT(e.summary.find("下表") == std::string::npos);
    }
    const auto puzzle1_hand = parse_hand("222677m 11123778s");
    MT_ASSERT(puzzle1_hand.has_value());
    const auto blk = analyze_hand_blocks(*puzzle1_hand, Suit::Tong);
    MT_ASSERT(!blk.has_biandu);
    MT_ASSERT(!blk.has_qiren_taijiao);
    MT_ASSERT(blk.has_liangduiban);

    // Pure-hand discard review must NEVER cite peng/defense/river chapters even when high priority.
    {
        std::ofstream ofs(pkb_dir / AppConfig::utf8_to_path("00 雀理牌效-川麻.md"), std::ios::binary | std::ios::app);
        ofs << "\n### 1.2 拆搭行牌口诀\n\n"
               "<!-- mt: 牌组=核心牌型; 标签=对子口诀,先拆边后拆卡; 权重=96 -->\n\n"
               "速记：1 定将、2 拆搭、3 拆对。\n\n"
               "核心口诀说明如下：\n\n"
               "| 结构 | 结论 |\n| --- | --- |\n| 两对 | 拆搭 |\n\n"
               "### 4.5 碰牌结构与八种纠结型\n\n"
               "<!-- mt: 牌组=核心牌型; 标签=碰牌纪律,对子口诀; 权重=99 -->\n\n"
               "速记：碰牌取舍口诀。\n\n"
               "碰牌汇总如下：\n";
    }
    app.reload_knowledge_base();
    TableScenario p1_sc;
    p1_sc.id = "chai_004";
    p1_sc.ruleset_id = "sichuan";
    p1_sc.mode = DrillMode::KoujueChaidada;
    p1_sc.pure_hand_mode = true;
    p1_sc.curated_puzzle_id = "chai_004";
    p1_sc.curated_category = "一向听拆搭";
    p1_sc.curated_topic_tag = "两对定将拆搭";
    p1_sc.self_void_suit = Suit::Tong;
    p1_sc.self_hand = *puzzle1_hand;
    p1_sc.rebuild_visible_pool(sc_rules.tile_space());
    const auto p1_rev = OfflineCoach::review_discard(
        p1_sc, make_tile(Suit::Wan, 7), sc_rules, app.knowledge_base(), KbMountMode::PersonalFirstWithBuiltin);
    MT_ASSERT(!p1_rev.kb_citations.primary.empty());
    bool cited_koujue = false;
    for (const auto& c : p1_rev.kb_citations.primary) {
        MT_ASSERT(c.heading.find("碰牌") == std::string::npos);
        MT_ASSERT(c.summary.find("如下：") == std::string::npos);
        if (c.heading.find("拆搭行牌口诀") != std::string::npos) cited_koujue = true;
    }
    MT_ASSERT(cited_koujue);

    std::filesystem::remove_all(tmp_root, ec);
}

MT_TEST(unified_kb_parser_supports_personal_qa_file_meta_and_legacy_uuid_migration) {
    MT_ASSERT_EQ(strip_heading_numbering("1.1 核心结论"), std::string_view("核心结论"));
    MT_ASSERT_EQ(strip_heading_numbering("2.3.1 记忆闪卡"), std::string_view("记忆闪卡"));
    MT_ASSERT_EQ(strip_heading_numbering("十二、牌墙基准"), std::string_view("牌墙基准"));
    MT_ASSERT(is_core_takeaway_heading("1.1 核心结论"));
    MT_ASSERT(is_core_takeaway_heading("核心结论"));
    MT_ASSERT(is_flashcards_heading("2.4 记忆闪卡"));
    MT_ASSERT(is_flashcard_block_marker("<!-- mt: 闪卡区 -->"));

    const auto tmp_root = std::filesystem::temp_directory_path() /
        ("mt_unified_kb_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto pkb_dir = tmp_root / "userdata/personal_kb";
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    std::filesystem::create_directories(pkb_dir);

    {
        std::ofstream ofs(pkb_dir / AppConfig::utf8_to_path("b_后置文件.md"), std::ios::binary);
        ofs << "# 后置文件\n\n"
               "<!-- mt: 课程=优先专题; 排序=5; 牌组=口诀策略; 切分=h2 -->\n\n"
               "## 一、自定义问答示范\n\n"
               "<!-- mt: 标签=定缺决策 -->\n\n"
               "### 1.1 核心结论\n\n"
               "定缺先看张数最少，再比较搭子完整度。\n\n"
               "<!-- mt: 闪卡区 -->\n\n"
               "- Q: 定缺张数相同时如何选择？\n"
               "- A: 优先保留已有顺子与中张双面搭的两门，缺掉边张多的一门。\n";
    }
    {
        std::ofstream ofs(pkb_dir / AppConfig::utf8_to_path("a_常规文件.md"), std::ios::binary);
        ofs << "# 常规文件\n\n"
               "<!-- mt: 课程=常规专题; 排序=20; 牌组=口诀策略 -->\n\n"
               "## 一、基础守则\n\n"
               "序盘先清缺再理搭。\n";
    }

    // Seed a legacy global-seq advanced card with SRS progress in memory_store.json before startup
    {
        LocalJsonDeckRepository legacy_repo(tmp_root / "userdata");
        legacy_repo.ensure_default_decks();
        MemoryCard old_card;
        old_card.uuid = "seed_b_cm_isolated_tile_order_99";
        old_card.deck_id = "deck_builtin_advanced";
        old_card.kind = CardKind::StaticPatternFlashcard;
        old_card.source_layer = CardSourceLayer::BuiltinKb;
        old_card.source_doc = "01_孤立牌与五搭六搭进阶.md";
        old_card.ruleset_scope = "common";
        old_card.title = "孤立牌价值排序与序盘舍牌顺序";
        old_card.question = "序盘手里有三张完全孤立的牌：`1筒`、`2条`、`5万`，在均非缺门的情况下应按什么顺序切出？";
        old_card.answer_text = "旧答案";
        legacy_repo.upsert_card(old_card);
        ReviewProgress old_prog;
        old_prog.card_uuid = old_card.uuid;
        old_prog.repetitions = 4;
        old_prog.interval_days = 15;
        old_prog.correct_count = 4;
        legacy_repo.save_progress(old_prog);
        legacy_repo.save();
    }

    AppController app(tmp_root);
    app.config().knowledge.personal_live_dir = pkb_dir;
    app.config().knowledge.personal_builtin_dir = source_root / "data/personal_kb";
    app.config().knowledge.general_builtin_dir = source_root / "data/builtin_kb";
    app.config().knowledge.enable_personal_live_override = true;
    app.initialize();

    // 1. File-level `课程` and `排序` override filename sorting, and `<!-- mt: 闪卡区 -->` is hidden from study guide
    const auto lessons = build_deck_lessons(app.knowledge_base(), "deck_personal_koujue");
    MT_ASSERT_EQ(lessons.size(), 2u);
    MT_ASSERT_EQ(lessons[0].title, std::string("优先专题"));
    MT_ASSERT_EQ(lessons[1].title, std::string("常规专题"));
    MT_ASSERT_EQ(lessons[0].flashcards.size(), 1u);
    MT_ASSERT(lessons[0].flashcards[0].uuid.rfind("seed_pq_", 0) == 0);
    for (const auto& blk : lessons[0].topics[0].blocks) {
        MT_ASSERT(blk.text.find("定缺张数相同时") == std::string::npos);
    }

    // 2. Legacy global-seq builtin card migrated losslessly to stable per-entry UUID without duplicates
    MT_ASSERT(!app.deck_repo().get_card("seed_b_cm_isolated_tile_order_99").has_value());
    MT_ASSERT(app.deck_repo().get_card("seed_b_cm_isolated_tile_order_1").has_value());
    const auto migrated = app.deck_repo().get_progress("seed_b_cm_isolated_tile_order_1");
    MT_ASSERT_EQ(migrated.repetitions, 4);
    MT_ASSERT_EQ(migrated.interval_days, 15);
    MT_ASSERT_EQ(migrated.correct_count, 4);

    std::error_code ec;
    std::filesystem::remove_all(tmp_root, ec);
}
