#pragma once

#include "core/ruleset.hpp"
#include "core/tile.hpp"

#include <string>
#include <vector>

namespace mt {

struct MatchedRuleTag {
    std::string tag_id;      // Canonical tag matching KnowledgeBase (e.g. "six_blocks_keep_three")
    std::string title;       // Human-readable name (e.g. "六搭不拆三")
    std::string explanation; // Specific hand-grounded evidence
    int importance = 50;     // Higher = more relevant to display first
};

struct BlockSummary {
    int complete_melds = 0;
    int pairs = 0;
    int ryanmen = 0;        // 双面搭 (23..78)
    int kanchan = 0;        // 嵌搭 (13..79)
    int penchan = 0;        // 边搭 (12, 89)
    int pair_taatsu = 0;    // 对搭结构 (如 223, 334, 668)
    int middle_pair_taatsu = 0; // 中对搭 (如 233, 344, 566)
    int total_blocks = 0;   // 面子 + 有效搭子 + 对子
    bool has_overlap_ukeire = false;
    bool has_biandu = false; // 边肚 (4456 / 5567 / 4566)
    bool has_dadu = false;   // 大肚 (3445 / 4556)
    bool has_four_run = false;  // 四连 (4567)
    bool has_five_run = false;  // 五连 (34567)
    bool has_seven_run = false; // 七连 (1234567)
    bool has_ankou_single = false; // 暗刻+单张 (6667)
    bool has_ankou_jump = false;   // 暗刻+跳张 (6668)
    bool has_siren_taijiao = false; // 四人抬轿
    bool has_qiren_taijiao = false; // 七人抬轿
    bool has_liangduiban = false;   // 两对半
    bool has_yiduishuangda = false; // 一对双搭
    bool has_yiduisandan = false;   // 一对三单
    std::string yijinting_label;    // 对应《麻将选叫》一进听结构名称
};

// Decomposes a hand into blocks/shapes for rule-tag classification.
BlockSummary analyze_hand_blocks(const Hand& hand, Suit void_suit = Suit::None);

// Detects all applicable rule tags for a 14-tile hand before/after choosing best vs user discard.
std::vector<MatchedRuleTag> classify_discard_tags(
    const Hand& hand14,
    TileId user_discard,
    TileId best_discard,
    Suit void_suit,
    int shanten_after_best,
    int ukeire_kinds_best,
    int ukeire_count_best);

// Detects wait-shape pattern tags for a tenpai hand (corresponding to 00 听牌牌型.md).
std::vector<MatchedRuleTag> classify_wait_pattern_tags(const Hand& hand13, Suit void_suit = Suit::None);

} // namespace mt
