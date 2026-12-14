#pragma once

#include "core/tile.hpp"
#include "sync/memory_models.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mt {

enum class PuzzleFilter : uint8_t {
    All = 0,
    Unpassed,
    Failed,
    TenpaiSelect,   // 听牌选叫 (shanten_after == 0)
    OneShanten,     // 一向听拆搭 (shanten_after == 1)
    MultiShanten    // 多向听理牌 (shanten_after >= 2)
};

struct CuratedPuzzle {
    std::string id;
    int source_id = 0;
    std::string scope = "common"; // "common" or "general"
    Suit void_suit = Suit::None;
    std::string hand_code;
    std::vector<TileId> focus_options;
    std::vector<TileId> best_tiles;
    int shanten_after = 1;
    std::string category;
    std::string topic_tag;
    std::string explanation;
};

struct PuzzleProgress {
    std::string puzzle_id;
    int attempts = 0;
    int passes = 0;
    int fails = 0;
    bool passed = false;
    bool optimal_passed = false;
    int last_grade = -1; // Maps to VerdictGrade (0=Optimal, 1=Acceptable, 2=Flaw, 3=Mistake)
    TileId last_chosen = kInvalidTile;
    int64_t last_attempted_at = 0;

    // Considered needing attention until passed on the latest attempt.
    bool needs_retry() const {
        return fails > 0 && (!passed || last_grade >= 2);
    }
};

struct PuzzleStats {
    int total = 0;
    int attempted = 0;
    int passed = 0;
    int optimal_passed = 0;
    int wrong_pending = 0;
};

class PuzzleRepository {
public:
    PuzzleRepository(std::filesystem::path app_root, std::filesystem::path userdata_dir);

    void set_custom_bank_dir(std::filesystem::path dir);
    bool is_custom_bank_active() const { return custom_bank_active_; }
    const std::filesystem::path& loaded_bank_path() const { return loaded_bank_path_; }

    bool load_bank();
    bool load_progress();
    bool save_progress() const;

    void set_active_ruleset(const std::string& ruleset_id);
    const std::string& active_ruleset() const { return active_ruleset_id_; }

    const std::vector<CuratedPuzzle>& all_puzzles() const { return puzzles_; }
    std::vector<const CuratedPuzzle*> list_visible(PuzzleFilter filter = PuzzleFilter::All) const;
    std::optional<CuratedPuzzle> get_puzzle(const std::string& id) const;

    // 1-based index within the active ruleset's visible puzzle list, or 0 if not visible.
    int visible_index_of(const std::string& id) const;
    int visible_total() const;

    PuzzleProgress get_progress(const std::string& id) const;
    void record_attempt(const std::string& id, TileId chosen, int grade_value, int64_t now_sec = 0);
    PuzzleStats compute_stats() const;

    std::optional<CuratedPuzzle> next_puzzle(const std::string& current_id, bool failed_only = false) const;
    std::optional<CuratedPuzzle> prev_puzzle(const std::string& current_id, bool failed_only = false) const;
    std::optional<CuratedPuzzle> first_recommended_puzzle(bool failed_only = false) const;

private:
    static bool visible_in_ruleset(const CuratedPuzzle& p, const std::string& ruleset_id);
    bool load_bank_from_file(const std::filesystem::path& bank_path);
    std::optional<CuratedPuzzle> step_puzzle(const std::string& current_id, int delta, bool failed_only) const;

    std::filesystem::path app_root_;
    std::filesystem::path userdata_dir_;
    std::filesystem::path custom_bank_dir_;
    std::filesystem::path loaded_bank_path_;
    bool custom_bank_active_ = false;
    std::string active_ruleset_id_ = "sichuan";

    std::vector<CuratedPuzzle> puzzles_;
    std::unordered_map<std::string, size_t> by_id_;
    std::unordered_map<std::string, PuzzleProgress> progress_;
};

} // namespace mt
