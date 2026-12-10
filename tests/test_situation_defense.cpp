#include "test_framework.hpp"

#include "core/sichuan_ruleset.hpp"
#include "core/sichuan_scoring.hpp"
#include "core/situation.hpp"

using namespace mt;

MT_TEST(opponent_early_void_and_qingyise_detection) {
    SichuanRuleset rules;
    TableScenario sc;
    sc.turn = 9;
    sc.self_void_suit = Suit::Tiao;
    sc.self_hand = parse_hand("123m 456m 45p 78p 22p 5m 8p").value();

    sc.opponents[0].seat = 1; sc.opponents[0].name = "下家"; sc.opponents[0].void_suit = Suit::Tiao;
    // Cleared void suit within turns 1-2 -> 天缺!
    sc.opponents[0].discards = {
        {make_tile(Suit::Tiao, 5), 1},
        {make_tile(Suit::Tiao, 9), 2},
        {make_tile(Suit::Tong, 1), 3},
        {make_tile(Suit::Tong, 8), 4}
    };
    // Two Peng melds in Wan -> 清一色/大番高危!
    sc.opponents[0].melds = {
        {MeldType::Peng, make_tile(Suit::Wan, 1), 2},
        {MeldType::Peng, make_tile(Suit::Wan, 9), 3}
    };
    sc.opponents[1].seat = 2; sc.opponents[1].name = "对家"; sc.opponents[1].void_suit = Suit::Wan;
    sc.opponents[2].seat = 3; sc.opponents[2].name = "上家"; sc.opponents[2].void_suit = Suit::Tong;

    sc.rebuild_visible_pool(rules.tile_space());
    analyze_opponents(sc);

    bool found_early_void = false;
    bool found_qingyise = false;
    for (const auto& th : sc.all_threats) {
        if (th.tag_id == "opponent_early_void") found_early_void = true;
        if (th.tag_id == "qingyise_threat" && th.dangerous_suit == Suit::Wan) found_qingyise = true;
    }
    MT_ASSERT(found_early_void);
    MT_ASSERT(found_qingyise);

    // Live 5m should be flagged HighDangerBigHand
    DiscardCandidate c_5m;
    c_5m.tile = make_tile(Suit::Wan, 5);
    evaluate_discard_safety(sc, c_5m.tile, c_5m);
    MT_ASSERT_EQ(static_cast<int>(c_5m.safety), static_cast<int>(SafetyLevel::HighDangerBigHand));
}

MT_TEST(wall_safety_and_must_clear_void_rule) {
    SichuanRuleset rules;
    TableScenario sc;
    sc.turn = 10;
    sc.self_void_suit = Suit::Tiao;
    // Still holds 1 void tile 5s -> must discard 5s first!
    sc.self_hand = parse_hand("123m 456m 789p 45p 88p 5s").value();
    sc.opponents[0].seat = 1; sc.opponents[0].name = "下家"; sc.opponents[0].void_suit = Suit::Wan;
    sc.opponents[1].seat = 2; sc.opponents[1].name = "对家"; sc.opponents[1].void_suit = Suit::Tong;
    sc.opponents[2].seat = 3; sc.opponents[2].name = "上家"; sc.opponents[2].void_suit = Suit::Tiao;

    // 4 visible 7p in rivers -> 8p / 9p become WallProtected!
    TileId p7 = make_tile(Suit::Tong, 7);
    sc.opponents[0].discards = {{p7, 1}, {p7, 2}};
    sc.opponents[1].discards = {{p7, 3}};
    // 4th 7p is in self_hand ("789p") -> total 4 visible!
    sc.rebuild_visible_pool(rules.tile_space());
    MT_ASSERT(sc.visible_pool.is_wall_protected(make_tile(Suit::Tong, 8), sc.self_hand));
    MT_ASSERT(sc.visible_pool.is_wall_protected(make_tile(Suit::Tong, 9), sc.self_hand));

    auto report = rules.analyze_discards(sc);
    MT_ASSERT(report.must_clear_void);
    MT_ASSERT_EQ(report.best_combined_tile, make_tile(Suit::Tiao, 5));
}

MT_TEST(sichuan_scoring_exact_fan_and_roots) {
    // 1. 平胡 (0 fan, 1x)
    {
        auto h = parse_hand("123m 456m 789p 234p 88p").value();
        auto v = evaluate_sichuan_win_fan(h, Suit::Tiao);
        MT_ASSERT(v.is_valid_win);
        MT_ASSERT_EQ(v.fan, 0);
        MT_ASSERT_EQ(v.roots, 0);
        MT_ASSERT_EQ(static_cast<int>(v.multiplier), 1);
    }
    // 2. 带1根平胡 (4 copies of 7m split as 567m + 777m -> 1 fan, 2x)
    {
        auto h = parse_hand("123m 567m 777m 234p 88p").value();
        auto v = evaluate_sichuan_win_fan(h, Suit::Tiao);
        MT_ASSERT(v.is_valid_win);
        MT_ASSERT_EQ(v.roots, 1);
        MT_ASSERT_EQ(v.fan, 1);
        MT_ASSERT_EQ(static_cast<int>(v.multiplier), 2);
    }
    // 3. 对对胡 (1 fan, 2x)
    {
        auto h = parse_hand("222m 555m 888p 333p 66p").value();
        auto v = evaluate_sichuan_win_fan(h, Suit::Tiao);
        MT_ASSERT(v.is_valid_win);
        MT_ASSERT(v.is_duiduihu);
        MT_ASSERT_EQ(v.fan, 1);
    }
    // 4. 清一色平胡 (2 fan, 4x)
    {
        auto h = parse_hand("123m 456m 789m 234m 88m").value();
        auto v = evaluate_sichuan_win_fan(h, Suit::Tiao);
        MT_ASSERT(v.is_valid_win);
        MT_ASSERT(v.is_qingyise);
        MT_ASSERT_EQ(v.fan, 2);
        MT_ASSERT_EQ(static_cast<int>(v.multiplier), 4);
    }
    // 5. 暗七对 (2 fan, 4x) & 龙七对 (3 fan, 8x) & 清一色双龙七对 (capped 32x, fan=6)
    {
        auto qd = parse_hand("11m 33m 55m 77m 22p 44p 88p").value();
        auto vqd = evaluate_sichuan_win_fan(qd, Suit::Tiao);
        MT_ASSERT(vqd.is_valid_win);
        MT_ASSERT(vqd.is_qidui);
        MT_ASSERT_EQ(vqd.fan, 2);
        MT_ASSERT_EQ(static_cast<int>(vqd.multiplier), 4);

        auto lqd = parse_hand("11m 33m 6666m 22p 44p 88p").value();
        auto vlqd = evaluate_sichuan_win_fan(lqd, Suit::Tiao);
        MT_ASSERT(vlqd.is_valid_win);
        MT_ASSERT(vlqd.is_qidui);
        MT_ASSERT_EQ(vlqd.roots, 1);
        MT_ASSERT_EQ(vlqd.fan, 3);
        MT_ASSERT_EQ(static_cast<int>(vlqd.multiplier), 8);

        auto qlqd = parse_hand("1111m 3333m 55m 77m 99m").value();
        auto vqlqd = evaluate_sichuan_win_fan(qlqd, Suit::Tiao);
        MT_ASSERT(vqlqd.is_valid_win);
        MT_ASSERT(vqlqd.is_qingyise);
        MT_ASSERT(vqlqd.is_qidui);
        MT_ASSERT_EQ(vqlqd.roots, 2);
        MT_ASSERT_EQ(vqlqd.fan, 6);
        MT_ASSERT_EQ(static_cast<int>(vqlqd.multiplier), 32);
    }
    // 6. 金钩钓 (4 Peng melds + pair -> 对对胡+1 + 金钩钓+1 = 2 fan, 4x) & 带幺九 (2 fan)
    {
        Hand jgd = parse_hand("55p").value();
        jgd.melds.push_back({MeldType::Peng, make_tile(Suit::Wan, 2), 1});
        jgd.melds.push_back({MeldType::Peng, make_tile(Suit::Wan, 6), 2});
        jgd.melds.push_back({MeldType::Peng, make_tile(Suit::Tong, 3), 3});
        jgd.melds.push_back({MeldType::Peng, make_tile(Suit::Tong, 8), 1});
        auto vj = evaluate_sichuan_win_fan(jgd, Suit::Tiao);
        MT_ASSERT(vj.is_valid_win);
        MT_ASSERT(vj.is_duiduihu);
        MT_ASSERT(vj.is_jingoudiao);
        MT_ASSERT_EQ(vj.fan, 2);

        auto dyj = parse_hand("123m 789m 123p 789p 99p").value();
        auto vd = evaluate_sichuan_win_fan(dyj, Suit::Tiao);
        MT_ASSERT(vd.is_valid_win);
        MT_ASSERT(vd.is_daiyaojiu);
        MT_ASSERT_EQ(vd.fan, 2);
    }
    // 7. Void suit tile present -> NOT a valid Sichuan win
    {
        auto bad = parse_hand("123m 456m 789p 234s 88p").value();
        auto vb = evaluate_sichuan_win_fan(bad, Suit::Tiao);
        MT_ASSERT(!vb.is_valid_win);
    }
}

MT_TEST(tsumogiri_reading_signals_and_safety) {
    SichuanRuleset rules;
    TableScenario sc;
    sc.turn = 11;
    sc.self_void_suit = Suit::Tiao;
    sc.self_hand = parse_hand("123m 456m 789p 45p 88p 5m").value();

    // Opp 0: consecutive tsumogiri (3 in a row) -> 连摸切疑听 + suspected_tenpai
    sc.opponents[0].seat = 1; sc.opponents[0].name = "下家"; sc.opponents[0].void_suit = Suit::Tiao;
    sc.opponents[0].discards = {
        {make_tile(Suit::Tiao, 1), 1, false},
        {make_tile(Suit::Tiao, 9), 2, false},
        {make_tile(Suit::Wan, 1),  3, true},
        {make_tile(Suit::Tong, 9), 4, true},
        {make_tile(Suit::Wan, 8),  5, true}
    };

    // Opp 1: >=2 tsumogiri followed by sudden non-void hand-cut -> 摸切转手切 (severity 3) + suspected_tenpai
    sc.opponents[1].seat = 2; sc.opponents[1].name = "对家"; sc.opponents[1].void_suit = Suit::Tiao;
    sc.opponents[1].discards = {
        {make_tile(Suit::Tiao, 2), 1, false},
        {make_tile(Suit::Wan, 2),  2, true},
        {make_tile(Suit::Tong, 1), 3, true},
        {make_tile(Suit::Wan, 4),  4, false}
    };

    // Opp 2: early core middle (5m) hand-cut on turn 2 with 0 Tong discards -> 早切中张 (danger_suit = Tong)
    sc.opponents[2].seat = 3; sc.opponents[2].name = "上家"; sc.opponents[2].void_suit = Suit::Tiao;
    sc.opponents[2].discards = {
        {make_tile(Suit::Tiao, 3), 1, false},
        {make_tile(Suit::Wan, 5),  2, false},
        {make_tile(Suit::Wan, 1),  3, false},
        {make_tile(Suit::Wan, 9),  4, false}
    };

    sc.rebuild_visible_pool(rules.tile_space());
    analyze_opponents(sc);

    MT_ASSERT(sc.opponents[0].suspected_tenpai);
    MT_ASSERT(sc.opponents[1].suspected_tenpai);

    bool saw_streak = false;
    bool saw_sudden = false;
    bool saw_early_mid = false;
    for (const auto& th : sc.all_threats) {
        if (th.tag_id == "river_cut_reading" && th.badge == "连摸切疑听") saw_streak = true;
        if (th.tag_id == "river_cut_reading" && th.badge == "摸切转手切" && th.severity == 3) saw_sudden = true;
        if (th.tag_id == "river_cut_reading" && th.badge == "早切中张" && th.dangerous_suit == Suit::Tong) saw_early_mid = true;
    }
    MT_ASSERT(saw_streak);
    MT_ASSERT(saw_sudden);
    MT_ASSERT(saw_early_mid);
}

MT_TEST(sichuan_ev_root_tradeoff_and_endgame_chajiao_last_four) {
    SichuanRuleset rules;

    // Case A: Exact river counting + 1-root (2x) vs Pinghu (1x) EV tradeoff
    // Hand: 111m 457777m 234p 88p, with 3 copies of 3m visible in rivers (1 live 3m + 4 live 6m):
    //   cut 7m -> waits 3m(1) + 6m(4) = 5 live tiles @ 1x Pinghu (pure efficiency #1)
    //   cut 4m -> waits 6m(4) = 4 live tiles @ 2x (1 root!) -> MUST win combined EV!
    {
        TableScenario sc;
        sc.turn = 8;
        sc.self_void_suit = Suit::Tiao;
        sc.self_hand = parse_hand("111m 457777m 234p 88p").value();
        for (int i = 0; i < 3; ++i) {
            sc.opponents[i].seat = i + 1;
            sc.opponents[i].name = "家";
            sc.opponents[i].void_suit = Suit::Tiao;
            sc.opponents[i].discards.push_back({make_tile(Suit::Wan, 3), 2 + i, false});
        }
        auto rep = rules.analyze_discards(sc);
        MT_ASSERT_EQ(rep.best_efficiency_tile, make_tile(Suit::Wan, 7));
        MT_ASSERT_EQ(rep.best_combined_tile, make_tile(Suit::Wan, 4));
        const auto& top = rep.candidates.front();
        MT_ASSERT(top.expected_fan >= 0.99);
        MT_ASSERT(top.expected_multiplier >= 1.99);
    }

    // Case B: Last-4 mandatory win (wall_remaining == 4), 0-fan Pinghu + 0 Kongs:
    // Newly drawn live middle 5p against 2 suspected-tenpai non-void opponents vs safe Genbutsu 1m -> MUST fold with 1m!
    {
        TableScenario sc;
        sc.turn = 14;
        sc.self_void_suit = Suit::Tiao;
        sc.self_hand = parse_hand("123m 456m 789m 22p 78p 5p").value();
        sc.self_hand.drawn_tile = make_tile(Suit::Tong, 5);
        sc.opponents[0].seat = 1; sc.opponents[0].name = "下家"; sc.opponents[0].void_suit = Suit::Tiao;
        sc.opponents[0].void_cleared_turn = 2;
        sc.opponents[1].seat = 2; sc.opponents[1].name = "对家"; sc.opponents[1].void_suit = Suit::Wan;
        sc.opponents[1].void_cleared_turn = 3;
        sc.opponents[2].seat = 3; sc.opponents[2].name = "上家"; sc.opponents[2].void_suit = Suit::Tiao;

        // Fill 51 physically valid river tiles (108 - 14 - 39 - 51 = 4 remaining!), keeping 5p unseen and 1m Genbutsu
        std::array<uint8_t, kMaxTileTypes> pool{};
        for (TileId t = 0; t < kSuitedTileCount; ++t) pool[t] = static_cast<uint8_t>(4 - sc.self_hand.counts[t]);
        pool[make_tile(Suit::Tong, 5)] = 0; // keep 5p unseen live middle
        // Put 1m in opp0 and opp2 rivers (opp1 voids Wan -> 1m is 100% Genbutsu!)
        pool[make_tile(Suit::Wan, 1)] -= 2;
        sc.opponents[0].discards.push_back({make_tile(Suit::Wan, 1), 1, false});
        sc.opponents[2].discards.push_back({make_tile(Suit::Wan, 1), 1, false});
        int added = 2;
        for (TileId t = 0; t < kSuitedTileCount && added < 51; ++t) {
            while (pool[t] > 0 && added < 51) {
                pool[t]--;
                int bucket = added % 4;
                if (bucket == 3) sc.self_discards.push_back({t, added / 4 + 1, false});
                else sc.opponents[bucket].discards.push_back({t, added / 4 + 1, true});
                ++added;
            }
        }
        auto rep = rules.analyze_discards(sc);
        MT_ASSERT(rep.is_last_four);
        MT_ASSERT_EQ(rep.wall_remaining, 4);
        MT_ASSERT(rep.best_combined_tile != make_tile(Suit::Tong, 5));
        MT_ASSERT_EQ(static_cast<int>(rep.candidates.front().safety), static_cast<int>(SafetyLevel::Genbutsu));
    }

    // Case C: Endgame Chajiao with AnGang tax-refund risk (wall <= 10):
    // Hand: AnGang(9m) + 234m 567m 888m 1m 5p; cut 1m (Genbutsu, 1-root 2x tenpai) vs cut 5p (HighDangerBigHand) -> MUST cut 1m!
    {
        TableScenario sc;
        sc.turn = 13;
        sc.self_void_suit = Suit::Tiao;
        sc.self_hand = parse_hand("234m 567m 888m 1m 5p").value();
        sc.self_hand.melds.push_back({MeldType::AnGang, make_tile(Suit::Wan, 9), 0});
        sc.opponents[0].seat = 1; sc.opponents[0].name = "下家"; sc.opponents[0].void_suit = Suit::Wan;
        sc.opponents[1].seat = 2; sc.opponents[1].name = "对家"; sc.opponents[1].void_suit = Suit::Tiao;
        sc.opponents[1].void_cleared_turn = 2;
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(Suit::Tong, 2), 1});
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(Suit::Tong, 8), 3});
        sc.opponents[2].seat = 3; sc.opponents[2].name = "上家"; sc.opponents[2].void_suit = Suit::Wan;

        // Fill rivers down to ~8 remaining wall tiles, keeping 5p unseen and 1m in opp1 river
        std::array<uint8_t, kMaxTileTypes> pool{};
        for (TileId t = 0; t < kSuitedTileCount; ++t) pool[t] = static_cast<uint8_t>(4 - sc.self_hand.counts[t]);
        pool[make_tile(Suit::Wan, 9)] = 0;
        pool[make_tile(Suit::Tong, 2)] = 1;
        pool[make_tile(Suit::Tong, 8)] = 1;
        pool[make_tile(Suit::Tong, 5)] = 0;
        pool[make_tile(Suit::Wan, 1)]--;
        sc.opponents[1].discards.push_back({make_tile(Suit::Wan, 1), 1, false});
        int added = 1;
        for (TileId t = 0; t < kSuitedTileCount && added < 46; ++t) {
            while (pool[t] > 0 && added < 46) {
                pool[t]--;
                int bucket = added % 4;
                if (bucket == 3) sc.self_discards.push_back({t, added / 4 + 1, false});
                else sc.opponents[bucket].discards.push_back({t, added / 4 + 1, true});
                ++added;
            }
        }
        auto rep = rules.analyze_discards(sc);
        MT_ASSERT(rep.is_chajiao_window);
        MT_ASSERT_EQ(rep.self_gang_count, 1);
        MT_ASSERT_EQ(rep.best_combined_tile, make_tile(Suit::Wan, 1));
    }
}
