#include "core/situation.hpp"

#include <algorithm>
#include <cmath>

namespace mt {

RoundPhase turn_to_phase(int turn) {
    if (turn <= 5) return RoundPhase::Opening;
    if (turn <= 11) return RoundPhase::Middle;
    return RoundPhase::Late;
}

std::string phase_to_zh(RoundPhase phase) {
    switch (phase) {
        case RoundPhase::Opening: return "序盘";
        case RoundPhase::Middle:  return "中盘";
        case RoundPhase::Late:    return "尾盘";
    }
    return "中盘";
}

std::string safety_to_zh(SafetyLevel level) {
    switch (level) {
        case SafetyLevel::Genbutsu:          return "现物安全";
        case SafetyLevel::WallProtected:     return "壁牌安全";
        case SafetyLevel::SeenSafe:          return "熟张较安";
        case SafetyLevel::SujiOrEdgeSafe:    return "筋/外侧";
        case SafetyLevel::LiveEdge:          return "边张生张";
        case SafetyLevel::LiveMiddle:        return "中张生张";
        case SafetyLevel::HighDangerBigHand: return "大番高危";
    }
    return "普通";
}

std::string meld_action_to_zh(MeldAction action) {
    switch (action) {
        case MeldAction::Pass:          return "过（不碰/不杠）";
        case MeldAction::Peng:          return "碰";
        case MeldAction::ExposedGang:   return "直杠（刮风）";
        case MeldAction::AddedGang:     return "补杠（面下杠）";
        case MeldAction::ConcealedGang: return "暗杠（下雨）";
    }
    return "过";
}

std::string drill_mode_to_zh(DrillMode mode) {
    switch (mode) {
        case DrillMode::RandomMatch:      return "随机实战";
        case DrillMode::Dingque:          return "定缺专项";
        case DrillMode::SwapThree:        return "换三张专项";
        case DrillMode::KoujueChaidada:   return "口诀拆搭";
        case DrillMode::MustKnowShapes:   return "必记牌型";
        case DrillMode::TenpaiSpeed:      return "听牌速算";
        case DrillMode::XuanjiaoDefense:  return "选叫与盯防";
        case DrillMode::PengGangDecision: return "碰杠抉择";
        case DrillMode::EndgameChajiao:   return "残局查叫";
        case DrillMode::CustomReview:     return "自由摆牌复盘";
    }
    return "实战练习";
}

int VisiblePool::remaining_copies(TileId t, const Hand& self_hand) const {
    if (!is_valid_tile(t)) return 0;
    int used = static_cast<int>(self_hand.counts[t]) + static_cast<int>(extra_visible[t]);
    return std::max(0, 4 - used);
}

bool VisiblePool::is_wall_protected(TileId t, const Hand& self_hand) const {
    if (!is_suited_tile(t)) return false;
    Suit s = tile_suit(t);
    int r = tile_rank(t);
    auto vis_count = [&](int rank) {
        TileId q = make_tile(s, rank);
        if (!is_valid_tile(q)) return 0;
        return static_cast<int>(self_hand.counts[q]) + static_cast<int>(extra_visible[q]);
    };
    // 1/2 protected by 3-wall (or 2-wall for 1); 8/9 protected by 7-wall (or 8-wall for 9)
    if (r == 1 && (vis_count(2) >= 4 || vis_count(3) >= 4)) return true;
    if (r == 2 && vis_count(3) >= 4) return true;
    if (r == 9 && (vis_count(8) >= 4 || vis_count(7) >= 4)) return true;
    if (r == 8 && vis_count(7) >= 4) return true;
    return false;
}

void TableScenario::rebuild_visible_pool(const TileSpace& space) {
    visible_pool = VisiblePool{};
    auto add_vis = [&](TileId t, int n) {
        if (!is_valid_tile(t)) return;
        visible_pool.extra_visible[t] = static_cast<uint8_t>(
            std::min(4, static_cast<int>(visible_pool.extra_visible[t]) + n));
    };
    auto add_meld = [&](const Meld& m) {
        int n = (m.type == MeldType::Peng) ? 3 : (m.type == MeldType::Chi ? 1 : 4);
        if (m.type == MeldType::Chi && is_suited_tile(m.base_tile)) {
            add_vis(m.base_tile, 1);
            add_vis(static_cast<TileId>(m.base_tile + 1), 1);
            add_vis(static_cast<TileId>(m.base_tile + 2), 1);
        } else {
            add_vis(m.base_tile, n);
        }
    };

    for (const auto& m : self_hand.melds) add_meld(m);
    for (const auto& d : self_discards) {
        add_vis(d.tile, 1);
        if (is_valid_tile(d.tile)) visible_pool.river_only[d.tile]++;
    }
    for (const auto& opp : opponents) {
        for (const auto& m : opp.melds) add_meld(m);
        for (const auto& d : opp.discards) {
            add_vis(d.tile, 1);
            if (is_valid_tile(d.tile)) visible_pool.river_only[d.tile]++;
        }
    }

    int shown = self_hand.total_concealed();
    for (TileId t = 0; t < kMaxTileTypes; ++t) shown += visible_pool.extra_visible[t];
    // Approximate 3 opponents' concealed hands (13 - 3*melds each)
    int opp_concealed = 0;
    for (const auto& opp : opponents) {
        opp_concealed += std::max(1, 13 - 3 * static_cast<int>(opp.melds.size()));
    }
    visible_pool.wall_remaining = std::max(0, space.total_deck_tiles() - shown - opp_concealed);
    phase = turn_to_phase(turn);
}

void analyze_opponents(TableScenario& scenario) {
    scenario.all_threats.clear();

    // Also evaluate self void advantage (only applicable when ruleset uses void suit)
    scenario.self_has_void_advantage = false;
    if (scenario.self_void_suit != Suit::None) {
        int self_last_void_turn = 0;
        for (const auto& d : scenario.self_discards) {
            if (tile_suit(d.tile) == scenario.self_void_suit) {
                self_last_void_turn = std::max(self_last_void_turn, d.turn);
            }
        }
        scenario.self_has_void_advantage =
            (!scenario.self_hand.has_suit(scenario.self_void_suit) && self_last_void_turn <= 3);
    }

    for (auto& opp : scenario.opponents) {
        opp.threats.clear();
        opp.suspected_tenpai = false;
        if (opp.already_won) continue;

        // 1. Check 1-3巡打完缺门（天缺）from 盯防对象.md
        int last_void_turn = 0;
        int void_discard_cnt = 0;
        std::array<int, 3> river_suit_cnt{};
        bool early_core_mid_tedashi = false;
        Suit early_mid_cut_suit = Suit::None;
        TileId early_mid_cut_tile = kInvalidTile;
        int early_mid_cut_turn = 0;

        for (const auto& d : opp.discards) {
            Suit s = tile_suit(d.tile);
            if (static_cast<int>(s) < 3) river_suit_cnt[static_cast<int>(s)]++;
            if (s == opp.void_suit) {
                void_discard_cnt++;
                last_void_turn = std::max(last_void_turn, d.turn);
            } else if (!d.is_tsumogiri && d.turn <= 4 && is_suited_tile(d.tile)) {
                int r = tile_rank(d.tile);
                if (r >= 4 && r <= 6 && !early_core_mid_tedashi) {
                    early_core_mid_tedashi = true;
                    early_mid_cut_suit = s;
                    early_mid_cut_tile = d.tile;
                    early_mid_cut_turn = d.turn;
                }
            }
        }

        if (opp.void_cleared_turn == 0 && opp.void_suit != Suit::None && scenario.turn >= 4) {
            if (void_discard_cnt > 0 && last_void_turn <= 3) {
                opp.void_cleared_turn = last_void_turn;
            }
        }

        if (opp.void_cleared_turn >= 1 && opp.void_cleared_turn <= 3) {
            ThreatSignal sig;
            sig.seat = opp.seat;
            sig.seat_name = opp.name;
            sig.tag_id = "opponent_early_void";
            sig.badge = std::to_string(opp.void_cleared_turn) + "巡天缺";
            sig.detail = opp.name + "在前 " + std::to_string(opp.void_cleared_turn) +
                         " 巡即打完缺门（" + suit_to_zh(opp.void_suit) + "），属于《盯防对象》高危天缺快听者。";
            sig.severity = (scenario.phase == RoundPhase::Opening) ? 2 : 3;
            if (scenario.phase == RoundPhase::Late) opp.suspected_tenpai = true;
            opp.threats.push_back(sig);
            scenario.all_threats.push_back(sig);
        }

        // 2. Check 清一色 / 对对胡 melds trend
        std::array<int, 3> meld_suit_cnt{};
        for (const auto& m : opp.melds) {
            Suit ms = tile_suit(m.base_tile);
            if (static_cast<int>(ms) < 3) meld_suit_cnt[static_cast<int>(ms)]++;
        }
        for (int s = 0; s < 3; ++s) {
            if (meld_suit_cnt[s] >= 2) {
                Suit su = static_cast<Suit>(s);
                ThreatSignal sig;
                sig.seat = opp.seat;
                sig.seat_name = opp.name;
                sig.tag_id = "qingyise_threat";
                sig.badge = "清一色/大番警戒";
                sig.dangerous_suit = su;
                sig.detail = opp.name + "已连续副露 " + std::to_string(meld_suit_cnt[s]) + " 副" +
                             suit_to_zh(su) + "子，高度疑似清一色或对对胡，严控" + suit_to_zh(su) + "子生张！";
                sig.severity = 3;
                if (meld_suit_cnt[s] >= 3 || scenario.phase == RoundPhase::Late) opp.suspected_tenpai = true;
                opp.threats.push_back(sig);
                scenario.all_threats.push_back(sig);
            }
        }
        if (opp.melds.size() >= 3 && opp.threats.empty()) {
            ThreatSignal sig;
            sig.seat = opp.seat;
            sig.seat_name = opp.name;
            sig.tag_id = "duiduihu_threat";
            sig.badge = "三副露碰碰胡";
            sig.detail = opp.name + "已三副露，大概率听牌且指向对对胡/金钩钓，谨防生张与孤张点炮。";
            sig.severity = 3;
            opp.suspected_tenpai = true;
            opp.threats.push_back(sig);
            scenario.all_threats.push_back(sig);
        }

        // 3. Check 手切 / 摸切节拍读牌（连摸切疑听 & 摸切转手切 & 序盘早切核心中张）
        if (opp.discards.size() >= 3) {
            int tail_tsumogiri = 0;
            for (int idx = static_cast<int>(opp.discards.size()) - 1; idx >= 0; --idx) {
                if (opp.discards[idx].is_tsumogiri) ++tail_tsumogiri;
                else break;
            }

            // Check sudden hand-cut after >= 2 consecutive tsumogiri (classic tenpai / wait upgrade signal)
            bool sudden_tedashi = false;
            int prior_tsumo_run = 0;
            const auto& last_d = opp.discards.back();
            if (!last_d.is_tsumogiri && tile_suit(last_d.tile) != opp.void_suit &&
                opp.discards.size() >= 4 && scenario.phase != RoundPhase::Opening) {
                for (int idx = static_cast<int>(opp.discards.size()) - 2; idx >= 0; --idx) {
                    if (opp.discards[idx].is_tsumogiri) ++prior_tsumo_run;
                    else break;
                }
                if (prior_tsumo_run >= 2) sudden_tedashi = true;
            }

            // Identify suspected dangerous suit when river already shows one non-void suit discarded heavily
            Suit inferred_danger_suit = Suit::None;
            for (const auto& t : opp.threats) {
                if (t.dangerous_suit != Suit::None) {
                    inferred_danger_suit = t.dangerous_suit;
                    break;
                }
            }

            if (sudden_tedashi) {
                opp.suspected_tenpai = true;
                ThreatSignal sig;
                sig.seat = opp.seat;
                sig.seat_name = opp.name;
                sig.tag_id = "river_cut_reading";
                sig.badge = "摸切转手切";
                sig.dangerous_suit = inferred_danger_suit;
                sig.detail = opp.name + "在连续 " + std::to_string(prior_tsumo_run) +
                             " 巡摸切后于第 " + std::to_string(last_d.turn) + " 巡突然手切 " +
                             tile_to_zh(last_d.tile) + "，极可能刚刚上听或完成高质换叫，严防点炮！";
                sig.severity = 3;
                opp.threats.push_back(sig);
                scenario.all_threats.push_back(sig);
            } else if ((scenario.phase == RoundPhase::Late && tail_tsumogiri >= 2) ||
                       (scenario.phase == RoundPhase::Middle && tail_tsumogiri >= 3)) {
                opp.suspected_tenpai = true;
                ThreatSignal sig;
                sig.seat = opp.seat;
                sig.seat_name = opp.name;
                sig.tag_id = "river_cut_reading";
                sig.badge = "连摸切疑听";
                sig.dangerous_suit = inferred_danger_suit;
                sig.detail = opp.name + "已连续 " + std::to_string(tail_tsumogiri) +
                             " 巡摸切，手牌骨架高度定型，极高概率已听牌。";
                sig.severity = (scenario.phase == RoundPhase::Late || scenario.visible_pool.wall_remaining <= 12) ? 3 : 2;
                opp.threats.push_back(sig);
                scenario.all_threats.push_back(sig);
            } else if (early_core_mid_tedashi && opp.void_suit != Suit::None && opp.discards.size() >= 4) {
                // Early non-void core middle (4/5/6) hand-cut: check if the OTHER non-void suit has 0 discards
                Suit other_suit = Suit::None;
                for (int s = 0; s < 3; ++s) {
                    Suit su = static_cast<Suit>(s);
                    if (su != opp.void_suit && su != early_mid_cut_suit) {
                        other_suit = su;
                        break;
                    }
                }
                if (other_suit != Suit::None && river_suit_cnt[static_cast<int>(other_suit)] == 0) {
                    bool already_suit_flagged = false;
                    for (const auto& t : opp.threats) {
                        if (t.dangerous_suit == other_suit) already_suit_flagged = true;
                    }
                    if (!already_suit_flagged) {
                        ThreatSignal sig;
                        sig.seat = opp.seat;
                        sig.seat_name = opp.name;
                        sig.tag_id = "river_cut_reading";
                        sig.badge = "早切中张";
                        sig.dangerous_suit = other_suit;
                        sig.detail = opp.name + "第 " + std::to_string(early_mid_cut_turn) + " 巡手切非缺核心中张 " +
                                     tile_to_zh(early_mid_cut_tile) + " 且未见切" + suit_to_zh(other_suit) +
                                     "，疑似主攻" + suit_to_zh(other_suit) + "子清一色或大牌。";
                        sig.severity = 2;
                        opp.threats.push_back(sig);
                        scenario.all_threats.push_back(sig);
                    }
                }
            }
        }

        // 4. Check 某花色牌河极少（生张囤积信号） in mid/late phase
        if (scenario.phase != RoundPhase::Opening && opp.discards.size() >= 6) {
            for (int s = 0; s < 3; ++s) {
                Suit su = static_cast<Suit>(s);
                if (su == opp.void_suit) continue;
                if (river_suit_cnt[s] == 0) {
                    // Already flagged by meld/early-cut? skip duplicate
                    bool already_flagged = false;
                    for (const auto& t : opp.threats) {
                        if (t.dangerous_suit == su) already_flagged = true;
                    }
                    if (!already_flagged) {
                        ThreatSignal sig;
                        sig.seat = opp.seat;
                        sig.seat_name = opp.name;
                        sig.tag_id = "live_hoarding";
                        sig.badge = suit_to_zh(su) + "子未见切";
                        sig.dangerous_suit = su;
                        sig.detail = opp.name + "进入" + phase_to_zh(scenario.phase) + "从未打出过" +
                                     suit_to_zh(su) + "子，生张囤积高危，注意清一色或大牌留张。";
                        sig.severity = 2;
                        opp.threats.push_back(sig);
                        scenario.all_threats.push_back(sig);
                    }
                }
            }
        }
    }
}

void evaluate_discard_safety(const TableScenario& scenario, TileId tile, DiscardCandidate& out) {
    Suit s = tile_suit(tile);
    int r = tile_rank(tile);

    // Check if tile is genbutsu against all high-threat / suspected-tenpai opponents
    bool all_high_threat_genbutsu = true;
    bool has_high_threat = false;
    bool hits_danger_suit = false;
    int non_void_tenpai_opps = 0;
    int non_void_active_opps = 0;
    std::string danger_who;

    for (const auto& opp : scenario.opponents) {
        if (opp.already_won) continue;
        if (opp.void_suit != s) {
            ++non_void_active_opps;
            if (opp.suspected_tenpai) ++non_void_tenpai_opps;
        }
        bool opp_dangerous = opp.suspected_tenpai;
        for (const auto& th : opp.threats) {
            if (th.severity >= 2) opp_dangerous = true;
            if (th.dangerous_suit == s) {
                hits_danger_suit = true;
                danger_who = opp.name;
            }
        }
        if (opp_dangerous) {
            has_high_threat = true;
            bool opp_discarded_it = (opp.void_suit == s);
            if (!opp_discarded_it) {
                for (const auto& d : opp.discards) {
                    if (d.tile == tile) {
                        opp_discarded_it = true;
                        break;
                    }
                }
            }
            if (!opp_discarded_it) all_high_threat_genbutsu = false;
        }
    }

    bool river_seen = scenario.visible_pool.is_river_seen(tile);
    bool wall_safe = scenario.visible_pool.is_wall_protected(tile, scenario.self_hand);
    bool is_edge = (r == 1 || r == 2 || r == 8 || r == 9);
    bool is_mid = (r >= 3 && r <= 7);
    bool is_last_four = (scenario.visible_pool.wall_remaining <= 4);

    // Check if ALL opponents void this suit -> 100% safe!
    bool all_void_this = true;
    for (const auto& opp : scenario.opponents) {
        if (!opp.already_won && opp.void_suit != s) all_void_this = false;
    }

    if (all_void_this || (has_high_threat && all_high_threat_genbutsu)) {
        out.safety = SafetyLevel::Genbutsu;
        out.safety_score = 100.0;
        out.safety_note = all_void_this ? "三家均缺此门，绝对安全" : "高危盯防/疑听对手现物或已缺此门，安全";
    } else if (hits_danger_suit && !river_seen && scenario.phase != RoundPhase::Opening) {
        out.safety = SafetyLevel::HighDangerBigHand;
        out.safety_score = is_mid ? 10.0 : 26.0;
        out.safety_note = danger_who + "高度疑似" + suit_to_zh(s) + "子大番，此张为高危生张";
    } else if (is_last_four && !river_seen && is_mid && non_void_active_opps >= 2) {
        out.safety = SafetyLevel::HighDangerBigHand;
        out.safety_score = 8.0;
        out.safety_note = "海底最后4张必胡阶段，面对多家未缺此门对手切中张生张极易一炮多响";
    } else if (wall_safe && !hits_danger_suit) {
        out.safety = SafetyLevel::WallProtected;
        out.safety_score = 90.0;
        out.safety_note = "外侧受绝张壁牌保护，顺子点炮风险极低";
    } else if (river_seen) {
        out.safety = SafetyLevel::SeenSafe;
        out.safety_score = hits_danger_suit ? 60.0 : (is_edge ? 84.0 : 76.0);
        out.safety_note = hits_danger_suit ? "虽为场现熟张，但仍在对手疑似大番花色内" : "牌河已现熟张，相对安全";
    } else if (is_edge) {
        out.safety = SafetyLevel::LiveEdge;
        out.safety_score = (scenario.phase == RoundPhase::Opening)
                               ? 72.0
                               : (is_last_four ? 36.0 : (non_void_tenpai_opps >= 1 ? 46.0 : 54.0));
        out.safety_note = is_last_four ? "海底阶段未见边张生张，谨防单调或边听截胡"
                                       : "未见边张生张，中尾盘需留意单调或边听";
    } else {
        // Unseen middle tile
        if ((has_high_threat && scenario.phase == RoundPhase::Late) || non_void_tenpai_opps >= 2) {
            out.safety = SafetyLevel::HighDangerBigHand;
            out.safety_score = (non_void_tenpai_opps >= 2) ? 14.0 : 22.0;
            out.safety_note = (non_void_tenpai_opps >= 2)
                                  ? "场上多家连摸切/疑听未缺此门，切中张生张点炮与多响风险极高"
                                  : "尾盘面对天缺/疑听警戒对手切中张生张，点炮风险极高";
        } else {
            out.safety = SafetyLevel::LiveMiddle;
            out.safety_score = (scenario.phase == RoundPhase::Opening)
                                   ? 62.0
                                   : (non_void_tenpai_opps >= 1 ? 30.0 : 38.0);
            out.safety_note = (non_void_tenpai_opps >= 1)
                                  ? "对手已有连摸切/换听信号，此时切中张生张风险显著上升"
                                  : "中张生张（3~7），中尾盘点炮率较高";
        }
    }

    out.safety_label = safety_to_zh(out.safety);
}

} // namespace mt
