#pragma once

#include "core/tile.hpp"

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace mt {

struct TableScenario;
struct AnalysisReport;

enum class DrillMode : uint8_t {
    RandomMatch,      // 随机实战局势何切
    Dingque,          // 专项1: 定缺专项
    SwapThree,        // 专项2: 换三张专项（开局同色换3张）
    KoujueChaidada,   // 专项3: 口诀拆搭（六搭不拆三/边肚大肚/三对拆对）
    MustKnowShapes,   // 专项4: 必记牌型（四人/七人抬轿/强靠对）
    TenpaiSpeed,      // 专项5: 听牌速算（多选全部听口）
    XuanjiaoDefense,  // 专项6: 一进听选叫与中尾盘盯防
    PengGangDecision, // 专项7: 碰杠抉择（过/碰/直杠/补杠/暗杠）
    EndgameChajiao,   // 专项8: 残局查叫、杠牌退税与海底防多响
    CustomReview      // 自定义摆牌复盘
};

struct DrillDescriptor {
    DrillMode mode = DrillMode::RandomMatch;
    std::string title;
    std::string subtitle;
};

struct RulesetCatalogItem {
    std::string id;           // Canonical ruleset ID (e.g. "sichuan", "riichi", "guobiao", "guangdong")
    std::string short_name;   // Concise UI pill label (e.g. "四川麻将")
    std::string display_name; // Full display name
    std::string tag_summary;  // Short capability summary (e.g. "108张 · 换三张 · 定缺 · 查大叫")
    std::string description;  // One-sentence explanation shown in picker card
    bool implemented = false; // True when a concrete IRuleset is registered in RulesetRegistry
};

struct TileSpace {
    bool allow_wan = true;
    bool allow_tong = true;
    bool allow_tiao = true;
    bool allow_honors = false;

    int total_tile_kinds() const {
        return (allow_wan ? 9 : 0) + (allow_tong ? 9 : 0) + (allow_tiao ? 9 : 0) + (allow_honors ? 7 : 0);
    }
    int total_deck_tiles() const { return total_tile_kinds() * 4; }
    bool allows(TileId t) const {
        if (!is_valid_tile(t)) return false;
        switch (tile_suit(t)) {
            case Suit::Wan:   return allow_wan;
            case Suit::Tong:  return allow_tong;
            case Suit::Tiao:  return allow_tiao;
            case Suit::Honor: return allow_honors;
            default:          return false;
        }
    }
};

struct SuitDingqueScore {
    Suit suit = Suit::None;
    int tile_count = 0;
    int complete_melds = 0;
    int ryanmen_count = 0;
    int pair_count = 0;
    int edge_isolated_count = 0;
    double keep_score = 0.0; // Higher means more valuable to KEEP; lowest keep_score is best to VOID
    std::string reason;
};

struct DingqueReport {
    Suit recommended_void = Suit::Wan;
    std::vector<SuitDingqueScore> suit_scores; // Sorted ascending by keep_score (best void first)
    std::string summary;
    std::vector<std::string> triggered_tags;
};

// Swap-3 (换三张) evaluation option & report
struct SwapThreeOption {
    Suit suit = Suit::None;
    std::array<TileId, 3> tiles = {kInvalidTile, kInvalidTile, kInvalidTile}; // sorted ascending
    double score = 0.0; // Higher is better to swap out
    bool clears_suit = false;
    bool breaks_complete_meld = false;
    bool sends_middle_sequence = false;
    std::string reason;
};

struct SwapThreeReport {
    std::array<TileId, 3> recommended_tiles = {kInvalidTile, kInvalidTile, kInvalidTile};
    Suit recommended_suit = Suit::None;
    std::vector<SwapThreeOption> top_options; // Sorted descending by score
    std::string summary;
    std::vector<std::string> triggered_tags;
};

// Peng / Gang (碰/杠抉择) action, option & report
enum class MeldAction : uint8_t {
    Pass = 0,       // 过（不碰/不杠）
    Peng,           // 碰
    ExposedGang,    // 直杠（点杠 / 刮风）
    AddedGang,      // 补杠（面下杠 / 刮风）
    ConcealedGang   // 暗杠（下雨）
};

std::string meld_action_to_zh(MeldAction action);

struct MeldDecisionOption {
    MeldAction action = MeldAction::Pass;
    double score = 0.0;
    int shanten_after = 8;
    int best_ukeire_count = 0;
    TileId followup_discard = kInvalidTile;
    std::string risk_label;
    std::string reason;
};

struct MeldDecisionReport {
    MeldAction recommended_action = MeldAction::Pass;
    std::vector<MeldDecisionOption> options; // Sorted descending by score
    std::string summary;
    std::vector<std::string> triggered_tags;
};

class IRuleset {
public:
    virtual ~IRuleset() = default;

    virtual std::string id() const = 0;
    virtual std::string short_name() const { return display_name(); }
    virtual std::string display_name() const = 0;
    virtual std::string tag_summary() const { return ""; }
    virtual std::string description() const = 0;
    virtual TileSpace tile_space() const = 0;

    virtual bool requires_void_suit() const = 0;
    virtual bool supports_swap_three() const { return false; }
    virtual bool allow_chi() const = 0;
    virtual bool allow_seven_pairs() const = 0;
    virtual bool allow_four_as_two_pairs() const = 0; // Sichuan 龙七对 = true; Riichi = false

    // Self-describing drill list so UI adapts automatically when switching rulesets (OCP)
    virtual std::vector<DrillDescriptor> supported_drills() const {
        return {
            {DrillMode::KoujueChaidada,   "口诀拆搭",   "六搭不拆三 · 边肚大肚"},
            {DrillMode::MustKnowShapes,   "必记牌型",   "四人/七人抬轿 · 强靠对"},
            {DrillMode::TenpaiSpeed,      "听牌速算",   "多面听与复合听口多选"},
            {DrillMode::XuanjiaoDefense,  "选叫与盯防", "一进听分级 · 中尾盘防守"},
            {DrillMode::PengGangDecision, "碰杠抉择",   "副露提速与攻守风控"}
        };
    }

    virtual AnalysisReport analyze_discards(const TableScenario& scenario) const = 0;
    virtual DingqueReport evaluate_dingque(const Hand& hand) const = 0;
    virtual SwapThreeReport evaluate_swap_three(const Hand& /*hand*/) const { return {}; }
    virtual MeldDecisionReport evaluate_meld_decision(const TableScenario& /*scenario*/) const { return {}; }
};

class RulesetRegistry {
public:
    static RulesetRegistry& instance();

    void register_ruleset(std::shared_ptr<IRuleset> ruleset);
    std::shared_ptr<IRuleset> get(const std::string& id) const;
    std::vector<std::shared_ptr<IRuleset>> list_all() const;
    // Returns all registered rulesets (implemented=true) plus planned expansion slots (implemented=false).
    // Once a planned ruleset ID is registered, it automatically upgrades in place without duplicates.
    std::vector<RulesetCatalogItem> catalog() const;

private:
    RulesetRegistry();
    std::vector<std::shared_ptr<IRuleset>> ordered_;
    std::unordered_map<std::string, std::shared_ptr<IRuleset>> by_id_;
};

} // namespace mt
