#include "test_framework.hpp"

#include "app/config.hpp"
#include "core/general_ruleset.hpp"
#include "core/ruleset.hpp"
#include "core/scenario_generator.hpp"
#include "core/sichuan_ruleset.hpp"
#include "coach/knowledge_base.hpp"
#include "coach/offline_coach.hpp"
#include "sync/deck_repository.hpp"
#include "sync/srs_scheduler.hpp"
#include "sync/sync_client.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>

using namespace mt;

namespace {

// Minimal custom ruleset proving IRuleset hot-switching works cleanly without touching core code
class DummyGuobiaoRuleset final : public IRuleset {
public:
    std::string id() const override { return "guobiao"; }
    std::string short_name() const override { return "国标麻将"; }
    std::string display_name() const override { return "国标麻将（扩展测试）"; }
    std::string description() const override { return "用于验证可切换规则注册表"; }
    TileSpace tile_space() const override { return TileSpace{true, true, true, true}; }
    bool requires_void_suit() const override { return false; }
    bool allow_chi() const override { return true; }
    bool allow_seven_pairs() const override { return true; }
    bool allow_four_as_two_pairs() const override { return false; }
    AnalysisReport analyze_discards(const TableScenario&) const override { return {}; }
    DingqueReport evaluate_dingque(const Hand&) const override { return {}; }
};

} // namespace

MT_TEST(ruleset_registry_switching) {
    auto& reg = RulesetRegistry::instance();
    auto sc = reg.get("sichuan");
    MT_ASSERT(sc != nullptr);
    MT_ASSERT_EQ(sc->id(), std::string("sichuan"));
    MT_ASSERT_EQ(sc->short_name(), std::string("四川麻将"));
    MT_ASSERT_EQ(sc->supported_drills().size(), size_t{8});
    MT_ASSERT(sc->requires_void_suit());
    MT_ASSERT(sc->allow_four_as_two_pairs());

    auto gen_r = reg.get("general");
    MT_ASSERT(gen_r != nullptr);
    MT_ASSERT_EQ(gen_r->id(), std::string("general"));
    MT_ASSERT_EQ(gen_r->short_name(), std::string("通用麻将"));
    MT_ASSERT(!gen_r->requires_void_suit());
    MT_ASSERT(!gen_r->allow_four_as_two_pairs());
    MT_ASSERT_EQ(gen_r->supported_drills().size(), size_t{5});

    // Catalog exposes Chinese Mahjong rulesets only (sichuan + general implemented; guobiao + guangdong planned; zero riichi)
    auto cat_before = reg.catalog();
    MT_ASSERT(cat_before.size() >= 4);
    bool saw_riichi = false;
    bool saw_general_impl = false;
    bool saw_guobiao_planned = false;
    bool saw_guangdong_planned = false;
    for (const auto& item : cat_before) {
        if (item.id == "riichi") saw_riichi = true;
        if (item.id == "general" && item.implemented) saw_general_impl = true;
        if (item.id == "guobiao" && !item.implemented) saw_guobiao_planned = true;
        if (item.id == "guangdong" && !item.implemented) saw_guangdong_planned = true;
    }
    MT_ASSERT(!saw_riichi);
    MT_ASSERT(saw_general_impl);
    MT_ASSERT(saw_guobiao_planned);
    MT_ASSERT(saw_guangdong_planned);

    // Registering concrete "guobiao" dynamically upgrades the slot in-place with zero duplicates
    reg.register_ruleset(std::make_shared<DummyGuobiaoRuleset>());
    auto gb = reg.get("guobiao");
    MT_ASSERT(gb != nullptr);
    MT_ASSERT(!gb->requires_void_suit());
    MT_ASSERT(gb->tile_space().allow_honors);
    MT_ASSERT_EQ(gb->supported_drills().size(), size_t{5});

    auto cat_after = reg.catalog();
    int guobiao_cnt = 0;
    bool guobiao_impl = false;
    for (const auto& item : cat_after) {
        if (item.id == "guobiao") {
            ++guobiao_cnt;
            guobiao_impl = item.implemented;
        }
    }
    MT_ASSERT_EQ(guobiao_cnt, 1);
    MT_ASSERT(guobiao_impl);
}

MT_TEST(general_ruleset_end_to_end_drills_and_no_void_suit) {
    GeneralRuleset rules;
    ScenarioGenerator gen(2026);

    // 1. RandomMatch + all 5 supported drills must run cleanly with zero void suit
    std::vector<DrillMode> modes = {DrillMode::RandomMatch};
    for (const auto& d : rules.supported_drills()) modes.push_back(d.mode);

    for (DrillMode m : modes) {
        for (int iter = 0; iter < 8; ++iter) {
            GenerateOptions opts;
            opts.mode = m;
            auto sc = gen.generate(rules, opts);
            MT_ASSERT_EQ(static_cast<int>(sc.self_void_suit), static_cast<int>(Suit::None));
            for (const auto& opp : sc.opponents) {
                MT_ASSERT_EQ(static_cast<int>(opp.void_suit), static_cast<int>(Suit::None));
            }
            if (m == DrillMode::TenpaiSpeed) {
                auto waits = compute_waits(sc.self_hand, rules.tile_space(), Suit::None, true, false);
                MT_ASSERT(waits.size() >= 2);
            } else if (m == DrillMode::PengGangDecision) {
                auto md = rules.evaluate_meld_decision(sc);
                MT_ASSERT_EQ(md.options.size(), sc.meld_opportunity.legal_actions.size());
            } else {
                auto rep = rules.analyze_discards(sc);
                MT_ASSERT(!rep.must_clear_void);
                MT_ASSERT(!rep.candidates.empty());
                for (const auto& c : rep.candidates) MT_ASSERT(!c.violates_void_rule);
            }
        }
    }

    // 2. Three-suit hand that would violate Sichuan Dingque is fully valid & tenpai in GeneralRuleset!
    TableScenario sc;
    sc.ruleset_id = "general";
    sc.turn = 7;
    sc.self_hand = parse_hand("123m 456p 789s 45m 88s 9p").value();
    auto rep = rules.analyze_discards(sc);
    MT_ASSERT(!rep.must_clear_void);
    MT_ASSERT_EQ(rep.best_combined_tile, make_tile(Suit::Tong, 9));
    MT_ASSERT_EQ(rep.candidates.front().ukeire.shanten, 0);

    // 3. OfflineCoach works smoothly on GeneralRuleset with common KB
    KnowledgeBase kb;
    KbConfig kcfg;
    kcfg.personal_builtin_dir = std::filesystem::path(MT_SOURCE_DIR) / "data/personal_kb";
    kcfg.general_builtin_dir = std::filesystem::path(MT_SOURCE_DIR) / "data/builtin_kb";
    kcfg.enable_personal_live_override = false;
    kb.reload(kcfg, "general");
    auto rev = OfflineCoach::review_discard(sc, make_tile(Suit::Tong, 9), rules, kb, KbMountMode::PersonalFirstWithBuiltin);
    MT_ASSERT_EQ(static_cast<int>(rev.grade), static_cast<int>(VerdictGrade::Optimal));
}

MT_TEST(remote_sync_delta_push_pull_and_conflict_merge) {
    auto tmp_dir = std::filesystem::temp_directory_path() / "mt_test_sync";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    LocalJsonDeckRepository repo(tmp_dir);
    MemoryCard local_card;
    local_card.uuid = "local_c1";
    local_card.deck_id = "deck_user_mistakes";
    local_card.title = "本地收藏错题";
    local_card.dirty = true;
    local_card.updated_at = 1000;
    repo.upsert_card(local_card);

    auto p = SrsScheduler::apply_review(repo.get_progress("local_c1"), ReviewGrade::Good, 1000);
    repo.save_progress(p);

    InMemoryMockSyncClient mock_server;
    MemoryCard remote_card;
    remote_card.uuid = "remote_c2";
    remote_card.deck_id = "deck_user_mistakes";
    remote_card.title = "另一台电脑同步来的错题";
    remote_card.updated_at = 2000;
    mock_server.seed_remote_card(remote_card);

    ReviewProgress remote_prog;
    remote_prog.card_uuid = "local_c1";
    remote_prog.correct_count = 5;
    remote_prog.interval_days = 10;
    remote_prog.updated_at = 2000;
    remote_prog.revision = 4;
    mock_server.seed_remote_progress(remote_prog);

    auto res = mock_server.sync_now(repo);
    MT_ASSERT(res.ok);
    MT_ASSERT(!res.offline_mode);
    MT_ASSERT(res.pushed_items >= 2);
    MT_ASSERT(res.pulled_items >= 2);

    // Remote card pulled and local progress merged safely; dirty count reset to 0
    MT_ASSERT(repo.get_card("remote_c2").has_value());
    MT_ASSERT_EQ(repo.get_progress("local_c1").correct_count, 5);
    MT_ASSERT_EQ(repo.get_progress("local_c1").interval_days, 10);
    MT_ASSERT_EQ(repo.compute_stats().dirty_items, 0);

    std::filesystem::remove_all(tmp_dir, ec);
}

MT_TEST(scenario_generator_all_nine_modes_valid) {
    SichuanRuleset rules;
    ScenarioGenerator gen(42);

    DrillMode modes[] = {
        DrillMode::RandomMatch,
        DrillMode::Dingque,
        DrillMode::SwapThree,
        DrillMode::KoujueChaidada,
        DrillMode::MustKnowShapes,
        DrillMode::TenpaiSpeed,
        DrillMode::XuanjiaoDefense,
        DrillMode::PengGangDecision,
        DrillMode::EndgameChajiao
    };
    for (DrillMode m : modes) {
        for (int iter = 0; iter < 20; ++iter) {
            GenerateOptions opts;
            opts.mode = m;
            auto sc = gen.generate(rules, opts);
            MT_ASSERT(!sc.title.empty());
            if (m == DrillMode::TenpaiSpeed) {
                MT_ASSERT_EQ(sc.self_hand.total_concealed(), 13);
                auto waits = compute_waits(sc.self_hand, rules.tile_space(), sc.self_void_suit, true, true);
                MT_ASSERT(waits.size() >= 2);
            } else if (m == DrillMode::Dingque) {
                MT_ASSERT(sc.self_hand.total_concealed() >= 13);
                auto dq = rules.evaluate_dingque(sc.self_hand);
                MT_ASSERT_EQ(dq.suit_scores.size(), size_t{3});
            } else if (m == DrillMode::SwapThree) {
                MT_ASSERT_EQ(sc.self_hand.total_concealed(), 13);
                auto sw = rules.evaluate_swap_three(sc.self_hand);
                MT_ASSERT(!sw.top_options.empty());
                MT_ASSERT(is_valid_tile(sw.recommended_tiles[0]));
                MT_ASSERT_EQ(static_cast<int>(tile_suit(sw.recommended_tiles[0])),
                             static_cast<int>(tile_suit(sw.recommended_tiles[1])));
                MT_ASSERT_EQ(static_cast<int>(tile_suit(sw.recommended_tiles[1])),
                             static_cast<int>(tile_suit(sw.recommended_tiles[2])));
            } else if (m == DrillMode::PengGangDecision) {
                MT_ASSERT(is_valid_tile(sc.meld_opportunity.target_tile));
                MT_ASSERT(sc.meld_opportunity.legal_actions.size() >= 2);
                auto md = rules.evaluate_meld_decision(sc);
                MT_ASSERT_EQ(md.options.size(), sc.meld_opportunity.legal_actions.size());
            } else if (m == DrillMode::EndgameChajiao) {
                MT_ASSERT_EQ(sc.self_hand.total_concealed() + sc.self_hand.meld_count() * 3, 14);
                MT_ASSERT(sc.visible_pool.wall_remaining <= 16);
                auto rep = rules.analyze_discards(sc);
                MT_ASSERT(!rep.candidates.empty());
                MT_ASSERT(rep.is_chajiao_window);
                MT_ASSERT(!rep.candidates.front().value_label.empty());
            } else {
                MT_ASSERT_EQ(sc.self_hand.total_concealed(), 14);
                auto rep = rules.analyze_discards(sc);
                MT_ASSERT(!rep.candidates.empty());
                MT_ASSERT(!rep.candidates.front().value_label.empty());
                if (m == DrillMode::XuanjiaoDefense) {
                    MT_ASSERT(!sc.all_threats.empty());
                }
            }
        }
    }
}

MT_TEST(sichuan_swap_three_and_peng_gang_golden_decisions) {
    SichuanRuleset rules;

    // 1. Swap-3: weak 1489p vs strong 345678m + 225s -> must swap 3 Tong tiles (preferring edges 1p/8p/9p)
    {
        auto h = parse_hand("345m 678m 1489p 225s").value();
        auto rep = rules.evaluate_swap_three(h);
        MT_ASSERT(!rep.top_options.empty());
        MT_ASSERT_EQ(static_cast<int>(rep.recommended_suit), static_cast<int>(Suit::Tong));
        MT_ASSERT_EQ(rep.recommended_tiles[0], make_tile(Suit::Tong, 1));
        MT_ASSERT_EQ(rep.recommended_tiles[1], make_tile(Suit::Tong, 8));
        MT_ASSERT_EQ(rep.recommended_tiles[2], make_tile(Suit::Tong, 9));
    }

    // 2. Swap-3: must NOT give away 456s complete middle sequence when 1389p is available
    {
        auto h = parse_hand("123m 456m 1389p 456s").value();
        auto rep = rules.evaluate_swap_three(h);
        MT_ASSERT_EQ(static_cast<int>(rep.recommended_suit), static_cast<int>(Suit::Tong));
    }

    // 3. Peng/Gang: 龙七对 6 pairs with 6666m -> MUST choose Pass (NEVER ConcealedGang!)
    {
        TableScenario sc;
        sc.mode = DrillMode::PengGangDecision;
        sc.turn = 8;
        sc.phase = RoundPhase::Middle;
        sc.self_void_suit = Suit::Tiao;
        sc.self_hand = parse_hand("22m 44m 6666m 11p 55p 8p 9p").value();
        sc.self_hand.drawn_tile = make_tile(Suit::Wan, 6);
        sc.meld_opportunity.target_tile = make_tile(Suit::Wan, 6);
        sc.meld_opportunity.from_seat = 0;
        sc.meld_opportunity.legal_actions = {MeldAction::Pass, MeldAction::ConcealedGang};
        for (int i = 0; i < 3; ++i) { sc.opponents[i].seat = i + 1; sc.opponents[i].name = "家"; sc.opponents[i].void_suit = Suit::Tiao; }
        auto rep = rules.evaluate_meld_decision(sc);
        MT_ASSERT_EQ(static_cast<int>(rep.recommended_action), static_cast<int>(MeldAction::Pass));
    }

    // 4. Peng/Gang: Isolated 1111m tenpai opening -> MUST choose ConcealedGang (安全下雨!)
    {
        TableScenario sc;
        sc.mode = DrillMode::PengGangDecision;
        sc.turn = 5;
        sc.phase = RoundPhase::Opening;
        sc.self_void_suit = Suit::Tiao;
        sc.self_hand = parse_hand("1111m 345m 78m 234p 66p").value();
        sc.self_hand.drawn_tile = make_tile(Suit::Wan, 1);
        sc.meld_opportunity.target_tile = make_tile(Suit::Wan, 1);
        sc.meld_opportunity.from_seat = 0;
        sc.meld_opportunity.legal_actions = {MeldAction::Pass, MeldAction::ConcealedGang};
        for (int i = 0; i < 3; ++i) { sc.opponents[i].seat = i + 1; sc.opponents[i].name = "家"; sc.opponents[i].void_suit = Suit::Tiao; }
        auto rep = rules.evaluate_meld_decision(sc);
        MT_ASSERT_EQ(static_cast<int>(rep.recommended_action), static_cast<int>(MeldAction::ConcealedGang));
    }

    // 5. Peng/Gang: Late-game AddedGang (补杠 5p) against opponent with 2-turn early-void + 2 open Tong melds -> MUST choose Pass (防抢杠胡!)
    {
        TableScenario sc;
        sc.mode = DrillMode::PengGangDecision;
        sc.turn = 13;
        sc.phase = RoundPhase::Late;
        sc.self_void_suit = Suit::Tiao;
        sc.self_hand = parse_hand("234m 678m 34p 88p 5p").value();
        sc.self_hand.melds.push_back({MeldType::Peng, make_tile(Suit::Tong, 5), 3});
        sc.self_hand.drawn_tile = make_tile(Suit::Tong, 5);
        sc.meld_opportunity.target_tile = make_tile(Suit::Tong, 5);
        sc.meld_opportunity.from_seat = 0;
        sc.meld_opportunity.legal_actions = {MeldAction::Pass, MeldAction::AddedGang};
        sc.opponents[0].seat = 1; sc.opponents[0].name = "下家"; sc.opponents[0].void_suit = Suit::Wan;
        sc.opponents[1].seat = 2; sc.opponents[1].name = "对家"; sc.opponents[1].void_suit = Suit::Tiao;
        sc.opponents[1].void_cleared_turn = 2;
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(Suit::Tong, 2), 1});
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(Suit::Tong, 8), 3});
        sc.opponents[2].seat = 3; sc.opponents[2].name = "上家"; sc.opponents[2].void_suit = Suit::Wan;
        auto rep = rules.evaluate_meld_decision(sc);
        MT_ASSERT_EQ(static_cast<int>(rep.recommended_action), static_cast<int>(MeldAction::Pass));
    }

    // 6. Peng/Gang: Peng 6m directly reaches clean ryanmen tenpai -> MUST choose Peng!
    {
        TableScenario sc;
        sc.mode = DrillMode::PengGangDecision;
        sc.turn = 7;
        sc.phase = RoundPhase::Middle;
        sc.self_void_suit = Suit::Tiao;
        sc.self_hand = parse_hand("234m 567m 88p 34p 66m 9p").value();
        sc.meld_opportunity.target_tile = make_tile(Suit::Wan, 6);
        sc.meld_opportunity.from_seat = 1;
        sc.meld_opportunity.legal_actions = {MeldAction::Pass, MeldAction::Peng};
        for (int i = 0; i < 3; ++i) { sc.opponents[i].seat = i + 1; sc.opponents[i].name = "家"; sc.opponents[i].void_suit = Suit::Tiao; }
        auto rep = rules.evaluate_meld_decision(sc);
        MT_ASSERT_EQ(static_cast<int>(rep.recommended_action), static_cast<int>(MeldAction::Peng));
    }
}

MT_TEST(stealth_config_roundtrip_and_defaults) {
    namespace fs = std::filesystem;
    const fs::path tmp_dir = fs::temp_directory_path() / "mt_stealth_cfg_test";
    std::error_code ec;
    fs::remove_all(tmp_dir, ec);
    fs::create_directories(tmp_dir, ec);

    {
        AppConfig def = AppConfig::make_default(tmp_dir);
        MT_ASSERT_EQ(static_cast<int>(def.stealth.tone_mode), static_cast<int>(StealthToneMode::Auto));
        MT_ASSERT_EQ(static_cast<int>(def.stealth.tile_style), static_cast<int>(StealthTileStyle::MinimalGraphic));
        MT_ASSERT(def.stealth.active_opacity > 0.7f && def.stealth.active_opacity <= 1.0f);
        MT_ASSERT(def.stealth.unfocused_opacity > 0.1f && def.stealth.unfocused_opacity < 0.5f);
        MT_ASSERT(def.stealth.auto_dim_on_unfocus);
        MT_ASSERT(def.stealth.remember_window_bounds);
        MT_ASSERT_EQ(def.stealth.window_title, std::string("mahjong-tactics"));
    }

    const fs::path cfg_file = tmp_dir / "config.json";
    {
        AppConfig cfg = AppConfig::make_default(tmp_dir);
        cfg.theme_id = "stealth";
        cfg.stealth.tone_mode = StealthToneMode::Light;
        cfg.stealth.tile_style = StealthTileStyle::PlainChinese;
        cfg.stealth.active_opacity = 0.74f;
        cfg.stealth.unfocused_opacity = 0.22f;
        cfg.stealth.auto_dim_on_unfocus = false;
        cfg.stealth.remember_window_bounds = false;
        cfg.stealth.window_title = "Daily Log";
        cfg.stealth.window_x = 120;
        cfg.stealth.window_y = 80;
        cfg.stealth.window_w = 480;
        cfg.stealth.window_h = 660;
        MT_ASSERT(cfg.save_to_file(cfg_file));
    }
    {
        AppConfig loaded = AppConfig::make_default(tmp_dir);
        MT_ASSERT(loaded.load_from_file(cfg_file));
        MT_ASSERT_EQ(loaded.theme_id, std::string("stealth"));
        MT_ASSERT_EQ(static_cast<int>(loaded.stealth.tone_mode), static_cast<int>(StealthToneMode::Light));
        MT_ASSERT_EQ(static_cast<int>(loaded.stealth.tile_style), static_cast<int>(StealthTileStyle::PlainChinese));
        MT_ASSERT(std::abs(loaded.stealth.active_opacity - 0.74f) < 0.005f);
        MT_ASSERT(std::abs(loaded.stealth.unfocused_opacity - 0.22f) < 0.005f);
        MT_ASSERT(!loaded.stealth.auto_dim_on_unfocus);
        MT_ASSERT(!loaded.stealth.remember_window_bounds);
        MT_ASSERT_EQ(loaded.stealth.window_title, std::string("Daily Log"));
        MT_ASSERT_EQ(loaded.stealth.window_x, 120);
        MT_ASSERT_EQ(loaded.stealth.window_y, 80);
        MT_ASSERT_EQ(loaded.stealth.window_w, 480);
        MT_ASSERT_EQ(loaded.stealth.window_h, 660);
    }

    // Legacy config without "stealth" key must retain defaults cleanly
    const fs::path legacy_file = tmp_dir / "legacy.json";
    {
        std::ofstream ofs(legacy_file, std::ios::binary);
        ofs << R"({"ruleset_id":"sichuan","theme_id":"indigo_night"})";
    }
    {
        AppConfig legacy = AppConfig::make_default(tmp_dir);
        MT_ASSERT(legacy.load_from_file(legacy_file));
        MT_ASSERT_EQ(static_cast<int>(legacy.stealth.tone_mode), static_cast<int>(StealthToneMode::Auto));
        MT_ASSERT_EQ(legacy.stealth.window_title, std::string("mahjong-tactics"));
    }

    // 0% unfocused opacity is allowed and negative values clamp to 0.0f
    const fs::path zero_file = tmp_dir / "zero_opacity.json";
    {
        AppConfig cfg = AppConfig::make_default(tmp_dir);
        cfg.theme_id = "stealth";
        cfg.stealth.unfocused_opacity = 0.0f;
        MT_ASSERT(cfg.save_to_file(zero_file));
    }
    {
        AppConfig loaded = AppConfig::make_default(tmp_dir);
        MT_ASSERT(loaded.load_from_file(zero_file));
        MT_ASSERT(std::abs(loaded.stealth.unfocused_opacity - 0.0f) < 0.0001f);
    }
    const fs::path neg_file = tmp_dir / "neg_opacity.json";
    {
        std::ofstream ofs(neg_file, std::ios::binary);
        ofs << R"({"stealth":{"unfocused_opacity":-0.15}})";
    }
    {
        AppConfig loaded = AppConfig::make_default(tmp_dir);
        MT_ASSERT(loaded.load_from_file(neg_file));
        MT_ASSERT(std::abs(loaded.stealth.unfocused_opacity - 0.0f) < 0.0001f);
    }

    fs::remove_all(tmp_dir, ec);
}
