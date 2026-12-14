#include "test_framework.hpp"

#include "app/config.hpp"
#include "coach/knowledge_base.hpp"
#include "core/shanten.hpp"
#include "core/shape_classifier.hpp"
#include "core/sichuan_ruleset.hpp"
#include "core/ukeire.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace mt;

MT_TEST(a7_notes_golden_siren_and_qiren_taijiao) {
    TileSpace sc_space{true, true, true, false};

    // 麻将必须记牌型.md Line 9: 45筒+78条 | 双面搭+双面搭 | 3456筒+6789条 | 8门 28张 | 优质 4门 (双面:4)
    auto siren = parse_hand("45筒+78条").value();
    auto uk4 = compute_ukeire(siren, sc_space, Suit::Wan, false, false, nullptr, true, 1);
    MT_ASSERT_EQ(uk4.shanten, 1);
    MT_ASSERT_EQ(uk4.theoretical_kinds, 8);
    MT_ASSERT_EQ(uk4.theoretical_count, 28);
    MT_ASSERT_EQ(uk4.good_shape_kinds, 4);
    MT_ASSERT_EQ(uk4.good_double_kinds, 4);

    // 麻将必须记牌型.md Line 30: 34567万+78筒 | 五连+双面搭 | 11门 37张 | 优质 8门 (双面:6, 三面:2)
    auto qiren = parse_hand("34567万+78筒").value();
    auto uk7 = compute_ukeire(qiren, sc_space, Suit::Tiao, false, false, nullptr, true, 2);
    MT_ASSERT_EQ(uk7.shanten, 1);
    MT_ASSERT_EQ(uk7.theoretical_kinds, 11);
    MT_ASSERT_EQ(uk7.theoretical_count, 37);
    MT_ASSERT_EQ(uk7.good_shape_kinds, 8);
    MT_ASSERT_EQ(uk7.good_double_kinds, 6);
    MT_ASSERT_EQ(uk7.good_triple_plus_kinds, 2);
}

MT_TEST(a7_notes_golden_tenpai_patterns) {
    TileSpace sc_space{true, true, true, false};

    auto check_wait = [&](const char* expr, int exp_kinds, int exp_count) {
        auto h = parse_hand(expr).value();
        auto uk = compute_ukeire(h, sc_space, Suit::None, false, false, nullptr, false, h.total_concealed() / 3);
        MT_ASSERT_EQ(uk.shanten, 0);
        MT_ASSERT_EQ(uk.theoretical_kinds, exp_kinds);
        MT_ASSERT_EQ(uk.theoretical_count, exp_count);
    };

    check_wait("4567万", 2, 6);           // 四连 -> 47万
    check_wait("3334万", 3, 11);          // 暗刻+单张 -> 245万
    check_wait("3335万", 2, 7);           // 暗刻+跳张 -> 45万
    check_wait("1234567万", 3, 9);        // 七连 -> 147万
    check_wait("2223445万", 3, 9);        // 暗刻+大肚 -> 346万
    check_wait("2223345万", 4, 13);       // 暗刻+边肚 -> 1346万 (solves 00 听牌牌型.md line 17 ??????)
    check_wait("2223456万", 5, 17);       // 暗刻+四连 -> 13467万
    check_wait("2223444万", 5, 13);       // 双暗刻夹单 -> 12345万
    check_wait("1112345678999万", 9, 23); // 纯正九莲 -> 1..9万
}

MT_TEST(shape_classifier_six_blocks_keep_three) {
    // 六搭牌 + 中对搭 233m + 边搭 12p + 2 对
    auto h = parse_hand("233m 45m 78m 12p 56p 77p 9p").value();
    auto blocks = analyze_hand_blocks(h, Suit::Tiao);
    MT_ASSERT(blocks.total_blocks >= 6);
    MT_ASSERT(blocks.pair_taatsu >= 1);
    MT_ASSERT(blocks.middle_pair_taatsu >= 1);

    auto tags = classify_discard_tags(h, make_tile(Suit::Wan, 3), make_tile(Suit::Tong, 1), Suit::Tiao, 1, 8, 28);
    bool found_six_blocks = false;
    for (const auto& t : tags) {
        if (t.tag_id == "six_blocks_keep_three") found_six_blocks = true;
    }
    MT_ASSERT(found_six_blocks);
}

MT_TEST(builtin_kb_tables_must_be_100_percent_mathematically_exact) {
    std::filesystem::path root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    const auto tmp_personal = std::filesystem::temp_directory_path() /
        ("mt_notes_audit_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(tmp_personal);
    {
        std::ofstream ofs(tmp_personal / AppConfig::utf8_to_path("麻将必须记牌型.md"), std::ios::binary);
        ofs << "# 麻将必须记牌型\n\n"
               "## 四人抬轿\n\n"
               "| 牌组结构 | 名称 | 进牌集合 | 进张门数 | 机会数 |\n"
               "| --- | --- | --- | --- | --- |\n"
               "| 45筒+78条 | 双面搭+双面搭 | 3456筒+6789条 | 8 | 28 |\n"
               "| 23345667万 | 双大肚 | 134568万 | 6 | 18 |\n"
               "| 11234556万 | 边肚+大肚 | 147+5万 | 4 | 11 |\n";
    }

    KbConfig cfg;
    cfg.enable_personal_live_override = false;
    cfg.personal_builtin_dir = tmp_personal;
    cfg.general_builtin_dir = root / "data" / "builtin_kb";

    KnowledgeBase kb;
    kb.reload(cfg, "sichuan");

    SichuanRuleset rules;
    auto audit = kb.verify_all_tables(rules);
    MT_ASSERT(!audit.empty());

    int builtin_checked = 0;
    int personal_checked = 0;
    int personal_skipped = 0;
    bool matched_siren = false;
    bool matched_shuangdadu = false;
    bool matched_biandu_dadu = false;
    for (const auto& row : audit) {
        if (row.layer == KbLayer::GeneralBuiltin) {
            builtin_checked++;
            if (row.status != TableAuditStatus::Match) {
                std::cerr << "Builtin KB table mismatch in " << row.source_file
                          << " [" << row.raw_hand_expr << "]: " << row.message << "\n";
            }
            MT_ASSERT_EQ(static_cast<int>(row.status), static_cast<int>(TableAuditStatus::Match));
        } else {
            personal_checked++;
            if (row.status == TableAuditStatus::Skipped) personal_skipped++;
            if (row.raw_hand_expr == "45筒+78条" && row.status == TableAuditStatus::Match) matched_siren = true;
            if (row.raw_hand_expr == "23345667万" && row.status == TableAuditStatus::Match) matched_shuangdadu = true;
            if (row.raw_hand_expr == "11234556万" && row.status == TableAuditStatus::Match) matched_biandu_dadu = true;
        }
    }
    // Verify all 11 builtin rows + synthetic personal table rows parsed cleanly without column-shift bugs
    MT_ASSERT(builtin_checked >= 11);
    MT_ASSERT_EQ(personal_checked, 3);
    MT_ASSERT_EQ(personal_skipped, 0);
    MT_ASSERT(matched_siren);
    MT_ASSERT(matched_shuangdadu);
    MT_ASSERT(matched_biandu_dadu);

    std::error_code ec;
    std::filesystem::remove_all(tmp_personal, ec);
}
