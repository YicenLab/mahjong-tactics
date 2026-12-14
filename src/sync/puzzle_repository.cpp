#include "sync/puzzle_repository.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <utility>

namespace mt {

using json = nlohmann::json;

namespace {

Suit parse_puzzle_void_suit(const std::string& s) {
    if (s.empty()) return Suit::None;
    if (s == "wan" || s == "m" || s == "万") return Suit::Wan;
    if (s == "tong" || s == "p" || s == "筒") return Suit::Tong;
    if (s == "tiao" || s == "s" || s == "条") return Suit::Tiao;
    return parse_suit(s).value_or(Suit::None);
}

std::vector<TileId> parse_code_array(const json& arr) {
    std::vector<TileId> out;
    if (!arr.is_array()) return out;
    for (const auto& item : arr) {
        if (!item.is_string()) continue;
        auto parsed = parse_tile_list(item.get<std::string>());
        for (TileId t : parsed) {
            if (is_valid_tile(t) && std::find(out.begin(), out.end(), t) == out.end()) {
                out.push_back(t);
            }
        }
    }
    return out;
}

bool matches_filter(const CuratedPuzzle& p, const PuzzleProgress& prog, PuzzleFilter filter) {
    switch (filter) {
        case PuzzleFilter::All:          return true;
        case PuzzleFilter::Unpassed:     return !prog.passed;
        case PuzzleFilter::Failed:       return prog.needs_retry();
        case PuzzleFilter::TenpaiSelect: return p.shanten_after == 0;
        case PuzzleFilter::OneShanten:   return p.shanten_after == 1;
        case PuzzleFilter::MultiShanten: return p.shanten_after >= 2;
    }
    return true;
}

json progress_to_json(const PuzzleProgress& p) {
    return json{
        {"puzzle_id", p.puzzle_id},
        {"attempts", p.attempts},
        {"passes", p.passes},
        {"fails", p.fails},
        {"passed", p.passed},
        {"optimal_passed", p.optimal_passed},
        {"last_grade", p.last_grade},
        {"last_chosen", static_cast<int>(p.last_chosen)},
        {"last_attempted_at", p.last_attempted_at}
    };
}

PuzzleProgress progress_from_json(const json& j) {
    PuzzleProgress p;
    p.puzzle_id = j.value("puzzle_id", "");
    p.attempts = j.value("attempts", 0);
    p.passes = j.value("passes", 0);
    p.fails = j.value("fails", 0);
    p.passed = j.value("passed", false);
    p.optimal_passed = j.value("optimal_passed", false);
    p.last_grade = j.value("last_grade", -1);
    int raw_tile = j.value("last_chosen", static_cast<int>(kInvalidTile));
    p.last_chosen = (raw_tile >= 0 && raw_tile < kMaxTileTypes)
        ? static_cast<TileId>(raw_tile)
        : kInvalidTile;
    p.last_attempted_at = j.value("last_attempted_at", int64_t{0});
    return p;
}

} // namespace

PuzzleRepository::PuzzleRepository(std::filesystem::path app_root, std::filesystem::path userdata_dir)
    : app_root_(std::move(app_root)), userdata_dir_(std::move(userdata_dir)) {}

bool PuzzleRepository::visible_in_ruleset(const CuratedPuzzle& p, const std::string& ruleset_id) {
    if (ruleset_id == "sichuan") return p.scope == "common";
    return p.scope == "common" || p.scope == "general" || p.scope == ruleset_id;
}

void PuzzleRepository::set_active_ruleset(const std::string& ruleset_id) {
    active_ruleset_id_ = ruleset_id.empty() ? "sichuan" : ruleset_id;
}

void PuzzleRepository::set_custom_bank_dir(std::filesystem::path dir) {
    custom_bank_dir_ = std::move(dir);
}

bool PuzzleRepository::load_bank_from_file(const std::filesystem::path& bank_path) {
    puzzles_.clear();
    by_id_.clear();

    std::ifstream ifs(bank_path, std::ios::binary);
    if (!ifs.is_open()) return false;

    json root;
    try {
        ifs >> root;
    } catch (...) {
        return false;
    }

    if (!root.contains("puzzles") || !root["puzzles"].is_array()) return false;

    for (const auto& item : root["puzzles"]) {
        CuratedPuzzle p;
        p.id = item.value("id", "");
        if (p.id.empty()) continue;
        p.source_id = item.value("source_id", 0);
        p.scope = item.value("scope", "common");
        p.void_suit = parse_puzzle_void_suit(item.value("void_suit", ""));
        p.hand_code = item.value("hand", "");
        if (item.contains("focus_options")) p.focus_options = parse_code_array(item["focus_options"]);
        if (item.contains("best_tiles")) p.best_tiles = parse_code_array(item["best_tiles"]);
        p.shanten_after = item.value("shanten_after", 1);
        p.category = item.value("category", "");
        p.topic_tag = item.value("topic_tag", "");
        p.explanation = item.value("explanation", "");

        by_id_[p.id] = puzzles_.size();
        puzzles_.push_back(std::move(p));
    }
    return !puzzles_.empty();
}

bool PuzzleRepository::load_bank() {
    puzzles_.clear();
    by_id_.clear();
    custom_bank_active_ = false;
    loaded_bank_path_.clear();

    std::error_code ec;
    if (!custom_bank_dir_.empty() && std::filesystem::exists(custom_bank_dir_, ec)) {
        if (std::filesystem::is_regular_file(custom_bank_dir_, ec) && custom_bank_dir_.extension() == ".json") {
            if (load_bank_from_file(custom_bank_dir_)) {
                custom_bank_active_ = true;
                loaded_bank_path_ = custom_bank_dir_;
                return true;
            }
        } else if (std::filesystem::is_directory(custom_bank_dir_, ec)) {
            const std::filesystem::path preferred = custom_bank_dir_ / "chaidada_puzzles.json";
            if (std::filesystem::is_regular_file(preferred, ec) && load_bank_from_file(preferred)) {
                custom_bank_active_ = true;
                loaded_bank_path_ = preferred;
                return true;
            }
            std::vector<std::filesystem::path> jsons;
            for (const auto& entry : std::filesystem::directory_iterator(custom_bank_dir_, ec)) {
                if (ec) break;
                if (entry.is_regular_file(ec) && entry.path().extension() == ".json") {
                    jsons.push_back(entry.path());
                }
            }
            std::sort(jsons.begin(), jsons.end());
            for (const auto& candidate : jsons) {
                if (load_bank_from_file(candidate)) {
                    custom_bank_active_ = true;
                    loaded_bank_path_ = candidate;
                    return true;
                }
            }
        }
    }

    const std::filesystem::path builtin_path = app_root_ / "data" / "puzzles" / "chaidada_puzzles.json";
    if (load_bank_from_file(builtin_path)) {
        custom_bank_active_ = false;
        loaded_bank_path_ = builtin_path;
        return true;
    }
    return false;
}

bool PuzzleRepository::load_progress() {
    progress_.clear();
    const std::filesystem::path file = userdata_dir_ / "puzzle_progress.json";
    if (!std::filesystem::exists(file)) return true;

    std::ifstream ifs(file, std::ios::binary);
    if (!ifs.is_open()) return false;

    json root;
    try {
        ifs >> root;
    } catch (...) {
        return false;
    }

    if (root.contains("progress") && root["progress"].is_array()) {
        for (const auto& item : root["progress"]) {
            auto p = progress_from_json(item);
            if (!p.puzzle_id.empty()) progress_[p.puzzle_id] = std::move(p);
        }
    }
    return true;
}

bool PuzzleRepository::save_progress() const {
    std::error_code ec;
    std::filesystem::create_directories(userdata_dir_, ec);

    std::vector<PuzzleProgress> ordered;
    ordered.reserve(progress_.size());
    for (const auto& [k, v] : progress_) ordered.push_back(v);
    std::sort(ordered.begin(), ordered.end(), [](const PuzzleProgress& a, const PuzzleProgress& b) {
        return a.puzzle_id < b.puzzle_id;
    });

    json root;
    root["schema_version"] = 1;
    root["progress"] = json::array();
    for (const auto& p : ordered) root["progress"].push_back(progress_to_json(p));

    const std::filesystem::path file = userdata_dir_ / "puzzle_progress.json";
    std::ofstream ofs(file, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs << root.dump(2);
    return ofs.good();
}

std::vector<const CuratedPuzzle*> PuzzleRepository::list_visible(PuzzleFilter filter) const {
    std::vector<const CuratedPuzzle*> out;
    for (const auto& p : puzzles_) {
        if (!visible_in_ruleset(p, active_ruleset_id_)) continue;
        const auto prog = get_progress(p.id);
        if (matches_filter(p, prog, filter)) out.push_back(&p);
    }
    return out;
}

std::optional<CuratedPuzzle> PuzzleRepository::get_puzzle(const std::string& id) const {
    auto it = by_id_.find(id);
    if (it == by_id_.end()) return std::nullopt;
    return puzzles_[it->second];
}

int PuzzleRepository::visible_index_of(const std::string& id) const {
    int idx = 0;
    for (const auto& p : puzzles_) {
        if (!visible_in_ruleset(p, active_ruleset_id_)) continue;
        ++idx;
        if (p.id == id) return idx;
    }
    return 0;
}

int PuzzleRepository::visible_total() const {
    int count = 0;
    for (const auto& p : puzzles_) {
        if (visible_in_ruleset(p, active_ruleset_id_)) ++count;
    }
    return count;
}

PuzzleProgress PuzzleRepository::get_progress(const std::string& id) const {
    auto it = progress_.find(id);
    if (it != progress_.end()) return it->second;
    PuzzleProgress fresh;
    fresh.puzzle_id = id;
    return fresh;
}

void PuzzleRepository::record_attempt(const std::string& id, TileId chosen, int grade_value, int64_t now_sec) {
    if (id.empty()) return;
    auto& prog = progress_[id];
    prog.puzzle_id = id;
    prog.attempts += 1;
    prog.last_chosen = chosen;
    prog.last_grade = grade_value;
    prog.last_attempted_at = (now_sec > 0) ? now_sec : now_epoch_seconds();
    if (grade_value <= 1) {
        prog.passes += 1;
        prog.passed = true;
        if (grade_value == 0) prog.optimal_passed = true;
    } else {
        prog.fails += 1;
    }
}

PuzzleStats PuzzleRepository::compute_stats() const {
    PuzzleStats st;
    for (const auto& p : puzzles_) {
        if (!visible_in_ruleset(p, active_ruleset_id_)) continue;
        st.total++;
        const auto prog = get_progress(p.id);
        if (prog.attempts > 0) st.attempted++;
        if (prog.passed) st.passed++;
        if (prog.optimal_passed) st.optimal_passed++;
        if (prog.needs_retry()) st.wrong_pending++;
    }
    return st;
}

std::optional<CuratedPuzzle> PuzzleRepository::step_puzzle(
    const std::string& current_id,
    int delta,
    bool failed_only) const {
    const auto pool = list_visible(failed_only ? PuzzleFilter::Failed : PuzzleFilter::All);
    if (pool.empty()) return std::nullopt;
    for (size_t i = 0; i < pool.size(); ++i) {
        if (pool[i]->id == current_id) {
            const int target = static_cast<int>(i) + delta;
            if (target >= 0 && target < static_cast<int>(pool.size())) {
                return *pool[static_cast<size_t>(target)];
            }
            return std::nullopt;
        }
    }
    // If current item left the filtered queue (e.g. just cleared a failed puzzle), pick first available
    return *pool.front();
}

std::optional<CuratedPuzzle> PuzzleRepository::next_puzzle(const std::string& current_id, bool failed_only) const {
    return step_puzzle(current_id, 1, failed_only);
}

std::optional<CuratedPuzzle> PuzzleRepository::prev_puzzle(const std::string& current_id, bool failed_only) const {
    return step_puzzle(current_id, -1, failed_only);
}

std::optional<CuratedPuzzle> PuzzleRepository::first_recommended_puzzle(bool failed_only) const {
    if (failed_only) {
        auto failed = list_visible(PuzzleFilter::Failed);
        if (!failed.empty()) return *failed.front();
    }
    auto unpassed = list_visible(PuzzleFilter::Unpassed);
    if (!unpassed.empty()) return *unpassed.front();
    auto all = list_visible(PuzzleFilter::All);
    if (!all.empty()) return *all.front();
    return std::nullopt;
}

} // namespace mt
