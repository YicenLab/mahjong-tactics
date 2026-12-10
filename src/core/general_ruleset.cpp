#include "core/general_ruleset.hpp"

#include "core/shanten.hpp"
#include "core/shape_classifier.hpp"
#include "core/sichuan_scoring.hpp"
#include "core/situation.hpp"
#include "core/ukeire.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mt {

namespace {

struct GeneralValueSummary {
    double expected_fan = 0.0;
    double expected_multiplier = 1.0;
    std::string label;
    std::string detail;
};

std::string fmt_mult(double m) {
    char buf[24];
    if (std::abs(m - std::round(m)) < 0.08) std::snprintf(buf, sizeof(buf), "%.0fx", std::round(m));
    else std::snprintf(buf, sizeof(buf), "%.1fx", m);
    return buf;
}

// Universal non-Sichuan value estimator: 清一色(+2), 标准七对(+2, 4张不作2对), 对对胡(+1), 平胡(0)
GeneralValueSummary evaluate_general_value(
    const Hand& hand13,
    const UkeireSummary& ukeire,
    const TileSpace& space) {
    GeneralValueSummary out;

    // Dominant single suit count (Qingyise check)
    int dom_cnt = 0;
    for (int s = 0; s < 3; ++s) {
        Suit su = static_cast<Suit>(s);
        int cnt = hand13.count_suit(su);
        for (const auto& m : hand13.melds) {
            if (is_valid_tile(m.base_tile) && tile_suit(m.base_tile) == su) cnt += 3;
        }
        dom_cnt = std::max(dom_cnt, cnt);
    }
    int total_equiv = hand13.total_concealed() + hand13.meld_count() * 3;
    double qing_prob = 0.0;
    if (total_equiv > 0) {
        if (dom_cnt >= total_equiv) qing_prob = 1.0;
        else if (dom_cnt == total_equiv - 1 && ukeire.shanten <= 2) qing_prob = 0.55;
        else if (dom_cnt == total_equiv - 2 && ukeire.shanten <= 1) qing_prob = 0.25;
    }

    double qidui_prob = 0.0;
    if (hand13.melds.empty()) {
        auto sh = compute_shanten(hand13, space, Suit::None, true, false);
        if (sh.seven_pairs <= sh.standard && sh.seven_pairs <= 2) {
            qidui_prob = (sh.seven_pairs == 0) ? 1.0 : (sh.seven_pairs == 1 ? 0.65 : 0.35);
        }
    }

    double duidui_prob = 0.0;
    bool open_triplets_only = true;
    for (const auto& m : hand13.melds) {
        if (m.type == MeldType::Chi) open_triplets_only = false;
    }
    if (open_triplets_only) {
        int trips = hand13.meld_count();
        int pairs = 0;
        for (TileId t = 0; t < kSuitedTileCount; ++t) {
            if (hand13.counts[t] >= 3) ++trips;
            else if (hand13.counts[t] == 2) ++pairs;
        }
        if (trips >= 3 && ukeire.shanten <= 1) duidui_prob = (ukeire.shanten == 0 && trips + (pairs >= 2 ? 1 : 0) >= 4) ? 1.0 : 0.65;
        else if (trips + pairs >= 5 && ukeire.shanten <= 2) duidui_prob = 0.35;
    }

    out.expected_fan = 2.0 * qing_prob + std::max(2.0 * qidui_prob, 1.0 * duidui_prob);
    out.expected_multiplier = std::pow(2.0, std::min(out.expected_fan, 4.0));

    std::string tag = "平胡";
    if (qing_prob >= 0.99) tag = "清一色";
    else if (qing_prob >= 0.50) tag = "清一色向";
    else if (qidui_prob >= 0.99) tag = "七对";
    else if (qidui_prob >= 0.35) tag = "七对向";
    else if (duidui_prob >= 0.99) tag = "对对胡";
    else if (duidui_prob >= 0.35) tag = "对对向";

    out.label = tag + " " + fmt_mult(out.expected_multiplier);
    if (out.expected_fan <= 0.05) {
        out.detail = "通用三门平胡路线（1x），以速度与好形宽进张为核心";
    } else {
        out.detail = "通用番型评估：" + tag + " 潜力（预估倍率 " + fmt_mult(out.expected_multiplier) + "）";
    }
    return out;
}

} // namespace

DingqueReport GeneralRuleset::evaluate_dingque(const Hand& /*hand*/) const {
    DingqueReport rep;
    rep.recommended_void = Suit::None;
    rep.summary = "当前为通用无缺规则，三门全用无需定缺。";
    return rep;
}

AnalysisReport GeneralRuleset::analyze_discards(const TableScenario& input_scenario) const {
    TableScenario scenario = input_scenario;
    scenario.self_void_suit = Suit::None;
    for (auto& opp : scenario.opponents) opp.void_suit = Suit::None;

    auto space = tile_space();
    scenario.rebuild_visible_pool(space);
    analyze_opponents(scenario);

    AnalysisReport report;
    report.threats = scenario.all_threats;
    report.wall_remaining = scenario.visible_pool.wall_remaining;
    report.self_gang_count = count_self_kongs(scenario.self_hand);
    report.must_clear_void = false;
    report.is_chajiao_window = false;
    report.is_last_four = false;

    auto base_sh = compute_shanten(scenario.self_hand, space, Suit::None,
                                   allow_seven_pairs(), allow_four_as_two_pairs());
    report.base_shanten = base_sh.overall;

    int max_threat_sev = 0;
    int tenpai_threat_count = 0;
    for (const auto& th : scenario.all_threats) max_threat_sev = std::max(max_threat_sev, th.severity);
    for (const auto& opp : scenario.opponents) {
        if (!opp.already_won && opp.suspected_tenpai) ++tenpai_threat_count;
    }

    double defense_weight = 0.08;
    if (scenario.pure_hand_mode) {
        defense_weight = 0.0;
    } else if (scenario.phase == RoundPhase::Late) {
        defense_weight = (max_threat_sev >= 3 || tenpai_threat_count >= 1) ? 0.58 : 0.36;
    } else if (scenario.phase == RoundPhase::Middle) {
        defense_weight = (max_threat_sev >= 3) ? 0.32 : ((max_threat_sev == 2 || tenpai_threat_count >= 1) ? 0.20 : 0.12);
    }

    Hand work = scenario.self_hand;
    int min_shanten_seen = 99;
    for (TileId t = 0; t < kSuitedTileCount; ++t) {
        if (work.counts[t] == 0) continue;

        work.counts[t]--;
        DiscardCandidate cand;
        cand.tile = t;
        cand.violates_void_rule = false;
        cand.ukeire = compute_ukeire(work, space, Suit::None,
                                     allow_seven_pairs(), allow_four_as_two_pairs(),
                                     &scenario.visible_pool.extra_visible, true);

        auto val = evaluate_general_value(work, cand.ukeire, space);
        cand.expected_fan = val.expected_fan;
        cand.expected_multiplier = val.expected_multiplier;
        cand.value_label = std::move(val.label);
        cand.value_detail = std::move(val.detail);
        work.counts[t]++;

        min_shanten_seen = std::min(min_shanten_seen, cand.ukeire.shanten);
        evaluate_discard_safety(scenario, t, cand);
        report.candidates.push_back(std::move(cand));
    }

    report.endgame_bailout = (!scenario.pure_hand_mode && report.wall_remaining <= 10 &&
                              min_shanten_seen >= 2 &&
                              (max_threat_sev >= 3 || tenpai_threat_count >= 1));

    double opp_mult = (max_threat_sev >= 3) ? 3.5 : (tenpai_threat_count >= 1 ? 2.2 : 1.5);
    for (auto& c : report.candidates) {
        c.regresses_shanten = (c.ukeire.shanten > min_shanten_seen);
        double eff = (8 - c.ukeire.shanten) * 350.0 + c.ukeire.remaining_count * 2.4 +
                     c.ukeire.ukeire_kinds * 1.5 + c.ukeire.good_shape_kinds * 4.2 +
                     c.ukeire.good_triple_plus_kinds * 2.5;
        c.efficiency_score = eff;

        double sh_prox = (c.ukeire.shanten <= 0) ? 1.0 : (c.ukeire.shanten == 1 ? 0.85 : 0.55);
        double value_bonus = std::min(48.0, c.expected_fan * 15.0 * sh_prox);

        double eff_term = report.endgame_bailout ? (eff * 0.14) : eff;
        double def_w = report.endgame_bailout ? 0.95 : defense_weight;
        double def_adjust = 0.0;
        if (!scenario.pure_hand_mode) {
            def_adjust = c.safety_score * def_w;
            if (c.safety == SafetyLevel::HighDangerBigHand && scenario.phase != RoundPhase::Opening) {
                def_adjust -= (scenario.phase == RoundPhase::Late ? 56.0 : 22.0);
            }
        }
        c.combined_score = eff_term + value_bonus + def_adjust;

        double draws_left = std::max(1.0, static_cast<double>(report.wall_remaining) / 4.0);
        double p_win = 0.0;
        if (c.ukeire.shanten <= 0) {
            p_win = std::clamp(1.0 - std::pow(1.0 - std::min(0.60, c.ukeire.remaining_count / 34.0), draws_left), 0.0, 0.85);
        } else if (c.ukeire.shanten == 1) {
            p_win = std::clamp((c.ukeire.remaining_count / 78.0) * std::min(1.0, draws_left / 3.2), 0.0, 0.55);
        } else if (c.ukeire.shanten == 2) {
            p_win = std::clamp((c.ukeire.remaining_count / 170.0) * std::min(1.0, draws_left / 4.5), 0.0, 0.25);
        }
        double p_deal = (c.safety == SafetyLevel::Genbutsu) ? 0.0
                      : (c.safety == SafetyLevel::WallProtected ? 0.03
                      : (c.safety == SafetyLevel::SeenSafe ? 0.06
                      : (c.safety == SafetyLevel::LiveEdge ? 0.14
                      : (c.safety == SafetyLevel::LiveMiddle ? 0.26 : 0.42))));
        c.ev_score = p_win * c.expected_multiplier - p_deal * opp_mult;
    }

    std::vector<size_t> eff_idx(report.candidates.size());
    for (size_t i = 0; i < eff_idx.size(); ++i) eff_idx[i] = i;
    std::sort(eff_idx.begin(), eff_idx.end(), [&](size_t a, size_t b) {
        return report.candidates[a].efficiency_score > report.candidates[b].efficiency_score;
    });
    for (size_t rank = 0; rank < eff_idx.size(); ++rank) {
        report.candidates[eff_idx[rank]].efficiency_rank = static_cast<int>(rank) + 1;
    }
    if (!eff_idx.empty()) report.best_efficiency_tile = report.candidates[eff_idx[0]].tile;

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
            scenario.self_hand, top.tile, top.tile, Suit::None,
            top.ukeire.shanten, top.ukeire.ukeire_kinds, top.ukeire.remaining_count);
    }

    if (report.endgame_bailout) {
        report.phase_guidance = "尾盘距离听牌较远且对手已显听牌/大番警戒，优先切现物与壁牌稳健弃和。";
    } else if (max_threat_sev >= 3 && scenario.phase != RoundPhase::Opening) {
        report.phase_guidance = "当前处于" + phase_to_zh(scenario.phase) +
            "且存在对手大番或疑听信号，通用无缺规则下需兼顾三门进张效率与现物/壁牌防守。";
    } else {
        report.phase_guidance = "当前处于通用三门无缺规则（第 " + std::to_string(scenario.turn) +
            " 巡），以最大化有效进张、保留好形复合搭与关注牌河生熟张为核心。";
    }
    return report;
}

MeldDecisionReport GeneralRuleset::evaluate_meld_decision(const TableScenario& input_scenario) const {
    TableScenario scenario = input_scenario;
    scenario.self_void_suit = Suit::None;
    for (auto& opp : scenario.opponents) opp.void_suit = Suit::None;

    auto space = tile_space();
    scenario.rebuild_visible_pool(space);
    analyze_opponents(scenario);

    MeldDecisionReport rep;
    rep.triggered_tags = {"peng_discipline", "wall_safety"};

    const auto& opp_info = scenario.meld_opportunity;
    TileId target = opp_info.target_tile;
    if (!is_valid_tile(target) || opp_info.legal_actions.empty()) return rep;

    auto state_eff = [](const UkeireSummary& u) -> double {
        return (8 - u.shanten) * 350.0 + u.remaining_count * 2.5 +
               u.ukeire_kinds * 1.4 + u.good_shape_kinds * 3.5;
    };

    int max_threat_sev = 0;
    for (const auto& th : scenario.all_threats) max_threat_sev = std::max(max_threat_sev, th.severity);
    DiscardCandidate target_safety;
    evaluate_discard_safety(scenario, target, target_safety);

    auto base_blocks = analyze_hand_blocks(scenario.self_hand, Suit::None);
    auto base_sh = compute_shanten(scenario.self_hand, space, Suit::None, true, false);
    bool is_qidui_route = (scenario.self_hand.meld_count() == 0 && base_sh.seven_pairs <= base_sh.standard && base_blocks.pairs >= 5);

    int pass_sh = base_sh.overall;
    int pass_ukeire_cnt = 0;
    double pass_eff = 0.0;
    TileId pass_best_discard = kInvalidTile;
    if (opp_info.from_seat == 0) {
        auto dr = analyze_discards(scenario);
        if (!dr.candidates.empty()) {
            pass_sh = dr.candidates.front().ukeire.shanten;
            pass_ukeire_cnt = dr.candidates.front().ukeire.remaining_count;
            pass_eff = state_eff(dr.candidates.front().ukeire);
            pass_best_discard = dr.candidates.front().tile;
        }
    } else {
        auto uk = compute_ukeire(scenario.self_hand, space, Suit::None, true, false,
                                 &scenario.visible_pool.extra_visible, true);
        pass_sh = uk.shanten;
        pass_ukeire_cnt = uk.remaining_count;
        pass_eff = state_eff(uk);
    }

    for (MeldAction act : opp_info.legal_actions) {
        MeldDecisionOption opt;
        opt.action = act;
        if (act == MeldAction::Pass) {
            opt.shanten_after = pass_sh;
            opt.best_ukeire_count = pass_ukeire_cnt;
            opt.followup_discard = pass_best_discard;
            opt.score = pass_eff + 14.0;
            opt.risk_label = "门清稳健";
            opt.reason = (opp_info.from_seat == 0)
                ? ("保持门清完整结构，推荐改切 " + tile_to_zh(pass_best_discard))
                : "保持门清手牌长度与中尾盘防守余地";
        } else if (act == MeldAction::Peng) {
            Hand after = scenario.self_hand;
            if (after.counts[target] >= 2) {
                after.counts[target] -= 2;
                after.melds.push_back({MeldType::Peng, target, opp_info.from_seat});
                double best_e = -1e9;
                int best_sh = 99;
                int best_cnt = 0;
                TileId best_d = kInvalidTile;
                for (TileId d = 0; d < kSuitedTileCount; ++d) {
                    if (after.counts[d] == 0) continue;
                    after.counts[d]--;
                    auto uk = compute_ukeire(after, space, Suit::None, false, false,
                                             &scenario.visible_pool.extra_visible, true);
                    after.counts[d]++;
                    double e = state_eff(uk);
                    if (e > best_e) { best_e = e; best_sh = uk.shanten; best_cnt = uk.remaining_count; best_d = d; }
                }
                opt.shanten_after = best_sh;
                opt.best_ukeire_count = best_cnt;
                opt.followup_discard = best_d;
                opt.score = best_e;
                opt.risk_label = (best_sh == 0) ? "碰后听牌" : "副露提速";
                if (best_sh == 0) opt.score += 24.0;
                if (base_blocks.pairs >= 4 && !is_qidui_route) opt.score += 16.0;
                Hand post = after;
                if (is_valid_tile(best_d)) post.remove(best_d);
                auto pb = analyze_hand_blocks(post, Suit::None);
                if (base_blocks.pairs == 1 && pb.pairs == 0 && best_sh >= pass_sh) {
                    opt.score -= 34.0;
                    opt.risk_label = "丢唯一将眼";
                }
                if ((base_blocks.has_dadu || base_blocks.has_biandu) && best_sh >= pass_sh && best_cnt + 3 < pass_ukeire_cnt) {
                    opt.score -= 30.0;
                    opt.risk_label = "拆毁好形";
                }
                if (is_qidui_route && best_sh > pass_sh) {
                    opt.score -= 60.0;
                    opt.risk_label = "破坏七对";
                }
                opt.reason = "碰后切 " + tile_to_zh(best_d) + "，" +
                             (best_sh <= 0 ? "直接听牌" : (std::to_string(best_sh) + "向听")) +
                             " · 有效进张 " + std::to_string(best_cnt) + " 张";
            }
        } else if (act == MeldAction::ConcealedGang) {
            Hand after = scenario.self_hand;
            if (after.counts[target] == 4) {
                after.counts[target] = 0;
                after.melds.push_back({MeldType::AnGang, target, 0});
                auto uk = compute_ukeire(after, space, Suit::None, false, false,
                                         &scenario.visible_pool.extra_visible, true);
                opt.shanten_after = uk.shanten;
                opt.best_ukeire_count = uk.remaining_count;
                opt.score = state_eff(uk) + (uk.shanten > pass_sh ? -40.0 : 32.0);
                opt.risk_label = (uk.shanten > pass_sh) ? "拆顺退向听" : "稳健暗杠";
                opt.reason = (uk.shanten > pass_sh)
                    ? "暗杠拆损邻近顺子导致退向听"
                    : "暗杠隐蔽且无抢杠风险，多摸岭上牌不退向听";
            }
        } else if (act == MeldAction::ExposedGang) {
            Hand after = scenario.self_hand;
            if (after.counts[target] >= 3) {
                after.counts[target] -= 3;
                after.melds.push_back({MeldType::MingGang, target, opp_info.from_seat});
                auto uk = compute_ukeire(after, space, Suit::None, false, false,
                                         &scenario.visible_pool.extra_visible, true);
                opt.shanten_after = uk.shanten;
                opt.best_ukeire_count = uk.remaining_count;
                opt.score = state_eff(uk);
                if (max_threat_sev >= 3 && scenario.phase != RoundPhase::Opening) {
                    opt.score -= 28.0;
                    opt.risk_label = "高危露牌";
                    opt.reason = "对手已显大番/疑听态势，明杠减少手牌防守空间";
                } else if (uk.shanten > pass_sh) {
                    opt.score -= 35.0;
                    opt.risk_label = "拆顺降效";
                    opt.reason = "明杠拆损顺子结构导致退向听";
                } else {
                    opt.score += 18.0;
                    opt.risk_label = "稳健明杠";
                    opt.reason = "明杠不退向听并补摸岭上牌提速";
                }
            }
        } else if (act == MeldAction::AddedGang) {
            Hand after = scenario.self_hand;
            if (after.counts[target] >= 1) {
                after.counts[target] -= 1;
                for (auto& m : after.melds) {
                    if (m.type == MeldType::Peng && m.base_tile == target) { m.type = MeldType::MingGang; break; }
                }
                auto uk = compute_ukeire(after, space, Suit::None, false, false,
                                         &scenario.visible_pool.extra_visible, true);
                opt.shanten_after = uk.shanten;
                opt.best_ukeire_count = uk.remaining_count;
                opt.score = state_eff(uk);
                bool high_rob = (target_safety.safety == SafetyLevel::HighDangerBigHand) ||
                                (scenario.phase == RoundPhase::Late && max_threat_sev >= 2 && target_safety.safety >= SafetyLevel::LiveMiddle);
                if (high_rob) {
                    opt.score -= 95.0;
                    opt.risk_label = "高危防抢杠";
                    opt.reason = "尾盘对手高危态势下补杠生张极易被抢杠胡，建议扣留第4张";
                } else {
                    opt.score += 22.0;
                    opt.risk_label = "安全补杠";
                    opt.reason = "牌势平稳无抢杠威胁，补杠多摸岭上牌";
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
