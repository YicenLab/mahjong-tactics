#include "coach/prompt_builder.hpp"

#include <cstdio>
#include <sstream>

namespace mt {

std::vector<ChatMessage> PromptBuilder::build_initial_messages(
    const TableScenario& scenario,
    const OfflineReview& review) {
    std::ostringstream sys;
    bool is_sichuan = (scenario.ruleset_id == "sichuan");
    sys << (is_sichuan ? "你是一位严谨、专业的四川麻将（血战/川麻）牌理与实战教练。\n"
                       : "你是一位严谨、专业的中国麻将牌理与实战教练（当前为三门无定缺通用牌效规则）。\n")
        << "【防幻觉硬约束】\n"
        << "1. 下文给出的【精确牌理引擎结果】（向听数、有效进张门数/剩余机会数、优质进张、预期番数/打点倍率、EV 净期望、听牌集合、安全度评级与残局查叫状态）为唯一数学事实来源（Ground Truth）。\n"
        << "2. 严禁自行重新计算或编造任何与引擎不一致的进张数或向听数。\n"
        << "3. 讲解时优先使用《雀理手札》中的核心术语（如六搭不拆三、边肚、大肚、四人抬轿、七人抬轿、选叫、天缺盯防），并清晰注明参考来源（区分雀理手札与通用进阶知识库）。\n"
        << "4. 表达简洁有条理，控制在 250~400 字以内：先直接点评用户选择的问题或亮点，再解释最优牌的拆牌/改良逻辑，最后结合巡目与对手缺门/牌河补充防守或后续摸牌建议。";

    std::ostringstream usr;
    usr << "## 当前局面\n";
    usr << "- 模式：" << drill_mode_to_zh(scenario.mode) << " | 题目：" << scenario.title << "\n";
    usr << "- 巡目：第 " << scenario.turn << " 巡（" << phase_to_zh(scenario.phase)
        << "），牌山剩余约 " << scenario.visible_pool.wall_remaining << " 张";
    if (review.analysis.is_last_four) usr << " [海底最后4张必胡阶段]";
    else if (review.analysis.is_chajiao_window) usr << " [残局查大叫窗口]";
    if (review.analysis.self_gang_count > 0) {
        usr << "，我方已有 " << review.analysis.self_gang_count << " 杠（无叫须退税）";
    }
    usr << "\n";
    usr << "- 我方手牌：" << scenario.self_hand.to_string_zh();
    if (is_valid_tile(scenario.self_hand.drawn_tile)) {
        usr << "（刚摸入：" << tile_to_zh(scenario.self_hand.drawn_tile) << "）";
    }
    if (scenario.self_void_suit != Suit::None) {
        usr << "\n- 我方定缺：" << suit_to_zh(scenario.self_void_suit) << "\n";
    } else {
        usr << "\n- 当前规则：通用无缺（三门全用）\n";
    }

    usr << "- 对手局势：\n";
    for (const auto& opp : scenario.opponents) {
        usr << "  * " << opp.name << "（";
        if (opp.void_suit != Suit::None) {
            usr << "缺" << suit_to_zh(opp.void_suit);
            if (opp.void_cleared_turn > 0 && opp.void_cleared_turn <= 3) {
                usr << "，" << opp.void_cleared_turn << "巡天缺";
            }
            usr << "，";
        }
        usr << "副露数 " << opp.melds.size() << "）";
        if (opp.suspected_tenpai) usr << " [疑似听牌]";
        if (!opp.threats.empty()) {
            usr << " [警报: ";
            for (size_t ti = 0; ti < opp.threats.size(); ++ti) {
                if (ti > 0) usr << " / ";
                usr << opp.threats[ti].badge;
            }
            usr << "]";
        }
        if (!opp.discards.empty()) {
            const auto& ld = opp.discards.back();
            usr << "，最近一舍：" << tile_to_zh(ld.tile) << (ld.is_tsumogiri ? "(摸切)" : "(手切)");
        }
        usr << "\n";
    }

    usr << "\n## 精确牌理引擎结果（Ground Truth，禁止修改数值）\n";
    usr << "- 离线判定：" << review.verdict_title << "\n";
    usr << "- 摘要：" << review.headline_summary << "\n";
    if (!review.defense_summary.empty()) {
        usr << "- 局势与防守提示：" << review.defense_summary << "\n";
    }

    if (scenario.mode == DrillMode::Dingque) {
        usr << "- 用户选择定缺：" << suit_to_zh(review.user_void_choice) << "\n";
        for (const auto& s : review.dingque_report.suit_scores) {
            usr << "  * " << suit_to_zh(s.suit) << "：" << s.reason << "（保留分 " << static_cast<int>(s.keep_score) << "）\n";
        }
    } else if (scenario.mode == DrillMode::SwapThree) {
        std::vector<TileId> uv(review.user_swap_tiles.begin(), review.user_swap_tiles.end());
        usr << "- 用户选择换出：" << tiles_to_compact_zh(uv) << "\n";
        usr << "- 引擎候选换牌对比（Top 4）：\n";
        int shown = 0;
        for (const auto& o : review.swap_three_report.top_options) {
            if (++shown > 4) break;
            std::vector<TileId> tv(o.tiles.begin(), o.tiles.end());
            usr << "  " << shown << ". 换 " << tiles_to_compact_zh(tv)
                << "（分 " << static_cast<int>(o.score) << "）：" << o.reason << "\n";
        }
    } else if (scenario.mode == DrillMode::PengGangDecision) {
        usr << "- 目标牌张：" << tile_to_zh(scenario.meld_opportunity.target_tile)
            << (scenario.meld_opportunity.from_seat == 0 ? "（自摸第4张）" : "（对手打出）") << "\n";
        usr << "- 用户抉择：" << meld_action_to_zh(review.user_meld_action) << "\n";
        for (const auto& o : review.meld_report.options) {
            usr << "  * " << meld_action_to_zh(o.action)
                << " | " << (o.shanten_after <= 0 ? "听牌" : (std::to_string(o.shanten_after) + "向听"))
                << " · 余" << o.best_ukeire_count << "张"
                << " | 风险：" << o.risk_label
                << " | 综合分：" << static_cast<int>(o.score)
                << " | " << o.reason << "\n";
        }
    } else if (scenario.mode == DrillMode::TenpaiSpeed) {
        usr << "- 正确听牌：" << tiles_to_compact_zh(review.expected_waits) << "\n";
        if (!review.missed_waits.empty()) usr << "- 用户漏选：" << tiles_to_compact_zh(review.missed_waits) << "\n";
        if (!review.extra_wrong_waits.empty()) usr << "- 用户误选：" << tiles_to_compact_zh(review.extra_wrong_waits) << "\n";
    } else {
        usr << "- 候选出牌对比（Top 5）：\n";
        int shown = 0;
        for (const auto& c : review.analysis.candidates) {
            if (shown >= 5 && c.tile != review.user_discard) continue;
            usr << "  " << c.combined_rank << ". 打 " << tile_to_zh(c.tile);
            if (c.tile == review.user_discard) usr << " [用户所选]";
            char ev_buf[24];
            std::snprintf(ev_buf, sizeof(ev_buf), "%+.1f", c.ev_score);
            usr << " | " << (c.ukeire.shanten <= 0 ? "听牌" : (std::to_string(c.ukeire.shanten) + "向听"))
                << " | " << c.ukeire.ukeire_kinds << "门" << c.ukeire.remaining_count << "张"
                << " | 优质" << c.ukeire.good_shape_kinds << "门"
                << " | 打点：" << c.value_label
                << " | 安全度：" << c.safety_label
                << " | EV：" << ev_buf << "\n";
            ++shown;
        }
    }

    usr << "\n## 命中的知识库原文（请优先引用雀理手札）\n";
    for (const auto& e : review.kb_citations.primary) {
        usr << "### " << kb_layer_badge(e.layer, e.scope) << " " << e.source_file << " - " << e.heading << "\n";
        usr << e.summary << "\n\n";
    }
    for (const auto& e : review.kb_citations.supplementary) {
        usr << "### [补充原理] " << kb_layer_badge(e.layer, e.scope) << " " << e.heading << "\n";
        usr << e.summary << "\n\n";
    }

    usr << "请基于以上精确数据与知识库给出清晰、有深度的教练点评。";

    return {
        ChatMessage{"system", sys.str()},
        ChatMessage{"user", usr.str()}
    };
}

} // namespace mt
