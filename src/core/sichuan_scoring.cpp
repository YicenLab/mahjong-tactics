#include "core/sichuan_scoring.hpp"

#include "core/shanten.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace mt {

namespace {

bool is_terminal_rank(int rank) {
    return rank == 1 || rank == 9;
}

bool meld_has_terminal(const Meld& m) {
    if (!is_suited_tile(m.base_tile)) return false;
    int r = tile_rank(m.base_tile);
    if (m.type == MeldType::Chi) {
        return r == 1 || r == 7; // 123 or 789
    }
    return is_terminal_rank(r);
}

int count_total_roots(const Hand& h) {
    std::array<int, kMaxTileTypes> owned{};
    for (TileId t = 0; t < kSuitedTileCount; ++t) {
        owned[t] += h.counts[t];
    }
    for (const auto& m : h.melds) {
        if (!is_valid_tile(m.base_tile)) continue;
        if (m.type == MeldType::Peng) {
            owned[m.base_tile] += 3;
        } else if (m.type == MeldType::MingGang || m.type == MeldType::AnGang) {
            owned[m.base_tile] += 4;
        } else if (m.type == MeldType::Chi && is_suited_tile(m.base_tile)) {
            owned[m.base_tile] += 1;
            if (m.base_tile + 1 < kSuitedTileCount) owned[m.base_tile + 1] += 1;
            if (m.base_tile + 2 < kSuitedTileCount) owned[m.base_tile + 2] += 1;
        }
    }
    int roots = 0;
    for (TileId t = 0; t < kSuitedTileCount; ++t) {
        if (owned[t] >= 4) ++roots;
    }
    return roots;
}

bool hand_has_void_including_melds(const Hand& h, Suit void_suit) {
    if (void_suit == Suit::None) return false;
    if (h.has_suit(void_suit)) return true;
    for (const auto& m : h.melds) {
        if (is_valid_tile(m.base_tile) && tile_suit(m.base_tile) == void_suit) return true;
    }
    return false;
}

bool check_pure_single_suit(const Hand& h) {
    Suit found = Suit::None;
    for (TileId t = 0; t < kSuitedTileCount; ++t) {
        if (h.counts[t] == 0) continue;
        Suit s = tile_suit(t);
        if (found == Suit::None) found = s;
        else if (found != s) return false;
    }
    for (const auto& m : h.melds) {
        if (!is_valid_tile(m.base_tile)) continue;
        Suit s = tile_suit(m.base_tile);
        if (found == Suit::None) found = s;
        else if (found != s) return false;
    }
    return found != Suit::None;
}

struct BestStandardDecomp {
    bool found = false;
    bool best_duidui = false;
    bool best_daiyaojiu = false;
    int best_bonus_fan = -1;
};

void search_standard_melds(
    std::array<uint8_t, kSuitedTileCount>& c,
    int melds_needed,
    bool all_triplets,
    bool all_terminals,
    BestStandardDecomp& best) {
    if (melds_needed == 0) {
        int bonus = (all_triplets ? 1 : 0) + (all_terminals ? 2 : 0);
        if (!best.found || bonus > best.best_bonus_fan) {
            best.found = true;
            best.best_duidui = all_triplets;
            best.best_daiyaojiu = all_terminals;
            best.best_bonus_fan = bonus;
        }
        return;
    }

    int first = -1;
    for (int t = 0; t < kSuitedTileCount; ++t) {
        if (c[t] > 0) {
            first = t;
            break;
        }
    }
    if (first < 0) return;

    int rank = (first % 9) + 1;

    // Try concealed triplet
    if (c[first] >= 3) {
        c[first] -= 3;
        search_standard_melds(c, melds_needed - 1, all_triplets,
                              all_terminals && is_terminal_rank(rank), best);
        c[first] += 3;
    }

    // Try concealed sequence
    if (rank <= 7 && c[first + 1] > 0 && c[first + 2] > 0) {
        c[first]--;
        c[first + 1]--;
        c[first + 2]--;
        bool seq_has_term = (rank == 1 || rank == 7);
        search_standard_melds(c, melds_needed - 1, false,
                              all_terminals && seq_has_term, best);
        c[first]++;
        c[first + 1]++;
        c[first + 2]++;
    }
}

std::string format_multiplier(double mult) {
    char buf[24];
    if (std::abs(mult - std::round(mult)) < 0.08) {
        std::snprintf(buf, sizeof(buf), "%.0fx", std::round(mult));
    } else {
        std::snprintf(buf, sizeof(buf), "%.1fx", mult);
    }
    return buf;
}

std::string build_win_summary(const SichuanWinValuation& v) {
    std::vector<std::string> parts;
    if (v.is_qingyise) parts.push_back("清一色");
    if (v.is_qidui) {
        parts.push_back(v.roots > 0 ? "龙七对" : "七对");
    } else {
        if (v.is_duiduihu) parts.push_back("对对胡");
        if (v.is_jingoudiao) parts.push_back("金钩钓");
        if (v.is_daiyaojiu) parts.push_back("带幺九");
    }
    if (v.roots > 0 && (!v.is_qidui || v.roots >= 2)) {
        parts.push_back(std::to_string(v.roots) + "根");
    }
    if (parts.empty()) parts.push_back("平胡");

    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += "·";
        out += parts[i];
    }
    out += "(" + format_multiplier(v.multiplier) + ")";
    return out;
}

} // namespace

int count_self_kongs(const Hand& hand) {
    int kongs = 0;
    for (const auto& m : hand.melds) {
        if (m.type == MeldType::MingGang || m.type == MeldType::AnGang) {
            ++kongs;
        }
    }
    return kongs;
}

SichuanWinValuation evaluate_sichuan_win_fan(const Hand& hand14, Suit void_suit) {
    SichuanWinValuation best;
    if (hand_has_void_including_melds(hand14, void_suit)) return best;

    int expected_concealed = 14 - 3 * hand14.meld_count();
    if (expected_concealed < 2 || hand14.total_concealed() != expected_concealed) {
        return best;
    }

    int roots = count_total_roots(hand14);
    bool qingyise = check_pure_single_suit(hand14);

    // Path A: Seven Pairs / Long Qidui (must be concealed, 14 tiles, all counts even)
    SichuanWinValuation qidui_val;
    if (hand14.melds.empty()) {
        bool all_even = true;
        for (TileId t = 0; t < kSuitedTileCount; ++t) {
            if (hand14.counts[t] % 2 != 0) {
                all_even = false;
                break;
            }
        }
        if (all_even) {
            qidui_val.is_valid_win = true;
            qidui_val.is_qidui = true;
            qidui_val.is_qingyise = qingyise;
            qidui_val.roots = roots;
            qidui_val.fan = 2 + roots + (qingyise ? 2 : 0);
            qidui_val.multiplier = std::pow(2.0, std::min(qidui_val.fan, 5));
            qidui_val.summary = build_win_summary(qidui_val);
        }
    }

    // Path B: Standard 4 melds + 1 pair (pick highest-fan legal decomposition)
    SichuanWinValuation std_val;
    bool open_all_triplets = true;
    bool open_all_terminals = true;
    for (const auto& m : hand14.melds) {
        if (m.type == MeldType::Chi) open_all_triplets = false;
        if (!meld_has_terminal(m)) open_all_terminals = false;
    }

    BestStandardDecomp decomp;
    int melds_needed = 4 - hand14.meld_count();
    std::array<uint8_t, kSuitedTileCount> c{};
    for (TileId t = 0; t < kSuitedTileCount; ++t) c[t] = hand14.counts[t];

    for (int pair_t = 0; pair_t < kSuitedTileCount; ++pair_t) {
        if (c[pair_t] < 2) continue;
        c[pair_t] -= 2;
        int pr = (pair_t % 9) + 1;
        search_standard_melds(c, melds_needed, open_all_triplets,
                              open_all_terminals && is_terminal_rank(pr), decomp);
        c[pair_t] += 2;
    }

    if (decomp.found) {
        std_val.is_valid_win = true;
        std_val.is_qingyise = qingyise;
        std_val.is_duiduihu = decomp.best_duidui;
        std_val.is_jingoudiao = (hand14.meld_count() == 4);
        std_val.is_daiyaojiu = decomp.best_daiyaojiu;
        std_val.roots = roots;
        std_val.fan = (qingyise ? 2 : 0) + (std_val.is_duiduihu ? 1 : 0) +
                      (std_val.is_jingoudiao ? 1 : 0) + (std_val.is_daiyaojiu ? 2 : 0) + roots;
        std_val.multiplier = std::pow(2.0, std::min(std_val.fan, 5));
        std_val.summary = build_win_summary(std_val);
    }

    if (qidui_val.is_valid_win && (!std_val.is_valid_win || qidui_val.fan >= std_val.fan)) {
        return qidui_val;
    }
    return std_val;
}

SichuanValueProfile evaluate_sichuan_value_profile(
    const Hand& hand13,
    Suit void_suit,
    const UkeireSummary& ukeire,
    const TileSpace& space) {
    SichuanValueProfile prof;
    prof.roots = count_total_roots(hand13);

    // Case 1: Exact Tenpai — compute remaining-weighted average fan & multiplier across all waits
    if (ukeire.shanten == 0 && !ukeire.tiles.empty() && !hand_has_void_including_melds(hand13, void_suit)) {
        double weight_sum = 0.0;
        double fan_sum = 0.0;
        double mult_sum = 0.0;
        int best_fan = -1;
        SichuanWinValuation best_win;

        bool has_live_wait = false;
        for (const auto& w : ukeire.tiles) {
            if (w.remaining > 0) { has_live_wait = true; break; }
        }

        for (const auto& w : ukeire.tiles) {
            Hand h14 = hand13;
            h14.add(w.tile);
            auto val = evaluate_sichuan_win_fan(h14, void_suit);
            if (!val.is_valid_win) continue;

            double wt = has_live_wait ? static_cast<double>(w.remaining) : 1.0;
            if (wt <= 0.0) continue;

            weight_sum += wt;
            fan_sum += wt * static_cast<double>(val.fan);
            mult_sum += wt * val.multiplier;

            if (val.is_qingyise) prof.qingyise_route = true;
            if (val.is_qidui) prof.qidui_route = true;
            if (val.is_duiduihu) prof.duiduihu_route = true;
            if (val.fan > best_fan) {
                best_fan = val.fan;
                best_win = val;
            }
        }

        if (weight_sum > 0.0) {
            prof.expected_fan = fan_sum / weight_sum;
            prof.expected_multiplier = mult_sum / weight_sum;
            prof.max_fan = std::max(0, best_fan);

            std::string tag;
            if (best_win.is_qingyise && best_win.is_qidui) tag = best_win.roots > 0 ? "清龙七" : "清七对";
            else if (best_win.is_qingyise && best_win.is_duiduihu) tag = "清对";
            else if (best_win.is_qingyise) tag = "清一色";
            else if (best_win.is_qidui) tag = best_win.roots > 0 ? "龙七对" : "七对";
            else if (best_win.is_jingoudiao) tag = "金钩钓";
            else if (best_win.is_daiyaojiu) tag = "带幺九";
            else if (best_win.is_duiduihu) tag = "对对胡";
            else if (prof.roots > 0) tag = std::to_string(prof.roots) + "根";
            else if (best_win.roots > 0) tag = "有根";
            else tag = "平胡";

            prof.label = tag + " " + format_multiplier(prof.expected_multiplier);
            prof.detail = "听牌精确打点：最高 " + best_win.summary + "，按余张加权均倍 " +
                          format_multiplier(prof.expected_multiplier);
            return prof;
        }
    }

    // Case 2: Pre-tenpai — calibrated structural fan projection (roots + Qingyise + Qidui + Duiduihu)
    int dominant_suit_tiles = 0;
    for (int s = 0; s < 3; ++s) {
        Suit su = static_cast<Suit>(s);
        if (su == void_suit) continue;
        int cnt = hand13.count_suit(su);
        for (const auto& m : hand13.melds) {
            if (is_valid_tile(m.base_tile) && tile_suit(m.base_tile) == su) cnt += 3;
        }
        dominant_suit_tiles = std::max(dominant_suit_tiles, cnt);
    }

    int total_equiv = hand13.total_concealed() + hand13.meld_count() * 3;
    double qing_prob = 0.0;
    if (total_equiv > 0 && !hand_has_void_including_melds(hand13, void_suit)) {
        if (dominant_suit_tiles >= total_equiv) {
            qing_prob = 1.0;
            prof.qingyise_route = true;
        } else if (dominant_suit_tiles == total_equiv - 1 && ukeire.shanten <= 2) {
            qing_prob = 0.60;
            prof.qingyise_route = true;
        } else if (dominant_suit_tiles == total_equiv - 2 && ukeire.shanten <= 2) {
            qing_prob = 0.25;
            prof.qingyise_route = true;
        }
    }

    double qidui_prob = 0.0;
    if (hand13.melds.empty()) {
        auto sh = compute_shanten(hand13, space, void_suit, true, true);
        if (sh.seven_pairs <= sh.standard && sh.seven_pairs <= 2) {
            prof.qidui_route = true;
            qidui_prob = (sh.seven_pairs == 1) ? 0.72 : 0.40;
        }
    }

    double duidui_prob = 0.0;
    bool open_all_triplets = true;
    for (const auto& m : hand13.melds) {
        if (m.type == MeldType::Chi) open_all_triplets = false;
    }
    if (open_all_triplets) {
        int triplets = hand13.meld_count();
        int pairs = 0;
        for (TileId t = 0; t < kSuitedTileCount; ++t) {
            if (hand13.counts[t] >= 3) ++triplets;
            else if (hand13.counts[t] == 2) ++pairs;
        }
        if (triplets >= 3 && ukeire.shanten <= 2) {
            prof.duiduihu_route = true;
            duidui_prob = 0.68;
        } else if (triplets + pairs >= 5 && ukeire.shanten <= 2) {
            prof.duiduihu_route = true;
            duidui_prob = 0.36;
        }
    }

    double shape_fan = std::max(2.0 * qidui_prob, 1.0 * duidui_prob);
    prof.expected_fan = static_cast<double>(prof.roots) + 2.0 * qing_prob + shape_fan;
    prof.expected_multiplier = std::pow(2.0, std::min(prof.expected_fan, 5.0));
    prof.max_fan = prof.roots + (prof.qingyise_route ? 2 : 0) +
                   (prof.qidui_route ? 2 : (prof.duiduihu_route ? 1 : 0));

    std::string tag;
    if (prof.qingyise_route && qing_prob >= 0.99) tag = "清一色";
    else if (prof.qingyise_route) tag = "清一色向";
    else if (prof.qidui_route) tag = (prof.roots > 0) ? "龙七对向" : "七对向";
    else if (prof.duiduihu_route) tag = "对对向";
    else if (prof.roots > 0) tag = std::to_string(prof.roots) + "根";
    else tag = "平胡";

    prof.label = tag + " " + format_multiplier(prof.expected_multiplier);

    std::vector<std::string> dparts;
    if (prof.qingyise_route) dparts.push_back(qing_prob >= 0.99 ? "已纯清一色(+2番)" : "具备清一色转型潜力");
    if (prof.qidui_route) dparts.push_back(prof.roots > 0 ? "龙七对高番路线" : "暗七对路线");
    if (prof.duiduihu_route && !prof.qidui_route) dparts.push_back("对对胡路线");
    if (prof.roots > 0) dparts.push_back("已带 " + std::to_string(prof.roots) + " 根(+" + std::to_string(prof.roots) + "番)");
    if (dparts.empty()) {
        prof.detail = "标准平胡路线（1x），优先速度与好形进张";
    } else {
        for (size_t i = 0; i < dparts.size(); ++i) {
            if (i > 0) prof.detail += " · ";
            prof.detail += dparts[i];
        }
        prof.detail += "（预估 " + format_multiplier(prof.expected_multiplier) + "）";
    }
    return prof;
}

} // namespace mt
