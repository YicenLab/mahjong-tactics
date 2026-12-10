#pragma once

#include "coach/knowledge_base.hpp"
#include "core/ruleset.hpp"
#include "core/situation.hpp"

#include <string>
#include <vector>

namespace mt {

enum class VerdictGrade : uint8_t {
    Optimal = 0,        // 最优解
    Acceptable = 1,     // 次优可打
    EfficiencyFlaw = 2, // 牌效瑕疵
    MajorMistake = 3    // 严重失误（退向听/未打缺/高危点炮）
};

struct OfflineReview {
    VerdictGrade grade = VerdictGrade::Optimal;
    std::string verdict_title;    // e.g. "最优解" / "牌效瑕疵 · 排名 #2 / 9"
    std::string headline_summary; // Concise 1-2 line comparison
    std::string defense_summary;  // Independent defense/situation note
    std::vector<MatchedRuleTag> matched_tags;
    KbQueryResult kb_citations;
    AnalysisReport analysis;

    // Extra details for TenpaiSpeed / Dingque / SwapThree / PengGangDecision drills
    std::vector<TileId> expected_waits;
    std::vector<TileId> correct_waits;
    std::vector<TileId> extra_wrong_waits;
    std::vector<TileId> missed_waits;
    DingqueReport dingque_report;
    Suit user_void_choice = Suit::None;
    TileId user_discard = kInvalidTile;

    SwapThreeReport swap_three_report;
    std::array<TileId, 3> user_swap_tiles = {kInvalidTile, kInvalidTile, kInvalidTile};

    MeldDecisionReport meld_report;
    MeldAction user_meld_action = MeldAction::Pass;
};

class OfflineCoach {
public:
    static OfflineReview review_discard(
        const TableScenario& scenario,
        TileId user_discard,
        const IRuleset& ruleset,
        const KnowledgeBase& kb,
        KbMountMode mount_mode);

    static OfflineReview review_tenpai(
        const TableScenario& scenario,
        const std::vector<TileId>& user_waits,
        const IRuleset& ruleset,
        const KnowledgeBase& kb,
        KbMountMode mount_mode);

    static OfflineReview review_dingque(
        const TableScenario& scenario,
        Suit user_void_suit,
        const IRuleset& ruleset,
        const KnowledgeBase& kb,
        KbMountMode mount_mode);

    static OfflineReview review_swap_three(
        const TableScenario& scenario,
        const std::vector<TileId>& user_tiles,
        const IRuleset& ruleset,
        const KnowledgeBase& kb,
        KbMountMode mount_mode);

    static OfflineReview review_meld_decision(
        const TableScenario& scenario,
        MeldAction user_action,
        const IRuleset& ruleset,
        const KnowledgeBase& kb,
        KbMountMode mount_mode);
};

} // namespace mt
