#include "core/sichuan_ruleset.hpp"

#include "core/general_ruleset.hpp"
#include "core/shanten.hpp"
#include "core/shape_classifier.hpp"
#include "core/sichuan_scoring.hpp"
#include "core/situation.hpp"
#include "core/ukeire.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace mt {

RulesetRegistry::RulesetRegistry() {
    register_ruleset(std::make_shared<SichuanRuleset>());
    register_ruleset(std::make_shared<GeneralRuleset>());
}

RulesetRegistry& RulesetRegistry::instance() {
    static RulesetRegistry reg;
    return reg;
}

void RulesetRegistry::register_ruleset(std::shared_ptr<IRuleset> ruleset) {
    if (!ruleset) return;
    auto key = ruleset->id();
    auto it = by_id_.find(key);
    if (it != by_id_.end()) {
        for (auto& ptr : ordered_) {
            if (ptr->id() == key) ptr = ruleset;
        }
        it->second = std::move(ruleset);
    } else {
        ordered_.push_back(ruleset);
        by_id_[key] = std::move(ruleset);
    }
}

std::shared_ptr<IRuleset> RulesetRegistry::get(const std::string& id) const {
    auto it = by_id_.find(id);
    if (it != by_id_.end()) return it->second;
    return ordered_.empty() ? nullptr : ordered_.front();
}

std::vector<std::shared_ptr<IRuleset>> RulesetRegistry::list_all() const {
    return ordered_;
}

std::vector<RulesetCatalogItem> RulesetRegistry::catalog() const {
    std::vector<RulesetCatalogItem> out;
    out.reserve(ordered_.size() + 3);

    // 1. All concretely registered rulesets first (implemented = true)
    for (const auto& r : ordered_) {
        RulesetCatalogItem item;
        item.id = r->id();
        item.short_name = r->short_name();
        item.display_name = r->display_name();
        item.tag_summary = r->tag_summary();
        item.description = r->description();
        item.implemented = true;
        out.push_back(std::move(item));
    }

    // 2. Planned Chinese Mahjong expansion slots (auto-skipped once a concrete ruleset with the same id registers)
    static const std::vector<RulesetCatalogItem> kPlannedSlots = {
        {
            "guobiao",
            "国标麻将",
            "中国国标麻将（MCR）",
            "136张含字牌 · 8番起胡 · 81种番型组合",
            "国际竞技标准规则，注重门清吃碰凑番、番种路线规划与高番和牌效率。",
            false
        },
        {
            "guangdong",
            "广东麻将",
            "广东推倒胡 / 鸡平胡",
            "136张含字牌 · 推倒胡节奏 · 买马与杠牌",
            "快节奏华南主流玩法，强化平胡速听、混一色/清一色转章与碰杠抢听时机。",
            false
        }
    };

    for (const auto& slot : kPlannedSlots) {
        if (by_id_.find(slot.id) == by_id_.end()) {
            out.push_back(slot);
        }
    }
    return out;
}

namespace {

double compute_single_suit_keep_value(const Hand& hand, Suit suit, SuitDingqueScore& sc) {
    sc.suit = suit;
    sc.tile_count = hand.count_suit(suit);
    int base = static_cast<int>(suit) * 9;

    std::array<uint8_t, 9> a{};
    for (int r = 0; r < 9; ++r) a[r] = hand.counts[base + r];

    // Count complete melds greedily
    std::array<uint8_t, 9> b = a;
    for (int i = 0; i < 9; ++i) {
        while (b[i] >= 3) {
            b[i] -= 3;
            sc.complete_melds++;
        }
        while (i <= 6 && b[i] >= 1 && b[i + 1] >= 1 && b[i + 2] >= 1) {
            b[i]--;
            b[i + 1]--;
            b[i + 2]--;
            sc.complete_melds++;
        }
    }
    for (int i = 0; i < 9; ++i) {
        if (b[i] >= 2) {
            b[i] -= 2;
            sc.pair_count++;
        }
    }
    for (int i = 1; i < 7; ++i) {
        while (b[i] >= 1 && b[i + 1] >= 1) {
            b[i]--;
            b[i + 1]--;
            sc.ryanmen_count++;
        }
    }
    int kan_pen = 0;
    for (int i = 0; i < 8; ++i) {
        if (b[i] >= 1 && b[i + 1] >= 1) {
            b[i]--;
            b[i + 1]--;
            kan_pen++;
        }
    }
    for (int i = 0; i < 7; ++i) {
        if (b[i] >= 1 && b[i + 2] >= 1) {
            b[i]--;
            b[i + 2]--;
            kan_pen++;
        }
    }
    for (int i = 0; i < 9; ++i) {
        if (b[i] >= 1 && (i == 0 || i == 8)) sc.edge_isolated_count += b[i];
    }

    // Weighted keep score: tile count dominates strongly, refined by melds/ryanmen/pairs/edge penalty
    double score = sc.tile_count * 10.0 + sc.complete_melds * 14.0 + sc.ryanmen_count * 7.5 +
                   sc.pair_count * 5.5 + kan_pen * 3.0 - sc.edge_isolated_count * 2.5;
    if (sc.tile_count >= 8) score += 16.0; // Qingyise potential
    sc.keep_score = score;

    std::string r = std::to_string(sc.tile_count) + "张";
    if (sc.complete_melds > 0) r += " · " + std::to_string(sc.complete_melds) + "副成牌";
    if (sc.ryanmen_count > 0) r += " · " + std::to_string(sc.ryanmen_count) + "双面搭";
    if (sc.pair_count > 0) r += " · " + std::to_string(sc.pair_count) + "对子";
    if (sc.edge_isolated_count > 0) r += " · " + std::to_string(sc.edge_isolated_count) + "孤边张";
    sc.reason = r;
    return score;
}

} // namespace

DingqueReport SichuanRuleset::evaluate_dingque(const Hand& hand) const {
    DingqueReport rep;
    rep.triggered_tags.push_back("dingque_decision");
    rep.triggered_tags.push_back("void_suit_choice");

    int total_pairs = 0;
    for (TileId t = 0; t < kSuitedTileCount; ++t) total_pairs += hand.counts[t] / 2;

    for (int s = 0; s < 3; ++s) {
        SuitDingqueScore sc;
        compute_single_suit_keep_value(hand, static_cast<Suit>(s), sc);
        // If 4+ total pairs, extra weight on keeping suits with pairs
        if (total_pairs >= 4 && sc.pair_count > 0) {
            sc.keep_score += sc.pair_count * 6.0;
        }
        rep.suit_scores.push_back(sc);
    }

    std::sort(rep.suit_scores.begin(), rep.suit_scores.end(),
              [](const SuitDingqueScore& a, const SuitDingqueScore& b) {
                  return a.keep_score < b.keep_score;
              });

    rep.recommended_void = rep.suit_scores.front().suit;
    const auto& best = rep.suit_scores[0];
    const auto& second = rep.suit_scores[1];
    rep.summary = "推荐定缺【" + suit_to_zh(best.suit) + "】（" + best.reason +
                  "），相较次选【" + suit_to_zh(second.suit) + "】（" + second.reason +
                  "）结构最弱、清缺代价最小。";
    return rep;
}

AnalysisReport SichuanRuleset::analyze_discards(const TableScenario& input_scenario) const {
    TableScenario scenario = input_scenario;
    auto space = tile_space();
    scenario.rebuild_visible_pool(space);
    analyze_opponents(scenario);

    AnalysisReport report;
    report.threats = scenario.all_threats;
    report.wall_remaining = scenario.visible_pool.wall_remaining;
    report.self_gang_count = count_self_kongs(scenario.self_hand);
    report.is_chajiao_window = (report.wall_remaining <= 16);
    report.is_last_four = (report.wall_remaining <= 4);

    auto base_sh = compute_shanten(scenario.self_hand, space, scenario.self_void_suit,
                                   allow_seven_pairs(), allow_four_as_two_pairs());
    report.base_shanten = base_sh.overall;
    report.must_clear_void = (scenario.self_void_suit != Suit::None &&
                              scenario.self_hand.has_suit(scenario.self_void_suit));

    // Determine defense weight & opponent expected payout based on round phase, wall, and active threats
    int max_threat_sev = 0;
    int tenpai_threat_count = 0;
    bool has_big_hand_threat = false;
    for (const auto& th : scenario.all_threats) {
        max_threat_sev = std::max(max_threat_sev, th.severity);
        if (th.tag_id == "qingyise_threat" || th.tag_id == "duiduihu_threat") has_big_hand_threat = true;
    }
    for (const auto& opp : scenario.opponents) {
        if (!opp.already_won && opp.suspected_tenpai) ++tenpai_threat_count;
    }

    double defense_weight = 0.08;
    if (scenario.pure_hand_mode) {
        defense_weight = 0.0;
    } else if (report.is_last_four) {
        defense_weight = 0.90;
    } else if (scenario.phase == RoundPhase::Late || report.is_chajiao_window) {
        defense_weight = (max_threat_sev >= 3 || tenpai_threat_count >= 1) ? 0.68 : 0.44;
    } else if (scenario.phase == RoundPhase::Middle) {
        defense_weight = (max_threat_sev >= 3) ? 0.36 : ((max_threat_sev == 2 || tenpai_threat_count >= 1) ? 0.24 : 0.14);
    }

    // Evaluate each distinct tile in hand (ukeire + exact/structural fan value + safety)
    Hand work = scenario.self_hand;
    int min_shanten_seen = 99;
    for (TileId t = 0; t < kSuitedTileCount; ++t) {
        if (work.counts[t] == 0) continue;

        work.counts[t]--;
        DiscardCandidate cand;
        cand.tile = t;
        cand.violates_void_rule = report.must_clear_void && (tile_suit(t) != scenario.self_void_suit);
        cand.ukeire = compute_ukeire(work, space, scenario.self_void_suit,
                                     allow_seven_pairs(), allow_four_as_two_pairs(),
                                     &scenario.visible_pool.extra_visible, true);

        auto vp = evaluate_sichuan_value_profile(work, scenario.self_void_suit, cand.ukeire, space);
        cand.expected_fan = vp.expected_fan;
        cand.expected_multiplier = vp.expected_multiplier;
        cand.root_count = vp.roots;
        cand.value_label = std::move(vp.label);
        cand.value_detail = std::move(vp.detail);

        work.counts[t]++;

        min_shanten_seen = std::min(min_shanten_seen, cand.ukeire.shanten);
        evaluate_discard_safety(scenario, t, cand);
        report.candidates.push_back(std::move(cand));
    }

    // Endgame bailout detection: hopeless 2+ shanten in final 12 tiles against active threat -> fold cleanly
    report.endgame_bailout = (!scenario.pure_hand_mode && !report.must_clear_void && report.wall_remaining <= 12 &&
                              min_shanten_seen >= 2 && (max_threat_sev >= 2 || tenpai_threat_count >= 1));

    double opp_expected_mult = has_big_hand_threat ? 4.5 : ((max_threat_sev >= 3 || tenpai_threat_count >= 1) ? 2.4 : 1.5);
    if (report.is_last_four && tenpai_threat_count >= 2) opp_expected_mult *= 1.45; // Multi-ron risk

    for (auto& c : report.candidates) {
        c.regresses_shanten = (c.ukeire.shanten > min_shanten_seen);

        // 1. Pure Efficiency score: shanten is king (step 350 > max possible 1-shanten ukeire bonus ~280)
        double eff = (8 - c.ukeire.shanten) * 350.0 + c.ukeire.remaining_count * 2.4 +
                     c.ukeire.ukeire_kinds * 1.5 + c.ukeire.good_shape_kinds * 4.2 +
                     c.ukeire.good_triple_plus_kinds * 2.5;

        if (c.violates_void_rule) {
            eff -= 520.0; // Must clear void suit first in Sichuan Mahjong (also prevents 花猪)
        } else if (report.must_clear_void && tile_suit(c.tile) == scenario.self_void_suit) {
            // Among multiple void tiles, prefer cutting middle void tiles first in opening/mid
            int r = tile_rank(c.tile);
            int dist_from_5 = std::abs(r - 5);
            eff += (4 - dist_from_5) * 1.8;
        }

        // Single-wait tanki priority from 麻将选叫.md when already tenpai with 1 wait kind
        if (!scenario.pure_hand_mode && c.ukeire.shanten == 0 && c.ukeire.ukeire_kinds == 1 && !c.ukeire.tiles.empty()) {
            TileId wait_t = c.ukeire.tiles[0].tile;
            bool wait_edge = (tile_rank(wait_t) == 1 || tile_rank(wait_t) == 9 ||
                              tile_rank(wait_t) == 2 || tile_rank(wait_t) == 8);
            bool wait_seen = scenario.visible_pool.is_river_seen(wait_t);
            if (scenario.phase == RoundPhase::Middle) {
                if (scenario.self_has_void_advantage) {
                    if (wait_edge && !wait_seen) eff += 6.0;
                    else if (wait_edge && wait_seen) eff += 4.0;
                } else {
                    if (wait_edge && wait_seen) eff += 6.0;
                    else if (wait_edge && !wait_seen) eff += 4.0;
                }
            }
        }

        c.efficiency_score = eff;

        // 2. Sichuan Fan / Value EV Bonus (0.0 for plain 0-fan Pinghu so classic shape drills stay pure)
        double sh_prox = (c.ukeire.shanten <= 0) ? 1.0
                       : (c.ukeire.shanten == 1 ? 0.85 : (c.ukeire.shanten == 2 ? 0.65 : 0.40));
        double value_bonus = std::min(68.0, c.expected_fan * 18.0 * sh_prox);
        if (report.is_chajiao_window && c.ukeire.shanten >= 1) {
            value_bonus *= 0.35; // Don't chase unready big-hand fantasies in Chajiao endgame
        }

        // 3. Endgame Chajiao & Kong Tax-Refund (查大叫 / 退税) protection weight
        double chajiao_bonus = 0.0;
        if (report.is_chajiao_window && !c.violates_void_rule) {
            bool urgent_end = (report.wall_remaining <= 12);
            if (c.ukeire.shanten <= 0) {
                if (c.ukeire.remaining_count > 0) {
                    chajiao_bonus = (urgent_end ? 52.0 : 34.0) +
                                    report.self_gang_count * (urgent_end ? 46.0 : 32.0);
                } else {
                    // Dead wait (空听/死叫) still protects against Chajiao/tax refund in Sichuan, though inferior to live wait
                    chajiao_bonus = (urgent_end ? 18.0 : 10.0) + report.self_gang_count * 22.0;
                }
            }
        }

        // 4. Situational Defense & Last-4 Multi-Ron Avoidance
        double eff_term = report.endgame_bailout ? (eff * 0.14) : eff;
        double def_weight = report.endgame_bailout ? 1.05 : defense_weight;
        double def_adjust = scenario.pure_hand_mode ? 0.0 : (c.safety_score * def_weight);

        if (!scenario.pure_hand_mode && c.safety == SafetyLevel::HighDangerBigHand && scenario.phase != RoundPhase::Opening) {
            if (report.is_last_four) {
                // In final 4 draws (mandatory win), firing a live middle on 0-fan Pinghu with no Kongs is catastrophic
                double last4_pen = (report.self_gang_count == 0 && c.expected_fan < 1.0) ? 380.0 : 185.0;
                def_adjust -= last4_pen;
            } else if (report.endgame_bailout) {
                def_adjust -= 110.0;
            } else if (scenario.phase == RoundPhase::Late || report.is_chajiao_window) {
                // Compare own expected fan against big-hand deal-in risk
                double late_pen = (c.expected_fan >= 2.0) ? 48.0 : 68.0;
                def_adjust -= late_pen;
            } else {
                def_adjust -= 24.0;
            }
        } else if (!scenario.pure_hand_mode && c.safety == SafetyLevel::LiveMiddle && report.endgame_bailout) {
            def_adjust -= 36.0;
        }

        if (c.violates_void_rule && report.is_chajiao_window) {
            eff_term -= 140.0; // Catastrophic 花猪 penalty in endgame
        }

        c.combined_score = eff_term + value_bonus + chajiao_bonus + def_adjust;

        // 5. Transparent Net Expected Value (base-point EV proxy for coach readout & AI Ground Truth)
        double draws_left = std::max(1.0, static_cast<double>(report.wall_remaining) / 4.0);
        double p_win = 0.0;
        if (!c.violates_void_rule) {
            if (c.ukeire.shanten <= 0) {
                p_win = std::clamp(1.0 - std::pow(1.0 - std::min(0.60, c.ukeire.remaining_count / 34.0), draws_left),
                                   0.0, 0.85);
            } else if (c.ukeire.shanten == 1) {
                p_win = std::clamp((c.ukeire.remaining_count / 78.0) * std::min(1.0, draws_left / 3.2), 0.0, 0.55);
            } else if (c.ukeire.shanten == 2) {
                p_win = std::clamp((c.ukeire.remaining_count / 170.0) * std::min(1.0, draws_left / 4.5), 0.0, 0.25);
            }
        }

        double p_deal = 0.0;
        switch (c.safety) {
            case SafetyLevel::Genbutsu:          p_deal = 0.00; break;
            case SafetyLevel::WallProtected:     p_deal = 0.03; break;
            case SafetyLevel::SeenSafe:          p_deal = 0.06; break;
            case SafetyLevel::SujiOrEdgeSafe:    p_deal = 0.11; break;
            case SafetyLevel::LiveEdge:          p_deal = (scenario.phase == RoundPhase::Opening) ? 0.05 : 0.17; break;
            case SafetyLevel::LiveMiddle:        p_deal = (scenario.phase == RoundPhase::Opening) ? 0.08 : 0.28; break;
            case SafetyLevel::HighDangerBigHand: p_deal = report.is_last_four ? 0.58 : 0.44; break;
        }
        if (scenario.phase == RoundPhase::Late && c.safety >= SafetyLevel::LiveEdge) {
            p_deal = std::min(0.70, p_deal * 1.25);
        }

        double chajiao_ev = 0.0;
        if (report.is_chajiao_window) {
            double draw_prob = std::clamp(1.0 - static_cast<double>(report.wall_remaining) / 22.0, 0.20, 0.90);
            if (c.violates_void_rule) {
                chajiao_ev = -12.0 * draw_prob; // 花猪
            } else if (c.ukeire.shanten <= 0) {
                chajiao_ev = (1.6 + 1.8 * report.self_gang_count) * draw_prob;
            } else {
                chajiao_ev = -(2.4 + 2.5 * report.self_gang_count) * draw_prob;
            }
        }
        c.ev_score = p_win * c.expected_multiplier - p_deal * opp_expected_mult + chajiao_ev;
    }

    // Assign efficiency_rank
    std::vector<size_t> eff_idx(report.candidates.size());
    for (size_t i = 0; i < eff_idx.size(); ++i) eff_idx[i] = i;
    std::sort(eff_idx.begin(), eff_idx.end(), [&](size_t a, size_t b) {
        return report.candidates[a].efficiency_score > report.candidates[b].efficiency_score;
    });
    for (size_t rank = 0; rank < eff_idx.size(); ++rank) {
        report.candidates[eff_idx[rank]].efficiency_rank = static_cast<int>(rank) + 1;
    }
    if (!eff_idx.empty()) {
        report.best_efficiency_tile = report.candidates[eff_idx[0]].tile;
    }

    // Sort candidates by combined_score descending
    std::sort(report.candidates.begin(), report.candidates.end(),
              [](const DiscardCandidate& a, const DiscardCandidate& b) {
                  if (std::abs(a.combined_score - b.combined_score) > 1e-6) {
                      return a.combined_score > b.combined_score;
                  }
                  return a.efficiency_score > b.efficiency_score;
              });
    for (size_t rank = 0; rank < report.candidates.size(); ++rank) {
        report.candidates[rank].combined_rank = static_cast<int>(rank) + 1;
    }
    if (!report.candidates.empty()) {
        report.best_combined_tile = report.candidates.front().tile;
        const auto& top = report.candidates.front();
        report.hand_tags = classify_discard_tags(
            scenario.self_hand, top.tile, top.tile, scenario.self_void_suit,
            top.ukeire.shanten, top.ukeire.ukeire_kinds, top.ukeire.remaining_count);
    }

    // Phase guidance summary
    if (report.must_clear_void) {
        report.phase_guidance = report.is_chajiao_window
            ? ("【花猪红线】牌山仅剩 " + std::to_string(report.wall_remaining) + " 张且手握缺门（" +
               suit_to_zh(scenario.self_void_suit) + "），流局留缺将遭花猪重罚，必须立刻清缺！")
            : ("当前仍有定缺花色（" + suit_to_zh(scenario.self_void_suit) +
               "），川麻规则必须先清缺；多张缺门优先先打中张。");
    } else if (report.is_last_four) {
        report.phase_guidance = "【海底最后 " + std::to_string(report.wall_remaining) +
            " 张】进入川麻海底必胡阶段，严禁向未缺门疑听家首次切中张生张防一炮多响；" +
            (report.self_gang_count > 0 ? "当前已有杠钱，优先切安全张保叫锁分。" : "无杠钱小平胡宁可拆听弃和避大炮。");
    } else if (report.endgame_bailout) {
        report.phase_guidance = "【残局弃和】牌山仅剩 " + std::to_string(report.wall_remaining) +
            " 张且自身仍在 2 向听以上，强攻难下叫，优先全切现物熟张与壁牌躲避大番点炮。";
    } else if (report.is_chajiao_window) {
        report.phase_guidance = "【残局查大叫窗口（余 " + std::to_string(report.wall_remaining) + " 张）】" +
            (report.self_gang_count > 0
                ? ("我方已有 " + std::to_string(report.self_gang_count) +
                   " 杠，流局无叫须查大叫并退税，优先切安全牌稳稳保听！")
                : "保叫大于贪大番，听牌时尽量切安全牌保听，避免高危生张点炮。");
    } else if (max_threat_sev >= 3 && scenario.phase != RoundPhase::Opening) {
        report.phase_guidance = "当前处于" + phase_to_zh(scenario.phase) +
            "且存在高危盯防/疑听信号，出牌需综合权衡打点期望与安全度，严控对手需求花色生张。";
    } else if (scenario.phase == RoundPhase::Opening) {
        report.phase_guidance = "当前处于序盘（第 " + std::to_string(scenario.turn) +
            " 巡），以最大化牌效、构建好形一向听并兼顾清一色/带根高番路线为首要目标。";
    } else {
        report.phase_guidance = "当前处于" + phase_to_zh(scenario.phase) + "（第 " + std::to_string(scenario.turn) +
                                " 巡），综合权衡向听进张、预期番数打点（EV）与牌河生熟张。";
    }

    return report;
}

SwapThreeReport SichuanRuleset::evaluate_swap_three(const Hand& hand) const {
    SwapThreeReport rep;
    rep.triggered_tags = {"swap_three_strategy", "dingque_decision", "swap_three_intel"};

    SuitDingqueScore base_suits[3];
    for (int s = 0; s < 3; ++s) {
        compute_single_suit_keep_value(hand, static_cast<Suit>(s), base_suits[s]);
    }
    int total_pairs_before = 0;
    for (TileId t = 0; t < kSuitedTileCount; ++t) total_pairs_before += hand.counts[t] / 2;

    std::vector<SwapThreeOption> all_opts;

    for (int s = 0; s < 3; ++s) {
        Suit suit = static_cast<Suit>(s);
        if (base_suits[s].tile_count < 3) continue;
        int base = s * 9;

        for (int r0 = 0; r0 < 9; ++r0) {
            if (hand.counts[base + r0] == 0) continue;
            for (int r1 = r0; r1 < 9; ++r1) {
                int need1 = 1 + (r1 == r0 ? 1 : 0);
                if (hand.counts[base + r1] < need1) continue;
                for (int r2 = r1; r2 < 9; ++r2) {
                    int need2 = 1 + (r2 == r0 ? 1 : 0) + (r2 == r1 ? 1 : 0);
                    if (hand.counts[base + r2] < need2) continue;

                    TileId t0 = static_cast<TileId>(base + r0);
                    TileId t1 = static_cast<TileId>(base + r1);
                    TileId t2 = static_cast<TileId>(base + r2);

                    Hand rem = hand;
                    rem.counts[t0]--;
                    rem.counts[t1]--;
                    rem.counts[t2]--;

                    SuitDingqueScore rem_suits[3];
                    std::array<double, 3> rem_vals{};
                    for (int k = 0; k < 3; ++k) {
                        rem_vals[k] = compute_single_suit_keep_value(rem, static_cast<Suit>(k), rem_suits[k]);
                    }
                    std::sort(rem_vals.begin(), rem_vals.end(), std::greater<double>());

                    // Sichuan Mahjong keeps 2 strongest suits -> maximize remaining 2-suit skeleton
                    double score = rem_vals[0] + rem_vals[1] + 0.12 * rem_vals[2];

                    bool clears_suit = (rem_suits[s].tile_count == 0);
                    int melds_lost = std::max(0, base_suits[s].complete_melds - rem_suits[s].complete_melds);
                    int pairs_lost = std::max(0, base_suits[s].pair_count - rem_suits[s].pair_count);
                    bool sends_mid_seq = (r0 + 1 == r1 && r1 + 1 == r2 && r0 >= 1 && r2 <= 7);
                    bool sends_core_seq = (r0 + 1 == r1 && r1 + 1 == r2 && r0 >= 2 && r2 <= 6);
                    bool sends_triple = (r0 == r1 && r1 == r2);

                    if (clears_suit) score += 14.0;
                    else if (rem_suits[s].tile_count == 1) score += 5.0;

                    if (melds_lost > 0) score -= 18.0 * melds_lost;
                    if (sends_core_seq) score -= 22.0;
                    else if (sends_mid_seq) score -= 12.0;
                    if (sends_triple) score -= 22.0;

                    // Prefer swapping away edge/terminal tiles (1/9) over valuable middle tiles (4/5/6)
                    for (int r : {r0 + 1, r1 + 1, r2 + 1}) {
                        if (r == 1 || r == 9) score += 2.4;
                        else if (r == 2 || r == 8) score += 0.8;
                        else if (r >= 4 && r <= 6) score -= 3.0;
                        else score -= 1.2;
                    }

                    if (base_suits[s].tile_count >= 8) score -= 24.0; // Protect Qingyise dominant suit
                    if (pairs_lost > 0) score -= (total_pairs_before >= 4 ? 14.0 : 6.0) * pairs_lost;

                    SwapThreeOption opt;
                    opt.suit = suit;
                    opt.tiles = {t0, t1, t2};
                    opt.score = score;
                    opt.clears_suit = clears_suit;
                    opt.breaks_complete_meld = (melds_lost > 0);
                    opt.sends_middle_sequence = sends_mid_seq;

                    std::vector<std::string> notes;
                    if (clears_suit) notes.push_back("清空" + suit_to_zh(suit) + "抢天缺");
                    else if (rem_suits[s].tile_count == 1) notes.push_back(suit_to_zh(suit) + "仅留1张易清缺");
                    if (melds_lost > 0) notes.push_back("拆损成型面子");
                    if (sends_core_seq) notes.push_back("白送对手中张连顺");
                    else if (sends_mid_seq) notes.push_back("送出连张顺子");
                    if (base_suits[s].tile_count >= 8) notes.push_back("破坏强单色清一色主架");
                    if (pairs_lost > 0 && total_pairs_before >= 4) notes.push_back("拆损七对/对对胡对子");
                    if (notes.empty()) notes.push_back("留整舍零 · 保护两门主力骨架");

                    for (size_t i = 0; i < notes.size(); ++i) {
                        if (i > 0) opt.reason += " · ";
                        opt.reason += notes[i];
                    }
                    all_opts.push_back(std::move(opt));
                }
            }
        }
    }

    std::sort(all_opts.begin(), all_opts.end(), [](const SwapThreeOption& a, const SwapThreeOption& b) {
        if (std::abs(a.score - b.score) > 1e-6) return a.score > b.score;
        return a.tiles < b.tiles;
    });

    if (all_opts.size() > 8) all_opts.resize(8);
    rep.top_options = std::move(all_opts);

    if (!rep.top_options.empty()) {
        const auto& best = rep.top_options.front();
        rep.recommended_tiles = best.tiles;
        rep.recommended_suit = best.suit;
        std::vector<TileId> tv(best.tiles.begin(), best.tiles.end());
        rep.summary = "推荐换出【" + tiles_to_compact_zh(tv) + "】：" + best.reason + "。";
    }
    return rep;
}

MeldDecisionReport SichuanRuleset::evaluate_meld_decision(const TableScenario& input_scenario) const {
    TableScenario scenario = input_scenario;
    auto space = tile_space();
    scenario.rebuild_visible_pool(space);
    analyze_opponents(scenario);

    MeldDecisionReport rep;
    rep.triggered_tags = {"peng_discipline", "gang_wind_rain"};

    const auto& opp_info = scenario.meld_opportunity;
    TileId target = opp_info.target_tile;
    if (!is_valid_tile(target) || opp_info.legal_actions.empty()) return rep;

    auto state_eff = [](const UkeireSummary& u) -> double {
        return (8 - u.shanten) * 350.0 + u.remaining_count * 2.5 +
               u.ukeire_kinds * 1.4 + u.good_shape_kinds * 3.5;
    };

    int max_threat_sev = 0;
    for (const auto& th : scenario.all_threats) {
        max_threat_sev = std::max(max_threat_sev, th.severity);
    }

    DiscardCandidate target_safety;
    evaluate_discard_safety(scenario, target, target_safety);

    auto base_blocks = analyze_hand_blocks(scenario.self_hand, scenario.self_void_suit);
    auto base_sh_raw = compute_shanten(scenario.self_hand, space, scenario.self_void_suit,
                                       allow_seven_pairs(), allow_four_as_two_pairs());

    // Dominant suit count (for Qingyise awareness)
    int target_suit_total = scenario.self_hand.count_suit(tile_suit(target));
    for (const auto& m : scenario.self_hand.melds) {
        if (tile_suit(m.base_tile) == tile_suit(target)) target_suit_total += 3;
    }

    // Baseline Pass evaluation
    int pass_sh = base_sh_raw.overall;
    int pass_ukeire_cnt = 0;
    double pass_eff = 0.0;
    TileId pass_best_discard = kInvalidTile;
    bool is_qidui_route = (allow_seven_pairs() && scenario.self_hand.meld_count() == 0 &&
                           (base_sh_raw.seven_pairs <= base_sh_raw.standard || base_blocks.pairs >= 5));

    if (opp_info.from_seat == 0) {
        // Self-drawn 4th copy (14-tile equivalent hand): Pass = pick best discard
        auto disc_rep = analyze_discards(scenario);
        if (!disc_rep.candidates.empty()) {
            const auto& top = disc_rep.candidates.front();
            pass_sh = top.ukeire.shanten;
            pass_ukeire_cnt = top.ukeire.remaining_count;
            pass_eff = state_eff(top.ukeire);
            pass_best_discard = top.tile;
        }
    } else {
        // Opponent discard (13-tile equivalent hand): Pass = keep concealed hand
        auto uk = compute_ukeire(scenario.self_hand, space, scenario.self_void_suit,
                                 allow_seven_pairs(), allow_four_as_two_pairs(),
                                 &scenario.visible_pool.extra_visible, true);
        pass_sh = uk.shanten;
        pass_ukeire_cnt = uk.remaining_count;
        pass_eff = state_eff(uk);
    }

    bool is_late_or_chajiao = (scenario.phase == RoundPhase::Late || scenario.visible_pool.wall_remaining <= 16);
    int self_kongs = count_self_kongs(scenario.self_hand);
    if (is_late_or_chajiao) rep.triggered_tags.push_back("endgame_chajiao");
    if (is_qidui_route) rep.triggered_tags.push_back("qidui_pivot");
    if (max_threat_sev >= 3) rep.triggered_tags.push_back("dangerous_live_tile");

    for (MeldAction act : opp_info.legal_actions) {
        MeldDecisionOption opt;
        opt.action = act;

        if (act == MeldAction::Pass) {
            opt.shanten_after = pass_sh;
            opt.best_ukeire_count = pass_ukeire_cnt;
            opt.followup_discard = pass_best_discard;
            opt.score = pass_eff + 12.0; // Concealed defense & improvement flexibility
            opt.risk_label = "门清稳健";
            if (is_qidui_route && opp_info.from_seat == 0 && scenario.self_hand.counts[target] == 4) {
                opt.score += 28.0;
                opt.risk_label = "保龙七对";
                opt.reason = "保留4张在手直接算2对带根（龙七对路线），保持门清高番弹性";
            } else if (opp_info.from_seat == 0) {
                opt.reason = "不开杠保留手牌结构，推荐改切 " + tile_to_zh(pass_best_discard) +
                             "（" + (pass_sh <= 0 ? "听牌" : (std::to_string(pass_sh) + "向听")) +
                             " · 余" + std::to_string(pass_ukeire_cnt) + "张）";
            } else {
                opt.reason = "保持门清完整手牌与防守余地（" +
                             (pass_sh <= 0 ? "听牌" : (std::to_string(pass_sh) + "向听")) +
                             " · 有效进张 " + std::to_string(pass_ukeire_cnt) + " 张）";
            }
        } else if (act == MeldAction::Peng) {
            Hand after = scenario.self_hand;
            if (after.counts[target] >= 2) {
                after.counts[target] -= 2;
                after.melds.push_back({MeldType::Peng, target, opp_info.from_seat});

                bool must_void = (scenario.self_void_suit != Suit::None && after.has_suit(scenario.self_void_suit));
                double best_p_eff = -1e9;
                int best_p_sh = 99;
                int best_p_cnt = 0;
                TileId best_d = kInvalidTile;

                for (TileId d = 0; d < kSuitedTileCount; ++d) {
                    if (after.counts[d] == 0) continue;
                    if (must_void && tile_suit(d) != scenario.self_void_suit) continue;
                    after.counts[d]--;
                    auto uk = compute_ukeire(after, space, scenario.self_void_suit,
                                             false, false, &scenario.visible_pool.extra_visible, true);
                    after.counts[d]++;
                    double e = state_eff(uk);
                    if (e > best_p_eff) {
                        best_p_eff = e;
                        best_p_sh = uk.shanten;
                        best_p_cnt = uk.remaining_count;
                        best_d = d;
                    }
                }

                opt.shanten_after = best_p_sh;
                opt.best_ukeire_count = best_p_cnt;
                opt.followup_discard = best_d;
                opt.score = best_p_eff;

                std::vector<std::string> reasons;
                opt.risk_label = "常规提速";

                if (best_p_sh == 0) {
                    opt.score += 24.0 + (is_late_or_chajiao ? self_kongs * 22.0 : 0.0);
                    opt.risk_label = (is_late_or_chajiao && self_kongs > 0) ? "保叫防退税" : "碰后听牌";
                    reasons.push_back("碰后切 " + tile_to_zh(best_d) + " 直接听牌抢占先机");
                } else if (is_late_or_chajiao && best_p_sh < pass_sh) {
                    opt.score += 26.0 + self_kongs * 16.0;
                    opt.risk_label = "尾盘保叫";
                    reasons.push_back("尾盘提速逼近听牌，降低无叫查大叫/退税风险");
                }

                if (base_blocks.pairs >= 4 && !is_qidui_route) {
                    opt.score += 18.0;
                    reasons.push_back("符合「四对碰牌」走对对胡/速胡节奏");
                }
                if (target_suit_total >= 9) {
                    opt.score += 20.0;
                    reasons.push_back("助力清一色收口加速");
                }

                // Check "乱碰穷三代" traps
                Hand post_best = after;
                if (is_valid_tile(best_d)) post_best.remove(best_d);
                auto post_blocks = analyze_hand_blocks(post_best, scenario.self_void_suit);

                if (base_blocks.pairs == 1 && post_blocks.pairs == 0 && best_p_sh >= pass_sh) {
                    opt.score -= 34.0;
                    opt.risk_label = "丢唯一将眼";
                    reasons.push_back("碰掉唯一将眼且未降向听，易变无将散牌");
                }
                if ((base_blocks.has_dadu || base_blocks.has_biandu) &&
                    best_p_sh >= pass_sh && best_p_cnt + 3 < pass_ukeire_cnt) {
                    opt.score -= 30.0;
                    opt.risk_label = "拆毁好形";
                    reasons.push_back("拆坏边肚/大肚复合好形，碰后进张反降");
                }
                if (scenario.self_hand.meld_count() >= 2 && best_p_sh >= 1 && !is_late_or_chajiao) {
                    opt.score -= 18.0;
                    opt.risk_label = "手牌过短";
                    reasons.push_back("多次副露后手牌过短，中尾盘丧失防守回旋牌");
                }
                if (is_qidui_route && best_p_sh > pass_sh) {
                    opt.score -= 65.0;
                    opt.risk_label = "破坏七对";
                    reasons.push_back("碰牌直接破坏七对高番路线");
                }
                if (reasons.empty()) {
                    reasons.push_back("碰后切 " + tile_to_zh(best_d) + "，" +
                                      (best_p_sh <= 0 ? "听牌" : (std::to_string(best_p_sh) + "向听")) +
                                      " · 进张 " + std::to_string(best_p_cnt) + " 张");
                }
                for (size_t i = 0; i < reasons.size(); ++i) {
                    if (i > 0) opt.reason += "；";
                    opt.reason += reasons[i];
                }
            }
        } else if (act == MeldAction::ConcealedGang) {
            Hand after = scenario.self_hand;
            if (after.counts[target] == 4) {
                after.counts[target] = 0;
                after.melds.push_back({MeldType::AnGang, target, 0});
                auto uk = compute_ukeire(after, space, scenario.self_void_suit,
                                         false, false, &scenario.visible_pool.extra_visible, true);
                opt.shanten_after = uk.shanten;
                opt.best_ukeire_count = uk.remaining_count;
                opt.score = state_eff(uk);

                if (is_qidui_route) {
                    opt.score -= 130.0;
                    opt.risk_label = "严禁破龙七对";
                    opt.reason = "七对/龙七对路线严禁暗杠！4张在手算2对带根，暗杠直接毁掉七对牌型";
                } else {
                    if (uk.shanten > pass_sh) {
                        opt.score -= 42.0;
                        opt.risk_label = "拆顺退向听";
                        opt.reason = "暗杠会拆损邻近顺子导致退向听，得不偿失";
                    } else if (is_late_or_chajiao && uk.shanten >= 2) {
                        opt.score += 4.0;
                        opt.risk_label = "退税风险";
                        opt.reason = "尾盘距离听牌仍远，暗杠下雨流局无叫须退税";
                    } else {
                        opt.score += is_late_or_chajiao ? 30.0 : 42.0;
                        opt.risk_label = "安全下雨";
                        opt.reason = "暗杠隐蔽无抢杠风险，立收所有未胡家下雨收益且不退向听";
                    }
                }
            }
        } else if (act == MeldAction::ExposedGang) {
            Hand after = scenario.self_hand;
            if (after.counts[target] >= 3) {
                after.counts[target] -= 3;
                after.melds.push_back({MeldType::MingGang, target, opp_info.from_seat});
                auto uk = compute_ukeire(after, space, scenario.self_void_suit,
                                         false, false, &scenario.visible_pool.extra_visible, true);
                opt.shanten_after = uk.shanten;
                opt.best_ukeire_count = uk.remaining_count;
                opt.score = state_eff(uk);

                if (is_late_or_chajiao && uk.shanten >= 2) {
                    opt.score -= 22.0;
                    opt.risk_label = "退税/露牌";
                    opt.reason = "尾盘难听牌，直杠暴露结构且流局无叫面临退税风险";
                } else if (max_threat_sev >= 3 && scenario.phase != RoundPhase::Opening) {
                    opt.score -= 24.0;
                    opt.risk_label = "防杠上炮";
                    opt.reason = "场上已有高危大番/天缺对手，直杠仅收单家刮风却面临杠上炮呼叫转移风险";
                } else if (uk.shanten > pass_sh) {
                    opt.score -= 35.0;
                    opt.risk_label = "拆顺降效";
                    opt.reason = "直杠拆损原有顺子组合导致退向听";
                } else {
                    opt.score += 24.0;
                    opt.risk_label = "刮风收益";
                    opt.reason = "直杠立收放杠者刮风收益，同时推进或保持向听并补摸岭上牌";
                }
            }
        } else if (act == MeldAction::AddedGang) {
            Hand after = scenario.self_hand;
            if (after.counts[target] >= 1) {
                after.counts[target] -= 1;
                for (auto& m : after.melds) {
                    if (m.type == MeldType::Peng && m.base_tile == target) {
                        m.type = MeldType::MingGang;
                        break;
                    }
                }
                auto uk = compute_ukeire(after, space, scenario.self_void_suit,
                                         false, false, &scenario.visible_pool.extra_visible, true);
                opt.shanten_after = uk.shanten;
                opt.best_ukeire_count = uk.remaining_count;
                opt.score = state_eff(uk);

                bool high_rob = (target_safety.safety == SafetyLevel::HighDangerBigHand) ||
                                (is_late_or_chajiao && target_safety.safety >= SafetyLevel::LiveMiddle && max_threat_sev >= 2);
                bool mid_rob = (scenario.phase != RoundPhase::Opening && max_threat_sev >= 3 &&
                                target_safety.safety >= SafetyLevel::LiveEdge);

                if (high_rob) {
                    opt.score -= 105.0;
                    opt.risk_label = "高危防抢杠";
                    opt.reason = "目标牌正中对手高危听口/大番花色，面下补杠极易遭抢杠胡及呼叫转移，宁扣第4张作安全牌";
                } else if (mid_rob) {
                    opt.score -= 48.0;
                    opt.risk_label = "慎防抢杠";
                    opt.reason = "场上存在天缺/大番高危盯防信号，此时补杠存在被抢杠风险";
                } else {
                    opt.score += 28.0;
                    opt.risk_label = "安全刮风";
                    opt.reason = "当前牌势安全无明显抢杠威胁，补杠立收刮风并多摸一张岭上牌";
                }
            }
        }

        rep.options.push_back(std::move(opt));
    }

    std::sort(rep.options.begin(), rep.options.end(), [](const MeldDecisionOption& a, const MeldDecisionOption& b) {
        return a.score > b.score;
    });

    if (!rep.options.empty()) {
        rep.recommended_action = rep.options.front().action;
        rep.summary = "推荐选择【" + meld_action_to_zh(rep.recommended_action) + "】：" +
                      rep.options.front().reason + "。";
    }
    return rep;
}

} // namespace mt
