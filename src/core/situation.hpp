#pragma once

#include "core/ruleset.hpp"
#include "core/shape_classifier.hpp"
#include "core/tile.hpp"
#include "core/ukeire.hpp"

#include <array>
#include <string>
#include <vector>

namespace mt {

enum class RoundPhase : uint8_t {
    Opening, // 序盘 (1-5 巡)
    Middle,  // 中盘 (6-11 巡)
    Late     // 尾盘 (12+ 巡)
};

enum class SafetyLevel : uint8_t {
    Genbutsu = 0,     // L1 现物熟张
    WallProtected,    // L2 壁牌保护边张
    SeenSafe,         // L3 场现熟张
    SujiOrEdgeSafe,   // L4 单筋/早巡外侧
    LiveEdge,         // L5 边张生张
    LiveMiddle,       // L6 中张生张
    HighDangerBigHand // L7 对手天缺/清一色/大番高危生张
};

struct TimedDiscard {
    TileId tile = kInvalidTile;
    int turn = 1;
    bool is_tsumogiri = false; // false=手切(从手牌打出), true=摸切(摸啥打啥)
};

struct ThreatSignal {
    int seat = 1; // 1=下家, 2=对家, 3=上家
    std::string seat_name;
    std::string tag_id;     // e.g. "opponent_early_void", "qingyise_threat", "live_hoarding"
    std::string badge;      // Short UI badge e.g. "2巡天缺"
    std::string detail;     // Full explanation
    Suit dangerous_suit = Suit::None;
    int severity = 1;       // 1=留意, 2=警戒, 3=高危
};

struct OpponentState {
    int seat = 1; // 1=下家(右), 2=对家(上), 3=上家(左)
    std::string name;
    Suit void_suit = Suit::None;
    int void_cleared_turn = 0; // 0 = not yet cleared, 1..3 = 天缺!
    std::vector<TimedDiscard> discards;
    std::vector<Meld> melds;
    bool already_won = false;
    bool suspected_tenpai = false; // Populated by OpponentAnalyzer (连摸切疑听/摸切转手切/三副露)
    std::vector<ThreatSignal> threats;
};

struct VisiblePool {
    std::array<uint8_t, kMaxTileTypes> extra_visible{}; // River + all open melds (excluding self concealed hand)
    std::array<uint8_t, kMaxTileTypes> river_only{};    // All discards in rivers
    int wall_remaining = 55;

    int remaining_copies(TileId t, const Hand& self_hand) const;
    bool is_river_seen(TileId t) const { return is_valid_tile(t) && river_only[t] > 0; }
    bool is_wall_protected(TileId t, const Hand& self_hand) const;
};

struct MeldOpportunity {
    TileId target_tile = kInvalidTile;     // Offered discard or self-drawn 4th tile
    int from_seat = 0;                     // 0=自摸(暗杠/补杠), 1=下家, 2=对家, 3=上家
    std::vector<MeldAction> legal_actions; // Always includes MeldAction::Pass + legal Peng/Gang actions
};

struct TableScenario {
    std::string id;
    std::string ruleset_id = "sichuan";
    DrillMode mode = DrillMode::RandomMatch;
    std::string title;
    std::string prompt_hint;

    int turn = 6;
    RoundPhase phase = RoundPhase::Middle;
    Suit self_void_suit = Suit::Wan;
    bool self_has_void_advantage = false;
    Hand self_hand;
    std::vector<TimedDiscard> self_discards;

    std::array<OpponentState, 3> opponents; // [0]=下家(右), [1]=对家(上), [2]=上家(左)
    VisiblePool visible_pool;
    MeldOpportunity meld_opportunity; // Populated for DrillMode::PengGangDecision

    // Populated by OpponentAnalyzer
    std::vector<ThreatSignal> all_threats;

    // Curated puzzle / pure hand-efficiency drill metadata (empty for generated scenarios)
    bool pure_hand_mode = false;
    std::string curated_puzzle_id;
    std::string curated_category;
    std::string curated_topic_tag;
    std::string curated_explanation;
    std::vector<TileId> focus_hint_tiles;

    void rebuild_visible_pool(const TileSpace& space);
};

struct DiscardCandidate {
    TileId tile = kInvalidTile;
    UkeireSummary ukeire;
    bool violates_void_rule = false;
    bool regresses_shanten = false;

    SafetyLevel safety = SafetyLevel::SeenSafe;
    double efficiency_score = 0.0;
    double safety_score = 0.0;
    double expected_fan = 0.0;        // Expected Sichuan fan (exact weighted at tenpai)
    double expected_multiplier = 1.0; // Expected payout multiplier (1x ~ 32x)
    int root_count = 0;               // Locked 4-of-a-kind roots (根)
    double ev_score = 0.0;            // Net expected base-point EV (win EV - deal-in EV + chajiao EV)
    double combined_score = 0.0;

    int efficiency_rank = 1;
    int combined_rank = 1;
    std::string value_label; // e.g. "平胡 1x", "1根 2x", "清一色 4x", "龙七对 8x"
    std::string value_detail;
    std::string safety_label;
    std::string safety_note;
};

struct AnalysisReport {
    int base_shanten = 8;
    int wall_remaining = 55;
    int self_gang_count = 0;
    bool must_clear_void = false;
    bool is_chajiao_window = false; // wall_remaining <= 16
    bool is_last_four = false;      // wall_remaining <= 4 (海底强制胡/防一炮多响)
    bool endgame_bailout = false;   // 残局无望2向听以上面对高危对手建议彻底弃和
    TileId best_efficiency_tile = kInvalidTile;
    TileId best_combined_tile = kInvalidTile;
    std::vector<DiscardCandidate> candidates; // Sorted by combined_score descending
    std::vector<ThreatSignal> threats;
    std::vector<MatchedRuleTag> hand_tags;
    std::string phase_guidance;
};

RoundPhase turn_to_phase(int turn);
std::string phase_to_zh(RoundPhase phase);
std::string safety_to_zh(SafetyLevel level);
std::string drill_mode_to_zh(DrillMode mode);

// Analyzes opponent rivers/melds/void suits and populates scenario.all_threats & opponents[i].threats.
void analyze_opponents(TableScenario& scenario);

// Evaluates safety level and score of discarding `tile` given current table scenario.
void evaluate_discard_safety(const TableScenario& scenario, TileId tile, DiscardCandidate& out);

} // namespace mt
