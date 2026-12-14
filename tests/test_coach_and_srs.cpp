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
        // The first advanced seed keeps its original sequence after introducing beginner cards.
        MT_ASSERT(advanced_ids.contains("seed_b_cm_isolated_tile_order_" + std::to_string(personal_card_count + 1)));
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
        MT_ASSERT_EQ(waits_topic.heading, "识别五种基本听口与多面听");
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
