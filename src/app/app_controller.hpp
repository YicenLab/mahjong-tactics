#pragma once

#include "app/config.hpp"
#include "app/updater.hpp"
#include "coach/ai_coach.hpp"
#include "coach/knowledge_base.hpp"
#include "coach/offline_coach.hpp"
#include "core/ruleset.hpp"
#include "core/scenario_generator.hpp"
#include "core/situation.hpp"
#include "sync/deck_repository.hpp"
#include "sync/puzzle_repository.hpp"
#include "sync/srs_scheduler.hpp"
#include "sync/sync_client.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mt {

enum class AppScene : uint8_t {
    HomeLobby = 0,
    MatchTable,
    MemoryDojo,
    CustomBuilder,
    TableAudit,
    PuzzleBank
};

struct SessionStats {
    int total_answered = 0;
    int optimal_or_good = 0;
    std::unordered_map<int, std::pair<int, int>> per_mode_hits; // DrillMode -> {good, total}

    double accuracy_pct() const {
        return total_answered == 0 ? 0.0 : (100.0 * optimal_or_good / total_answered);
    }
};

class AppController {
public:
    explicit AppController(std::filesystem::path app_root_dir);
    AppController(std::filesystem::path app_root_dir, uint32_t drill_seed);
    AppController(std::filesystem::path app_root_dir, std::filesystem::path userdata_root_dir,
                  uint32_t drill_seed = std::random_device{}());

    void initialize();
    void save_config() const;
    void persist_state() const;
    void reload_knowledge_base();
    void reload_puzzle_bank();
    void switch_ruleset(const std::string& ruleset_id);

    // Scene navigation
    AppScene scene() const { return scene_; }
    void set_scene(AppScene s);

    // Training actions
    void start_drill(DrillMode mode, PhaseFilter phase_filter = PhaseFilter::Any, bool force_threat = false);
    void next_puzzle();
    void start_puzzle_level(const std::string& puzzle_id, bool failed_only_queue = false);
    void prev_puzzle_level();
    void load_custom_scenario(TableScenario scenario, bool auto_reveal = false);

    // Submitting answers
    void submit_discard(TileId tile);
    void submit_tenpai_waits(const std::vector<TileId>& waits);
    void submit_dingque(Suit void_suit);
    void submit_swap_three(const std::vector<TileId>& tiles);
    void submit_meld_decision(MeldAction action);

    // Bookmarking & SRS memory dojo
    bool bookmark_current_to_mistakes();
    void grade_memory_card(const std::string& card_uuid, ReviewGrade grade);
    SyncResult trigger_sync_now();

    // AI Coach
    void request_ai_explanation();
    void send_ai_followup(const std::string& question);
    void cancel_ai();

    // Note table audit
    void run_table_audit();

    // App updates (GitHub Releases)
    std::string app_version() const { return MT_APP_VERSION; }
    AppUpdater& updater() { return updater_; }
    const AppUpdater& updater() const { return updater_; }
    void check_for_updates(bool silent = false);
    void start_auto_update_check_if_enabled();
    void start_update_download_and_apply();
    void cancel_update();

    // Accessors
    const std::filesystem::path& app_root() const { return app_root_; }
    std::filesystem::path userdata_dir() const;
    std::filesystem::path resolve_path(const std::filesystem::path& p) const;
    AppConfig& config() { return config_; }
    const AppConfig& config() const { return config_; }
    std::shared_ptr<IRuleset> active_ruleset() const { return active_ruleset_; }
    const KnowledgeBase& knowledge_base() const { return kb_; }
    uint64_t kb_generation() const { return kb_generation_; }
    IDeckRepository& deck_repo() { return *deck_repo_; }
    const IDeckRepository& deck_repo() const { return *deck_repo_; }
    PuzzleRepository& puzzle_repo() { return *puzzle_repo_; }
    const PuzzleRepository& puzzle_repo() const { return *puzzle_repo_; }
    bool is_curated_puzzle_active() const { return !current_scenario_.curated_puzzle_id.empty(); }
    bool puzzle_failed_only_queue() const { return puzzle_failed_only_queue_; }
    AiCoach& ai_coach() { return ai_coach_; }

    const TableScenario& current_scenario() const { return current_scenario_; }
    bool has_revealed() const { return has_revealed_; }
    const OfflineReview& current_review() const { return current_review_; }
    const SessionStats& stats() const { return stats_; }
    const std::vector<TableAuditRow>& audit_rows() const { return audit_rows_; }
    const std::string& last_toast() const { return last_toast_; }
    void set_toast(std::string msg) { last_toast_ = std::move(msg); }

    DrillMode active_drill_mode() const { return active_drill_mode_; }
    PhaseFilter active_phase_filter() const { return active_phase_filter_; }
    bool force_defense_threat() const { return force_defense_threat_; }
    void set_phase_filter(PhaseFilter pf) { active_phase_filter_ = pf; }
    void set_force_defense_threat(bool v) { force_defense_threat_ = v; }

    // A mouse hover is transient; a tapped candidate stays pinned until the next round.
    uint64_t round_generation() const { return round_generation_; }
    TileId preview_candidate_tile() const {
        if (is_valid_tile(hovered_candidate_tile)) return hovered_candidate_tile;
        if (is_valid_tile(selected_candidate_tile)) return selected_candidate_tile;
        return has_revealed_ ? current_review_.analysis.best_combined_tile : kInvalidTile;
    }
    TileId hovered_candidate_tile = kInvalidTile;
    TileId selected_candidate_tile = kInvalidTile;
    TileId selected_hand_tile = kInvalidTile;
    std::vector<TileId> tenpai_selected_waits;
    std::vector<int> swap_selected_indices; // Selected tile indices in sorted 13-tile hand for SwapThree
    bool current_bookmarked = false;
    bool puzzle_focus_hint = false; // Optional 4-to-1 focus highlight in curated puzzle mode

private:
    void reset_round_interaction_state();
    void seed_flashcards_if_missing();
    void record_stat(DrillMode mode, VerdictGrade grade);

    std::filesystem::path app_root_;
    std::filesystem::path userdata_root_;
    std::filesystem::path config_path_;
    AppConfig config_;

    std::shared_ptr<IRuleset> active_ruleset_;
    ScenarioGenerator generator_;
    KnowledgeBase kb_;
    std::unique_ptr<LocalJsonDeckRepository> deck_repo_;
    std::unique_ptr<PuzzleRepository> puzzle_repo_;
    std::unique_ptr<HttpSyncClientStub> sync_client_;
    AiCoach ai_coach_;
    AppUpdater updater_;

    AppScene scene_ = AppScene::HomeLobby;
    DrillMode active_drill_mode_ = DrillMode::RandomMatch;
    PhaseFilter active_phase_filter_ = PhaseFilter::Any;
    bool force_defense_threat_ = false;
    bool puzzle_failed_only_queue_ = false;

    TableScenario current_scenario_;
    bool has_revealed_ = false;
    OfflineReview current_review_;
    SessionStats stats_;
    std::vector<TableAuditRow> audit_rows_;
    std::string last_toast_;
    uint64_t kb_generation_ = 0;
    uint64_t round_generation_ = 0;
};

} // namespace mt
