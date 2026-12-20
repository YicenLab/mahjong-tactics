#include "coach/offline_coach.hpp"

#include "core/shanten.hpp"
#include "core/shape_classifier.hpp"

#include <algorithm>
#include <cstdio>
#include <set>

namespace mt {

OfflineReview OfflineCoach::review_discard(
    const TableScenario& scenario,
    TileId user_discard,
    const IRuleset& ruleset,
    const KnowledgeBase& kb,
    KbMountMode mount_mode) {
    OfflineReview rev;
    rev.user_discard = user_discard;
    rev.analysis = ruleset.analyze_discards(scenario);

    const DiscardCandidate* user_cand = nullptr;
    const DiscardCandidate* best_cand = rev.analysis.candidates.empty() ? nullptr : &rev.analysis.candidates.front();
    for (const auto& c : rev.analysis.candidates) {
        if (c.tile == user_discard) {
            user_cand = &c;
            break;
        }
    }

    if (!user_cand || !best_cand) {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = "无效出牌";
        rev.headline_summary = "手牌中不存在所选牌张。";
        return rev;
    }

    int total_cands = static_cast<int>(rev.analysis.candidates.size());
    double gap = best_cand->combined_score - user_cand->combined_score;

    if (user_cand->violates_void_rule) {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = rev.analysis.is_chajiao_window
            ? "严重失误 · 残局留缺将成花猪"
            : "严重失误 · 未优先打缺";
    } else if (user_cand->safety == SafetyLevel::HighDangerBigHand &&
               best_cand->safety != SafetyLevel::HighDangerBigHand &&
               (scenario.phase != RoundPhase::Opening || rev.analysis.is_last_four)) {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = rev.analysis.is_last_four
            ? ("海底高危多响风险 · 排名 #" + std::to_string(user_cand->combined_rank) + "/" + std::to_string(total_cands))
            : ("高危点炮风险 · 排名 #" + std::to_string(user_cand->combined_rank) + "/" + std::to_string(total_cands));
    } else if (user_cand->regresses_shanten && !best_cand->regresses_shanten &&
               !rev.analysis.endgame_bailout && !rev.analysis.is_last_four) {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = (rev.analysis.is_chajiao_window && best_cand->ukeire.shanten == 0)
            ? ("残局破听失误 · 查大叫/退税风险（#" + std::to_string(user_cand->combined_rank) + "/" + std::to_string(total_cands) + "）")
            : ("严重失误 · 退向听（排名 #" + std::to_string(user_cand->combined_rank) + "/" + std::to_string(total_cands) + "）");
    } else if (user_cand->combined_rank == 1 || gap <= 2.5) {
        rev.grade = VerdictGrade::Optimal;
        rev.verdict_title = scenario.pure_hand_mode ? "最优解 · 牌效与结构最佳"
                          : (rev.analysis.endgame_bailout ? "最优解 · 果断弃和避炮"
                          : (rev.analysis.is_last_four ? "最优解 · 海底精准风控" : "最优解 · 攻守打点兼优"));
    } else if (gap <= 14.0 && user_cand->ukeire.shanten == best_cand->ukeire.shanten) {
        rev.grade = VerdictGrade::Acceptable;
        rev.verdict_title = "次优可打 · 排名 #" + std::to_string(user_cand->combined_rank) + "/" +
                            std::to_string(total_cands);
    } else {
        rev.grade = VerdictGrade::EfficiencyFlaw;
        rev.verdict_title = "策略瑕疵 · 排名 #" + std::to_string(user_cand->combined_rank) + "/" +
                            std::to_string(total_cands);
    }

    auto fmt_shanten = [](int sh) -> std::string {
        if (sh <= 0) return "听牌";
        return std::to_string(sh) + "向听";
    };
    auto fmt_ev = [](double ev) -> std::string {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%+.1f", ev);
        return buf;
    };

    rev.headline_summary =
        "你打 " + tile_to_zh(user_cand->tile) + "（" + fmt_shanten(user_cand->ukeire.shanten) + " · " +
        std::to_string(user_cand->ukeire.ukeire_kinds) + "门" +
        std::to_string(user_cand->ukeire.remaining_count) + "张 · " +
        user_cand->value_label + " · " + user_cand->safety_label + " · EV " + fmt_ev(user_cand->ev_score) + "）";

    if (user_cand->tile != best_cand->tile) {
        rev.headline_summary += "\n综合推荐 " + tile_to_zh(best_cand->tile) + "（" +
            fmt_shanten(best_cand->ukeire.shanten) + " · " +
            std::to_string(best_cand->ukeire.ukeire_kinds) + "门" +
            std::to_string(best_cand->ukeire.remaining_count) + "张 · " +
            best_cand->value_label + " · " + best_cand->safety_label + " · EV " + fmt_ev(best_cand->ev_score) + "）";
    }
    if (rev.analysis.best_efficiency_tile != rev.analysis.best_combined_tile) {
        std::string reason_tag = rev.analysis.endgame_bailout ? "残局弃和防守权重"
                               : (rev.analysis.is_last_four ? "海底防多响风控"
                               : (best_cand->expected_fan > user_cand->expected_fan + 0.35
                                      ? "打点倍率（EV）与局势防守"
                                      : "当前局势防守与查叫权重"));
        rev.headline_summary += "\n提示：纯牌效最大为打 " + tile_to_zh(rev.analysis.best_efficiency_tile) +
                                "，但综合" + reason_tag + "后推荐打 " + tile_to_zh(best_cand->tile) + "。";
    }

    if (scenario.pure_hand_mode) {
        rev.defense_summary = "纯牌效题库模式：专注手牌拆搭结构与有效进张（已关闭他家放铳防守权重）。";
        if (!best_cand->value_detail.empty() && best_cand->expected_fan > 0.05) {
            rev.defense_summary += "\n牌型价值：" + best_cand->value_detail;
        }
    } else {
        rev.defense_summary = rev.analysis.phase_guidance;
        if (!best_cand->value_detail.empty() && best_cand->expected_fan > 0.05) {
            rev.defense_summary += "\n打点评估：" + best_cand->value_detail;
        }
        if (!user_cand->safety_note.empty()) {
            rev.defense_summary += "\n所选牌安全评估：" + user_cand->safety_note;
        }
    }

    // Collect rule tags from hand shape + user vs best discard + opponent threats
    rev.matched_tags = classify_discard_tags(
        scenario.self_hand, user_discard, best_cand->tile, scenario.self_void_suit,
        best_cand->ukeire.shanten, best_cand->ukeire.ukeire_kinds, best_cand->ukeire.remaining_count);

    std::vector<std::string> tag_ids;
    auto push_tag_unique = [&](std::string_view tid) {
        if (tid.empty()) return;
        for (const auto& existing : tag_ids) {
            if (existing == tid) return;
        }
        tag_ids.emplace_back(tid);
    };
    auto append_curated_topic_tags = [&](const std::string& topic_text) {
        if (topic_text.empty()) return;
        static constexpr std::pair<std::string_view, std::string_view> kTopicMap[] = {
            {"六搭", "six_blocks_keep_three"},
            {"五搭", "six_blocks_keep_three"},
            {"两对", "pair_count_rule"},
            {"三对", "pair_count_rule"},
            {"定将", "pair_count_rule"},
            {"雀头", "pair_count_rule"},
            {"对搭", "six_blocks_keep_three"},
            {"连牌", "biandu_vs_dadu"},
            {"复合形", "biandu_vs_dadu"},
            {"复合连张", "overlap_ukeire"},
            {"边肚", "biandu_vs_dadu"},
            {"大肚", "biandu_vs_dadu"},
            {"边搭", "edge_before_kanchan"},
            {"弱搭", "edge_before_kanchan"},
            {"卡搭", "edge_before_kanchan"},
            {"卡张", "edge_before_kanchan"},
            {"重叠", "overlap_ukeire"},
            {"重复", "overlap_ukeire"},
            {"好形", "yijinting_tier"},
            {"筋线", "suji_147_258_369"},
            {"四人抬轿", "siren_taijiao"},
            {"七人抬轿", "qiren_taijiao"},
            {"一向听", "yijinting_tier"},
            {"一进听", "yijinting_tier"},
            {"清一色", "qingyise_pivot"},
            {"七对", "qidui_pivot"},
            {"对对胡", "duiduihu_pivot"},
            {"单吊", "tanki_priority"},
            {"单调", "tanki_priority"},
            {"孤张", "isolated_tile_value"},
            {"孤立", "isolated_tile_value"},
            {"听口", "wait_patterns"},
            {"听牌", "wait_patterns"},
            {"多面听", "multi_wait_shapes"},
        };
        for (const auto& [kw, tid] : kTopicMap) {
            if (topic_text.find(kw) != std::string::npos) {
                push_tag_unique(tid);
            }
        }
    };
    append_curated_topic_tags(scenario.curated_topic_tag);
    for (const auto& t : rev.matched_tags) push_tag_unique(t.tag_id);

    // Pure hand tactical signals (wait quality vs raw count, tenpai shapes)
    if (best_cand->ukeire.shanten == 0) {
        push_tag_unique(best_cand->ukeire.ukeire_kinds >= 3 ? "multi_wait_shapes" : "wait_patterns");
        push_tag_unique("wait_patterns");
        if (best_cand->ukeire.ukeire_kinds == 1) {
            push_tag_unique("tanki_priority");
        }
    } else if (best_cand->ukeire.shanten == 1) {
        bool won_by_wait_quality = false;
        for (const auto& cand : rev.analysis.candidates) {
            if (cand.tile != best_cand->tile &&
                cand.ukeire.shanten == 1 &&
                cand.ukeire.remaining_count >= best_cand->ukeire.remaining_count &&
                best_cand->ukeire.good_shape_kinds > cand.ukeire.good_shape_kinds) {
                won_by_wait_quality = true;
                break;
            }
        }
        if (won_by_wait_quality) {
            push_tag_unique("yijinting_tier");
            push_tag_unique("overlap_ukeire");
        }
    }
    append_curated_topic_tags(scenario.curated_category);

    // Table combat, peng/gang, river reading, and endgame defense tags apply only to real table situations
    if (!scenario.pure_hand_mode) {
        for (const auto& th : rev.analysis.threats) push_tag_unique(th.tag_id);
        if (user_cand->safety == SafetyLevel::WallProtected || best_cand->safety == SafetyLevel::WallProtected) {
            push_tag_unique("wall_safety");
        }
        if (user_cand->safety == SafetyLevel::HighDangerBigHand) {
            push_tag_unique("dangerous_live_tile");
            push_tag_unique("defense_retreat");
        }
        if (scenario.phase == RoundPhase::Late || scenario.visible_pool.wall_remaining <= 16) {
            push_tag_unique("endgame_chajiao");
            if (scenario.visible_pool.wall_remaining <= 8) {
                push_tag_unique("endgame_last_four");
            }
        }
        bool has_quad_in_hand = false;
        for (TileId t = 0; t < kSuitedTileCount; ++t) {
            if (scenario.self_hand.counts[t] == 4) { has_quad_in_hand = true; break; }
        }
        if (has_quad_in_hand || scenario.self_hand.meld_count() >= 1) {
            push_tag_unique("gang_wind_rain");
            push_tag_unique("peng_discipline");
        }
        if (!rev.analysis.threats.empty() && scenario.phase != RoundPhase::Opening) {
            push_tag_unique("river_cut_reading");
        }
        if (rev.analysis.best_efficiency_tile != rev.analysis.best_combined_tile ||
            best_cand->ukeire.shanten == 0 || best_cand->expected_fan >= 1.0) {
            push_tag_unique("exact_counting_ev");
        }
        if (rev.analysis.endgame_bailout) {
            push_tag_unique("defense_retreat");
        }
    }

    rev.kb_citations = kb.query_by_tags(tag_ids, ruleset.id(), mount_mode);

    if (scenario.pure_hand_mode) {
        auto is_non_pure_primary = [](const KbEntry& e) {
            if (e.tags.empty()) return false;
            const std::string_view primary = e.tags.front();
            static constexpr std::string_view kBlocked[] = {
                "peng_discipline", "gang_wind_rain", "river_cut_reading",
                "endgame_chajiao", "endgame_last_four", "defense_retreat",
                "wall_safety", "dangerous_live_tile", "dingque_decision",
                "void_suit_selection", "void_discard_order", "must_discard_void",
                "opponent_early_void", "qingyise_threat", "duiduihu_threat",
                "live_tile_hoarding",
            };
            for (const auto b : kBlocked) {
                if (primary == b) return true;
            }
            return false;
        };
        auto prune = [&](std::vector<KbEntry>& list) {
            list.erase(std::remove_if(list.begin(), list.end(), is_non_pure_primary), list.end());
        };
        prune(rev.kb_citations.primary);
        prune(rev.kb_citations.supplementary);
    }
    return rev;
}

OfflineReview OfflineCoach::review_tenpai(
    const TableScenario& scenario,
    const std::vector<TileId>& user_waits,
    const IRuleset& ruleset,
    const KnowledgeBase& kb,
    KbMountMode mount_mode) {
    OfflineReview rev;
    auto waits = compute_waits(scenario.self_hand, ruleset.tile_space(), scenario.self_void_suit,
                               ruleset.allow_seven_pairs(), ruleset.allow_four_as_two_pairs(),
                               &scenario.visible_pool.extra_visible);

    std::set<TileId> exp_set;
    int total_rem = 0;
    for (const auto& w : waits) {
        rev.expected_waits.push_back(w.tile);
        exp_set.insert(w.tile);
        total_rem += w.remaining;
    }
    std::set<TileId> usr_set(user_waits.begin(), user_waits.end());

    for (TileId t : usr_set) {
        if (exp_set.count(t)) rev.correct_waits.push_back(t);
        else rev.extra_wrong_waits.push_back(t);
    }
    for (TileId t : exp_set) {
        if (!usr_set.count(t)) rev.missed_waits.push_back(t);
    }

    if (rev.missed_waits.empty() && rev.extra_wrong_waits.empty()) {
        rev.grade = VerdictGrade::Optimal;
        rev.verdict_title = "全部听口命中！";
    } else if (rev.extra_wrong_waits.empty() && rev.correct_waits.size() * 2 >= rev.expected_waits.size()) {
        rev.grade = VerdictGrade::EfficiencyFlaw;
        rev.verdict_title = "漏听 " + std::to_string(rev.missed_waits.size()) + " 门";
    } else {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = "听牌判断有误";
    }

    rev.headline_summary = "正确听牌共 " + std::to_string(rev.expected_waits.size()) + " 门 " +
                           std::to_string(total_rem) + " 张：" + tiles_to_compact_zh(rev.expected_waits);
    if (!rev.missed_waits.empty()) {
        rev.headline_summary += "\n漏选：" + tiles_to_compact_zh(rev.missed_waits);
    }
    if (!rev.extra_wrong_waits.empty()) {
        rev.headline_summary += "\n误选：" + tiles_to_compact_zh(rev.extra_wrong_waits);
    }

    rev.matched_tags = classify_wait_pattern_tags(scenario.self_hand, scenario.self_void_suit);
    std::vector<std::string> tag_ids = {"wait_patterns", "multi_wait_shapes"};
    for (const auto& t : rev.matched_tags) tag_ids.push_back(t.tag_id);
    rev.kb_citations = kb.query_by_tags(tag_ids, ruleset.id(), mount_mode);
    return rev;
}

OfflineReview OfflineCoach::review_dingque(
    const TableScenario& scenario,
    Suit user_void_suit,
    const IRuleset& ruleset,
    const KnowledgeBase& kb,
    KbMountMode mount_mode) {
    OfflineReview rev;
    rev.user_void_choice = user_void_suit;
    rev.dingque_report = ruleset.evaluate_dingque(scenario.self_hand);

    if (user_void_suit == rev.dingque_report.recommended_void) {
        rev.grade = VerdictGrade::Optimal;
        rev.verdict_title = "定缺准确 · 缺" + suit_to_zh(user_void_suit);
    } else {
        double best_sc = rev.dingque_report.suit_scores[0].keep_score;
        double user_sc = best_sc + 50.0;
        for (const auto& s : rev.dingque_report.suit_scores) {
            if (s.suit == user_void_suit) user_sc = s.keep_score;
        }
        if (user_sc - best_sc <= 6.5) {
            rev.grade = VerdictGrade::Acceptable;
            rev.verdict_title = "可接受次选 · 缺" + suit_to_zh(user_void_suit);
        } else {
            rev.grade = VerdictGrade::EfficiencyFlaw;
            rev.verdict_title = "建议改缺" + suit_to_zh(rev.dingque_report.recommended_void);
        }
    }

    rev.headline_summary = rev.dingque_report.summary;
    rev.defense_summary = "序盘定缺多张时，遵循「先打缺门中张、后打边张」原则防中盘点炮。";
    rev.kb_citations = kb.query_by_tags(rev.dingque_report.triggered_tags, ruleset.id(), mount_mode);
    return rev;
}

OfflineReview OfflineCoach::review_swap_three(
    const TableScenario& scenario,
    const std::vector<TileId>& user_tiles,
    const IRuleset& ruleset,
    const KnowledgeBase& kb,
    KbMountMode mount_mode) {
    OfflineReview rev;
    rev.swap_three_report = ruleset.evaluate_swap_three(scenario.self_hand);

    if (user_tiles.size() != 3) {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = "请选择 3 张同花色手牌";
        rev.headline_summary = "换三张必须选择恰好 3 张同一花色的手牌换出。";
        rev.kb_citations = kb.query_by_tags(rev.swap_three_report.triggered_tags, ruleset.id(), mount_mode);
        return rev;
    }

    std::array<TileId, 3> sorted_user = {user_tiles[0], user_tiles[1], user_tiles[2]};
    std::sort(sorted_user.begin(), sorted_user.end());
    rev.user_swap_tiles = sorted_user;

    Suit u_suit = tile_suit(sorted_user[0]);
    bool same_suit = (tile_suit(sorted_user[1]) == u_suit && tile_suit(sorted_user[2]) == u_suit);
    if (!same_suit) {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = "不符合同色换三张规则";
        rev.headline_summary = "换出的 3 张牌必须为同一花色（万/筒/条）。";
        rev.kb_citations = kb.query_by_tags(rev.swap_three_report.triggered_tags, ruleset.id(), mount_mode);
        return rev;
    }

    double best_score = rev.swap_three_report.top_options.empty() ? 0.0 : rev.swap_three_report.top_options.front().score;
    const SwapThreeOption* matched_opt = nullptr;
    for (const auto& opt : rev.swap_three_report.top_options) {
        if (opt.tiles == sorted_user) {
            matched_opt = &opt;
            break;
        }
    }

    std::vector<TileId> uv(sorted_user.begin(), sorted_user.end());
    if (sorted_user == rev.swap_three_report.recommended_tiles) {
        rev.grade = VerdictGrade::Optimal;
        rev.verdict_title = "最优换牌 · " + tiles_to_compact_zh(uv);
    } else if (matched_opt && (best_score - matched_opt->score) <= 4.5) {
        rev.grade = VerdictGrade::Acceptable;
        rev.verdict_title = "次优可换 · " + tiles_to_compact_zh(uv);
    } else if (u_suit == rev.swap_three_report.recommended_suit) {
        rev.grade = VerdictGrade::EfficiencyFlaw;
        rev.verdict_title = "花色方向对 · 选张可优化";
    } else {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = "换错花色 · 损伤主力骨架";
    }

    rev.headline_summary = "你选择换出【" + tiles_to_compact_zh(uv) + "】。\n" + rev.swap_three_report.summary;
    if (matched_opt && sorted_user != rev.swap_three_report.recommended_tiles) {
        rev.headline_summary += "\n你所选组合评估：" + matched_opt->reason + "。";
    }
    rev.defense_summary = "换三张时谨记换牌方向：若对手送回多张中张或连张，其大概率定缺该门并在另两门手牌极厚。";
    rev.kb_citations = kb.query_by_tags(rev.swap_three_report.triggered_tags, ruleset.id(), mount_mode);
    return rev;
}

OfflineReview OfflineCoach::review_meld_decision(
    const TableScenario& scenario,
    MeldAction user_action,
    const IRuleset& ruleset,
    const KnowledgeBase& kb,
    KbMountMode mount_mode) {
    OfflineReview rev;
    rev.user_meld_action = user_action;
    rev.meld_report = ruleset.evaluate_meld_decision(scenario);

    const MeldDecisionOption* best_opt = rev.meld_report.options.empty() ? nullptr : &rev.meld_report.options.front();
    const MeldDecisionOption* user_opt = nullptr;
    for (const auto& o : rev.meld_report.options) {
        if (o.action == user_action) {
            user_opt = &o;
            break;
        }
    }

    if (!best_opt || !user_opt) {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = "无效抉择";
        rev.headline_summary = "当前局面不支持所选动作。";
        return rev;
    }

    double gap = best_opt->score - user_opt->score;
    if (user_action == best_opt->action || gap <= 4.0) {
        rev.grade = VerdictGrade::Optimal;
        rev.verdict_title = "最优抉择 · " + meld_action_to_zh(user_action);
    } else if (gap <= 18.0) {
        rev.grade = VerdictGrade::Acceptable;
        rev.verdict_title = "次优可选 · 推荐" + meld_action_to_zh(best_opt->action);
    } else if (gap <= 55.0) {
        rev.grade = VerdictGrade::EfficiencyFlaw;
        rev.verdict_title = "策略瑕疵 · 推荐" + meld_action_to_zh(best_opt->action);
    } else {
        rev.grade = VerdictGrade::MajorMistake;
        rev.verdict_title = "严重失误 · " + user_opt->risk_label;
    }

    rev.headline_summary = "你选择【" + meld_action_to_zh(user_action) + "】：" + user_opt->reason + "。";
    if (user_action != best_opt->action) {
        rev.headline_summary += "\n" + rev.meld_report.summary;
    }
    rev.defense_summary = (ruleset.id() == "sichuan")
        ? "川麻碰杠口诀：乱碰穷三代，七对禁暗杠，尾盘高危慎补杠防抢杠胡与呼叫转移。"
        : "通用碰杠原则：保持听牌速度与门清防守空间，谨防乱碰丢将眼与尾盘补杠被抢杠胡。";
    rev.kb_citations = kb.query_by_tags(rev.meld_report.triggered_tags, ruleset.id(), mount_mode);
    return rev;
}

} // namespace mt
