#include "test_framework.hpp"

#include "app/app_controller.hpp"
#include "coach/knowledge_base.hpp"
#include "coach/offline_coach.hpp"
#include "core/ruleset.hpp"
#include "sync/puzzle_repository.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct PuzzleTestTempDir {
    std::filesystem::path root = std::filesystem::temp_directory_path() /
        ("mt_puzzles_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    PuzzleTestTempDir() { MT_ASSERT(std::filesystem::create_directories(root)); }
    ~PuzzleTestTempDir() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

mt::TableScenario build_puzzle_scenario(
    const mt::CuratedPuzzle& p,
    const mt::IRuleset& rs) {
    mt::TableScenario sc;
    sc.id = p.id;
    sc.ruleset_id = rs.id();
    sc.mode = mt::DrillMode::KoujueChaidada;
    sc.pure_hand_mode = true;
    sc.curated_puzzle_id = p.id;
    sc.curated_category = p.category;
    sc.curated_topic_tag = p.topic_tag;
    sc.curated_explanation = p.explanation;
    sc.focus_hint_tiles = p.focus_options;
    sc.turn = 1;
    sc.phase = mt::RoundPhase::Opening;
    sc.self_void_suit = rs.requires_void_suit() ? p.void_suit : mt::Suit::None;
    auto hand = mt::parse_hand(p.hand_code);
    MT_ASSERT(hand.has_value());
    sc.self_hand = *hand;
    sc.self_hand.drawn_tile = mt::kInvalidTile;
    sc.rebuild_visible_pool(rs.tile_space());
    return sc;
}

} // namespace

MT_TEST(curated_puzzle_bank_loads_scopes_and_verifies_all_396_puzzles_with_engine) {
    using namespace mt;
    PuzzleTestTempDir temp;
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);

    PuzzleRepository repo(source_root, temp.root / "userdata");
    MT_ASSERT(repo.load_bank());
    MT_ASSERT(!repo.is_custom_bank_active());
    MT_ASSERT(repo.all_puzzles().size() >= 5u);

    repo.set_active_ruleset("sichuan");
    const auto sichuan_list = repo.list_visible();
    MT_ASSERT(sichuan_list.size() >= 3u);

    repo.set_active_ruleset("general");
    const auto general_list = repo.list_visible();
    MT_ASSERT_EQ(general_list.size(), repo.all_puzzles().size());
    MT_ASSERT(general_list.size() > sichuan_list.size());

    auto general_rs = RulesetRegistry::instance().get("general");
    auto sichuan_rs = RulesetRegistry::instance().get("sichuan");
    MT_ASSERT(general_rs && sichuan_rs);

    KnowledgeBase kb;
    KbConfig kcfg;
    kcfg.personal_builtin_dir = source_root / "data/personal_kb";
    kcfg.general_builtin_dir = source_root / "data/builtin_kb";
    kcfg.enable_personal_live_override = false;
    kb.reload(kcfg, "general");

    std::vector<std::string> mismatches;
    for (const auto& p : repo.all_puzzles()) {
        // Basic schema & zero-Riichi checks
        MT_ASSERT(!p.id.empty());
        MT_ASSERT(!p.category.empty());
        MT_ASSERT(!p.topic_tag.empty());
        MT_ASSERT(!p.explanation.empty());
        MT_ASSERT(p.explanation.find("日麻") == std::string::npos);
        MT_ASSERT(p.explanation.find("立直") == std::string::npos);
        MT_ASSERT(p.explanation.find("役牌") == std::string::npos);
        MT_ASSERT(p.explanation.find("雀头") == std::string::npos);
        MT_ASSERT(p.explanation.find("两面") == std::string::npos);
        MT_ASSERT(p.explanation.find("二阶听牌加权总值") == std::string::npos);
        MT_ASSERT(p.explanation.find("等等") == std::string::npos);

        auto hand = parse_hand(p.hand_code);
        MT_ASSERT(hand.has_value());
        MT_ASSERT_EQ(hand->total_concealed(), 14);

        // 4 distinct valid focus options present in hand
        MT_ASSERT_EQ(p.focus_options.size(), 4u);
        std::set<TileId> uniq_opts;
        for (TileId t : p.focus_options) {
            MT_ASSERT(is_valid_tile(t));
            MT_ASSERT(hand->counts[t] > 0);
            MT_ASSERT(uniq_opts.insert(t).second);
        }

        // Verify under GeneralRuleset (all 396 puzzles)
        {
            auto sc = build_puzzle_scenario(p, *general_rs);
            auto rep = general_rs->analyze_discards(sc);
            bool has_opt_in_focus = false;
            for (TileId opt_t : p.focus_options) {
                auto rev = OfflineCoach::review_discard(sc, opt_t, *general_rs, kb, KbMountMode::BuiltinOnly);
                if (rev.grade == VerdictGrade::Optimal) {
                    has_opt_in_focus = true;
                    break;
                }
            }
            if (!has_opt_in_focus) {
                mismatches.push_back(p.id + "[general]:best=" + tile_to_code(rep.best_combined_tile));
            }
        }

        // Verify under SichuanRuleset (all 165 common puzzles)
        if (p.scope == "common") {
            MT_ASSERT(p.void_suit != Suit::None);
            MT_ASSERT(!hand->has_suit(p.void_suit));
            auto sc = build_puzzle_scenario(p, *sichuan_rs);
            auto rep = sichuan_rs->analyze_discards(sc);
            bool has_opt_in_focus = false;
            for (TileId opt_t : p.focus_options) {
                auto rev = OfflineCoach::review_discard(sc, opt_t, *sichuan_rs, kb, KbMountMode::BuiltinOnly);
                if (rev.grade == VerdictGrade::Optimal) {
                    has_opt_in_focus = true;
                    break;
                }
            }
            if (!has_opt_in_focus) {
                mismatches.push_back(p.id + "[sichuan]:best=" + tile_to_code(rep.best_combined_tile));
            }
        }
    }

    if (!mismatches.empty()) {
        std::ostringstream oss;
        oss << "Engine optimal absent from focus_options on " << mismatches.size() << " case(s): ";
        for (size_t i = 0; i < std::min<size_t>(mismatches.size(), 15); ++i) {
            if (i > 0) oss << ", ";
            oss << mismatches[i];
        }
        std::cerr << "[PUZZLE_MISMATCH_LIST] ";
        for (size_t i = 0; i < mismatches.size(); ++i) {
            if (i > 0) std::cerr << ", ";
            std::cerr << mismatches[i];
        }
        std::cerr << "\n";
        throw std::runtime_error(oss.str());
    }
}

MT_TEST(input_confirmation_preferences_survive_legacy_configs_and_device_changes) {
    using namespace mt;
    PuzzleTestTempDir temp;
    const auto file = temp.root / "config.json";
    AppConfig cfg = AppConfig::make_default(temp.root);
    MT_ASSERT(!cfg.confirm_discard_for(false));
    MT_ASSERT(cfg.confirm_discard_for(true));
    // Loading a desktop-only config must not disable the first touch confirmation.
    { std::ofstream(file) << R"({"confirm_before_discard":false})"; }
    MT_ASSERT(cfg.load_from_file(file));
    MT_ASSERT(!cfg.confirm_discard_for(false) && cfg.confirm_discard_for(true));
    cfg.confirm_before_discard = true;
    cfg.confirm_before_touch_discard = false;
    MT_ASSERT(cfg.save_to_file(file));
    AppConfig restored;
    MT_ASSERT(restored.load_from_file(file));
    MT_ASSERT(restored.confirm_discard_for(false) && !restored.confirm_discard_for(true));
}

MT_TEST(puzzle_repository_progress_navigation_and_app_ruleset_switch) {
    using namespace mt;
    PuzzleTestTempDir temp;
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    std::filesystem::copy(source_root / "data", temp.root / "data", std::filesystem::copy_options::recursive);

    AppController app(temp.root);
    app.config().knowledge.enable_personal_live_override = false;
    app.initialize();

    const int sichuan_total = app.puzzle_repo().visible_total();
    MT_ASSERT(sichuan_total >= 3);
    app.switch_ruleset("general");
    const int general_total = app.puzzle_repo().visible_total();
    MT_ASSERT_EQ(general_total, static_cast<int>(app.puzzle_repo().all_puzzles().size()));
    MT_ASSERT(general_total > sichuan_total);

    // Find a 3-suit (general-only) puzzle and open it under general
    std::string general_only_id;
    std::string common_id;
    for (const auto& p : app.puzzle_repo().all_puzzles()) {
        if (p.scope == "general" && general_only_id.empty()) general_only_id = p.id;
        if (p.scope == "common" && common_id.empty()) common_id = p.id;
    }
    MT_ASSERT(!general_only_id.empty() && !common_id.empty());

    app.start_puzzle_level(general_only_id, false);
    MT_ASSERT(app.scene() == AppScene::MatchTable);
    MT_ASSERT(app.is_curated_puzzle_active());
    MT_ASSERT(app.current_scenario().pure_hand_mode);
    MT_ASSERT(!app.puzzle_focus_hint);

    // Switching back to sichuan drops cleanly to PuzzleBank when current puzzle is 3-suit
    app.switch_ruleset("sichuan");
    MT_ASSERT(app.scene() == AppScene::PuzzleBank);
    MT_ASSERT(!app.is_curated_puzzle_active());

    // Launch a common puzzle under sichuan, answer suboptimal then optimal, verify persistence & wrong-queue clearing
    app.start_puzzle_level(common_id, false);
    auto p_opt = app.puzzle_repo().get_puzzle(common_id);
    MT_ASSERT(p_opt.has_value());

    // Force a mistake record + reload check
    app.puzzle_repo().record_attempt(common_id, p_opt->focus_options[0], 3, 1700000001);
    MT_ASSERT_EQ(app.puzzle_repo().compute_stats().wrong_pending, 1);
    MT_ASSERT(app.puzzle_repo().first_recommended_puzzle(true)->id == common_id);
    MT_ASSERT(app.puzzle_repo().save_progress());

    // Verify next/prev navigation in normal queue
    auto second = app.puzzle_repo().next_puzzle(common_id, false);
    MT_ASSERT(second.has_value());
    auto back_to_first = app.puzzle_repo().prev_puzzle(second->id, false);
    MT_ASSERT(back_to_first.has_value() && back_to_first->id == common_id);

    // Passing clears active retry status and persists across fresh repository reload
    app.submit_discard(p_opt->best_tiles.front());
    MT_ASSERT(app.has_revealed());
    MT_ASSERT_EQ(app.puzzle_repo().compute_stats().passed, 1);
    MT_ASSERT_EQ(app.puzzle_repo().compute_stats().wrong_pending, 0);
    MT_ASSERT_EQ(app.preview_candidate_tile(), app.current_review().analysis.best_combined_tile);
    app.selected_candidate_tile = p_opt->focus_options.front();
    app.hovered_candidate_tile = p_opt->focus_options.back();
    MT_ASSERT_EQ(app.preview_candidate_tile(), app.hovered_candidate_tile);
    app.hovered_candidate_tile = kInvalidTile;
    MT_ASSERT_EQ(app.preview_candidate_tile(), app.selected_candidate_tile);
    const auto generation = app.round_generation();
    app.start_puzzle_level(common_id, false); // Even retrying the exact same puzzle is a new interaction.
    MT_ASSERT(app.round_generation() > generation);
    MT_ASSERT_EQ(app.selected_candidate_tile, kInvalidTile);
    MT_ASSERT_EQ(app.preview_candidate_tile(), kInvalidTile);

    PuzzleRepository reloaded(temp.root, temp.root / "userdata");
    MT_ASSERT(reloaded.load_bank());
    MT_ASSERT(reloaded.load_progress());
    reloaded.set_active_ruleset("sichuan");
    const auto saved = reloaded.get_progress(common_id);
    MT_ASSERT(saved.passed);
    MT_ASSERT_EQ(saved.fails, 1);
    MT_ASSERT(saved.passes >= 1);
}

MT_TEST(puzzle_repository_custom_private_bank_override_and_fallback) {
    using namespace mt;
    PuzzleTestTempDir temp;
    const auto source_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    std::filesystem::copy(source_root / "data", temp.root / "data", std::filesystem::copy_options::recursive);

    {
        AppController app(temp.root);
        app.initialize();
        MT_ASSERT(!app.puzzle_repo().is_custom_bank_active());
        const size_t builtin_count = app.puzzle_repo().all_puzzles().size();
        MT_ASSERT(builtin_count >= 5u);

        // Place a private bank inside userdata/puzzles -> takes precedence over builtin data/puzzles
        const auto private_dir = temp.root / "userdata" / "puzzles";
        std::filesystem::create_directories(private_dir);
        {
            std::ofstream ofs(private_dir / "chaidada_puzzles.json", std::ios::binary);
            ofs << R"({
              "version": 1,
              "puzzles": [
                {
                  "id": "priv_001",
                  "source_id": 1,
                  "scope": "common",
                  "void_suit": "wan",
                  "hand": "123m 456m 789m 23p 55p 8p",
                  "focus_options": ["8p", "2p", "3p", "5p"],
                  "best_tiles": ["8p"],
                  "shanten_after": 0,
                  "category": "私有题库",
                  "topic_tag": "听牌选叫",
                  "explanation": "私有题库测试题目"
                }
              ]
            })";
        }

        app.reload_puzzle_bank();
        MT_ASSERT(app.puzzle_repo().is_custom_bank_active());
        MT_ASSERT_EQ(app.puzzle_repo().all_puzzles().size(), 1u);
        MT_ASSERT(app.puzzle_repo().get_puzzle("priv_001").has_value());

        // Disable custom dir -> cleanly falls back to builtin demo bank
        app.config().puzzles.enable_custom_dir = false;
        app.reload_puzzle_bank();
        MT_ASSERT(!app.puzzle_repo().is_custom_bank_active());
        MT_ASSERT_EQ(app.puzzle_repo().all_puzzles().size(), builtin_count);
    }
}

MT_TEST(app_controller_split_asset_and_userdata_roots) {
    using namespace mt;
    PuzzleTestTempDir temp;
    const auto asset_root = AppConfig::utf8_to_path(MT_SOURCE_DIR);
    const auto writable_ud = temp.root / "sandbox_docs" / "userdata";

    std::string answered_id;
    {
        AppController app(asset_root, writable_ud, 42u);
        app.initialize();
        MT_ASSERT_EQ(app.userdata_dir(), writable_ud);
        MT_ASSERT_EQ(app.resolve_path("userdata/personal_kb"), writable_ud / "personal_kb");
        MT_ASSERT_EQ(app.resolve_path("data/puzzles"), asset_root / "data" / "puzzles");
        MT_ASSERT(!app.puzzle_repo().is_custom_bank_active());
        MT_ASSERT(app.puzzle_repo().all_puzzles().size() >= 5u);
        MT_ASSERT(app.knowledge_base().diagnostics().general_entry_count > 0);

        app.start_puzzle_level("");
        const auto hand = app.current_scenario().self_hand.to_sorted_tiles();
        MT_ASSERT(!hand.empty());
        answered_id = app.current_scenario().curated_puzzle_id;
        MT_ASSERT(!answered_id.empty());
        app.submit_discard(hand.front());
        app.config().ui_scale = 1.25f;
        app.persist_state();
    }

    MT_ASSERT(std::filesystem::exists(writable_ud / "config.json"));
    MT_ASSERT(std::filesystem::exists(writable_ud / "puzzle_progress.json"));
    {
        AppController reloaded(asset_root, writable_ud, 42u);
        reloaded.initialize();
        MT_ASSERT(std::abs(reloaded.config().ui_scale - 1.25f) < 0.01f);
        const auto prog = reloaded.puzzle_repo().get_progress(answered_id);
        MT_ASSERT(prog.attempts >= 1);
    }
}
