#include "core/scenario_generator.hpp"

#include "core/shanten.hpp"
#include "core/ukeire.hpp"

#include <algorithm>
#include <array>
#include <numeric>
#include <string>

namespace mt {

ScenarioGenerator::ScenarioGenerator(uint32_t seed) : rng_(seed) {}

namespace {

std::array<Suit, 3> random_suit_perm(std::mt19937& rng) {
    std::array<Suit, 3> perm = {Suit::Wan, Suit::Tong, Suit::Tiao};
    std::shuffle(perm.begin(), perm.end(), rng);
    return perm;
}

// Replaces 'm','p','s' in a template string with permuted suits to keep drills fresh
Hand build_permuted_hand(const std::string& tmpl, const std::array<Suit, 3>& perm) {
    Hand h;
    std::vector<int> ranks;
    auto commit = [&](Suit s) {
        for (int r : ranks) h.add(make_tile(s, r));
        ranks.clear();
    };
    for (char ch : tmpl) {
        if (ch >= '1' && ch <= '9') ranks.push_back(ch - '0');
        else if (ch == 'm') commit(perm[0]);
        else if (ch == 'p') commit(perm[1]);
        else if (ch == 's') commit(perm[2]);
    }
    return h;
}

int pick_turn_for_filter(PhaseFilter pf, std::mt19937& rng) {
    switch (pf) {
        case PhaseFilter::Opening: return std::uniform_int_distribution<int>(2, 5)(rng);
        case PhaseFilter::Middle:  return std::uniform_int_distribution<int>(6, 11)(rng);
        case PhaseFilter::Late:    return std::uniform_int_distribution<int>(12, 15)(rng);
        case PhaseFilter::Any:
        default:                   return std::uniform_int_distribution<int>(4, 12)(rng);
    }
}

void init_opponent_shells(TableScenario& sc) {
    sc.opponents[0].seat = 1; sc.opponents[0].name = "下家";
    sc.opponents[1].seat = 2; sc.opponents[1].name = "对家";
    sc.opponents[2].seat = 3; sc.opponents[2].name = "上家";
}

} // namespace

TileId ScenarioGenerator::pick_from_pool(std::array<uint8_t, kMaxTileTypes>& pool, Suit preferred_suit) {
    std::vector<TileId> candidates;
    for (TileId t = 0; t < kSuitedTileCount; ++t) {
        if (pool[t] == 0) continue;
        if (preferred_suit != Suit::None && tile_suit(t) != preferred_suit) continue;
        candidates.push_back(t);
    }
    if (candidates.empty() && preferred_suit != Suit::None) {
        return pick_from_pool(pool, Suit::None);
    }
    if (candidates.empty()) return kInvalidTile;
    TileId picked = candidates[std::uniform_int_distribution<size_t>(0, candidates.size() - 1)(rng_)];
    pool[picked]--;
    return picked;
}

void ScenarioGenerator::populate_realistic_context(
    TableScenario& sc,
    const TileSpace& space,
    int target_turn,
    bool inject_strong_threat) {
    init_opponent_shells(sc);
    sc.turn = target_turn;
    sc.phase = turn_to_phase(target_turn);
    sc.self_discards.clear();

    // Remaining tile pool after removing self_hand
    std::array<uint8_t, kMaxTileTypes> pool{};
    for (TileId t = 0; t < kSuitedTileCount; ++t) {
        if (!space.allows(t)) continue;
        pool[t] = static_cast<uint8_t>(std::max(0, 4 - static_cast<int>(sc.self_hand.counts[t])));
    }
    for (const auto& m : sc.self_hand.melds) {
        int n = (m.type == MeldType::Peng) ? 3 : 4;
        pool[m.base_tile] = static_cast<uint8_t>(std::max(0, static_cast<int>(pool[m.base_tile]) - n));
    }

    // Assign opponent void suits (only when scenario uses void suit, e.g. Sichuan)
    bool use_void = (sc.self_void_suit != Suit::None);
    std::array<Suit, 3> all_suits = {Suit::Wan, Suit::Tong, Suit::Tiao};
    for (int i = 0; i < 3; ++i) {
        sc.opponents[i].discards.clear();
        sc.opponents[i].melds.clear();
        sc.opponents[i].already_won = false;
        sc.opponents[i].void_cleared_turn = 0;
        sc.opponents[i].void_suit = use_void ? all_suits[std::uniform_int_distribution<int>(0, 2)(rng_)] : Suit::None;
    }

    // Self discards: clear void suit first in turns 1..3 when using void suit, otherwise any suit
    int self_void_discards = use_void ? std::min(target_turn - 1, std::uniform_int_distribution<int>(2, 4)(rng_)) : 0;
    for (int t = 1; t < target_turn; ++t) {
        Suit s = (use_void && t <= self_void_discards) ? sc.self_void_suit : Suit::None;
        TileId tile = pick_from_pool(pool, s);
        bool tsumogiri = (t > self_void_discards && std::uniform_int_distribution<int>(0, 9)(rng_) < 4);
        if (is_valid_tile(tile)) sc.self_discards.push_back({tile, t, tsumogiri});
    }

    int threat_seat = inject_strong_threat ? std::uniform_int_distribution<int>(0, 2)(rng_) : -1;

    for (int i = 0; i < 3; ++i) {
        auto& opp = sc.opponents[i];
        bool is_early_void = use_void && ((i == threat_seat) ||
                             (target_turn >= 5 && std::uniform_int_distribution<int>(0, 4)(rng_) == 0));
        int clear_turn = !use_void ? 0
                       : (is_early_void ? std::uniform_int_distribution<int>(1, 3)(rng_)
                                        : std::uniform_int_distribution<int>(4, 6)(rng_));
        Suit danger_suit = Suit::None;

        if (i == threat_seat) {
            // Make sure opponent threatens one of our active suits so defense decision truly matters!
            std::vector<Suit> active_suits;
            for (Suit su : all_suits) {
                if (su != sc.self_void_suit) active_suits.push_back(su);
            }
            danger_suit = active_suits[std::uniform_int_distribution<size_t>(0, active_suits.size() - 1)(rng_)];
            if (use_void) {
                for (Suit su : all_suits) {
                    if (su != danger_suit) {
                        opp.void_suit = su;
                        break;
                    }
                }
            }
            // Add 2 peng melds in danger_suit if mid/late phase
            if (target_turn >= 7 && danger_suit != Suit::None) {
                int added = 0;
                for (int r = 1; r <= 9 && added < 2; ++r) {
                    TileId cand = make_tile(danger_suit, r);
                    if (is_valid_tile(cand) && pool[cand] >= 3) {
                        pool[cand] -= 3;
                        opp.melds.push_back({MeldType::Peng, cand, (i + 1) % 4});
                        added++;
                    }
                }
            }
        }

        // Decide realistic hand-cut vs tsumogiri rhythm for this opponent
        bool simulate_tenpai_streak = (i == threat_seat && target_turn >= 8);
        bool simulate_sudden_tedashi = (simulate_tenpai_streak && target_turn >= 10 &&
                                        std::uniform_int_distribution<int>(0, 1)(rng_) == 1);

        for (int t = 1; t < target_turn; ++t) {
            Suit pick_s = Suit::None;
            if (use_void && t <= clear_turn) {
                pick_s = opp.void_suit;
            } else if (danger_suit != Suit::None) {
                // Avoid discarding danger_suit to simulate hoarding/qingyise
                for (Suit su : all_suits) {
                    if (su != danger_suit && su != opp.void_suit) {
                        pick_s = su;
                        break;
                    }
                }
            } else {
                // Pick any non-void suit
                std::vector<Suit> non_void;
                for (Suit su : all_suits) if (su != opp.void_suit) non_void.push_back(su);
                pick_s = non_void[std::uniform_int_distribution<size_t>(0, non_void.size() - 1)(rng_)];
            }
            TileId tile = pick_from_pool(pool, pick_s);
            bool tsumogiri = false;
            if (simulate_tenpai_streak && t >= target_turn - 3 && t > clear_turn) {
                tsumogiri = !(simulate_sudden_tedashi && t == target_turn - 1);
            } else if (t > clear_turn) {
                int chance = (t >= 9) ? 4 : 2;
                tsumogiri = (std::uniform_int_distribution<int>(0, 9)(rng_) < chance);
            }
            if (is_valid_tile(tile)) opp.discards.push_back({tile, t, tsumogiri});
        }
        if (use_void && is_early_void && target_turn > clear_turn) {
            opp.void_cleared_turn = clear_turn;
        }
    }

    sc.rebuild_visible_pool(space);
    analyze_opponents(sc);
}

TableScenario ScenarioGenerator::generate(const IRuleset& ruleset, const GenerateOptions& opts) {
    if (opts.seed.has_value()) {
        rng_.seed(*opts.seed);
    }
    ++seq_counter_;

    switch (opts.mode) {
        case DrillMode::Dingque:          return generate_dingque(ruleset);
        case DrillMode::SwapThree:        return generate_swap_three(ruleset);
        case DrillMode::KoujueChaidada:   return generate_koujue_chaidada(ruleset, opts);
        case DrillMode::MustKnowShapes:   return generate_must_know_shapes(ruleset, opts);
        case DrillMode::TenpaiSpeed:      return generate_tenpai_speed(ruleset);
        case DrillMode::XuanjiaoDefense:  return generate_xuanjiao_defense(ruleset, opts);
        case DrillMode::PengGangDecision: return generate_peng_gang_decision(ruleset, opts);
        case DrillMode::EndgameChajiao:   return generate_endgame_chajiao(ruleset, opts);
        case DrillMode::RandomMatch:
        default:                          return generate_random_match(ruleset, opts);
    }
}

TableScenario ScenarioGenerator::generate_random_match(const IRuleset& ruleset, const GenerateOptions& opts) {
    auto space = ruleset.tile_space();
    int target_turn = pick_turn_for_filter(opts.phase_filter, rng_);

    for (int attempt = 0; attempt < 20; ++attempt) {
        // Build & shuffle 108-tile wall
        std::vector<TileId> wall;
        wall.reserve(108);
        for (TileId t = 0; t < kSuitedTileCount; ++t) {
            if (!space.allows(t)) continue;
            for (int k = 0; k < 4; ++k) wall.push_back(t);
        }
        std::shuffle(wall.begin(), wall.end(), rng_);
        size_t cursor = 0;
        auto draw = [&]() -> TileId {
            return (cursor < wall.size()) ? wall[cursor++] : kInvalidTile;
        };

        std::array<Hand, 4> hands;
        for (int p = 0; p < 4; ++p) {
            for (int k = 0; k < 13; ++k) hands[p].add(draw());
        }

        std::array<Suit, 4> voids{Suit::None, Suit::None, Suit::None, Suit::None};
        if (ruleset.requires_void_suit()) {
            for (int p = 0; p < 4; ++p) {
                voids[p] = ruleset.evaluate_dingque(hands[p]).recommended_void;
            }
        }

        TableScenario sc;
        sc.id = "rand_" + std::to_string(seq_counter_);
        sc.ruleset_id = ruleset.id();
        sc.mode = DrillMode::RandomMatch;
        sc.title = "随机实战何切";
        sc.prompt_hint = ruleset.requires_void_suit()
            ? "结合巡目、四家牌河与缺门信息，选择下一张最佳出牌"
            : "结合巡目、四家牌河与手切/摸切信号，选择下一张最佳出牌";
        sc.self_void_suit = voids[0];
        init_opponent_shells(sc);
        for (int i = 0; i < 3; ++i) sc.opponents[i].void_suit = voids[i + 1];

        // Simulate target_turn - 1 full rounds
        auto choose_simple_discard = [&](Hand& h, Suit v) -> TileId {
            // Clear void suit first (middle void tiles first) when void suit is active
            if (v != Suit::None && h.has_suit(v)) {
                TileId best_v = kInvalidTile;
                int best_score = -100;
                for (int r = 1; r <= 9; ++r) {
                    TileId t = make_tile(v, r);
                    if (h.counts[t] > 0) {
                        int score = 10 - std::abs(r - 5);
                        if (score > best_score) { best_score = score; best_v = t; }
                    }
                }
                return best_v;
            }
            // Otherwise pick tile minimizing shanten / maximizing crude adjacency
            int best_sh = 99;
            TileId best_d = kInvalidTile;
            int best_tie = -999;
            for (TileId t = 0; t < kSuitedTileCount; ++t) {
                if (h.counts[t] == 0) continue;
                h.counts[t]--;
                auto sh = compute_shanten(h, space, v, ruleset.allow_seven_pairs(), ruleset.allow_four_as_two_pairs());
                h.counts[t]++;
                int r = tile_rank(t);
                int tie = std::abs(r - 5) * 4 - static_cast<int>(h.counts[t]) * 3;
                if (sh.overall < best_sh || (sh.overall == best_sh && tie > best_tie)) {
                    best_sh = sh.overall;
                    best_tie = tie;
                    best_d = t;
                }
            }
            return best_d;
        };

        std::array<int, 3> last_void_turn{0, 0, 0};
        for (int turn = 1; turn < target_turn; ++turn) {
            for (int p = 0; p < 4; ++p) {
                TileId d_in = draw();
                if (!is_valid_tile(d_in)) break;
                hands[p].add(d_in);
                TileId d_out = choose_simple_discard(hands[p], voids[p]);
                if (!is_valid_tile(d_out)) d_out = d_in;
                bool tsumogiri = (d_out == d_in);
                hands[p].remove(d_out);
                if (p == 0) {
                    sc.self_discards.push_back({d_out, turn, tsumogiri});
                } else {
                    sc.opponents[p - 1].discards.push_back({d_out, turn, tsumogiri});
                    if (tile_suit(d_out) == voids[p]) last_void_turn[p - 1] = turn;
                }
            }
        }
        for (int i = 0; i < 3; ++i) {
            if (voids[i + 1] != Suit::None && !hands[i + 1].has_suit(voids[i + 1]) &&
                last_void_turn[i] >= 1 && last_void_turn[i] <= 3) {
                sc.opponents[i].void_cleared_turn = last_void_turn[i];
            }
        }

        // Draw 14th tile for self
        TileId drawn = draw();
        if (!is_valid_tile(drawn)) continue;
        hands[0].add(drawn);
        hands[0].drawn_tile = drawn;

        // Skip already-won 14-tile hands so player has an actual discard decision
        auto sh14 = compute_shanten(hands[0], space, voids[0], ruleset.allow_seven_pairs(),
                                    ruleset.allow_four_as_two_pairs());
        if (sh14.overall < 0) continue;

        sc.self_hand = hands[0];
        sc.turn = target_turn;
        sc.phase = turn_to_phase(target_turn);
        sc.rebuild_visible_pool(space);
        analyze_opponents(sc);

        if (opts.force_defense_threat && sc.all_threats.empty()) {
            populate_realistic_context(sc, space, std::max(7, target_turn), true);
        }
        return sc;
    }

    // Fallback: deterministic structured hand
    return generate_koujue_chaidada(ruleset, opts);
}

TableScenario ScenarioGenerator::generate_dingque(const IRuleset& ruleset) {
    auto space = ruleset.tile_space();
    TableScenario sc;
    sc.id = "dingque_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::Dingque;
    sc.title = "定缺专项";
    sc.prompt_hint = "评估三门张数、成型面子与搭子联络度，选择开局最合理的定缺花色";
    sc.turn = 1;
    sc.phase = RoundPhase::Opening;
    sc.self_void_suit = Suit::None;
    init_opponent_shells(sc);

    // Pick a hand where at least 2 suits are within 2 tiles so decision is instructive
    for (int attempt = 0; attempt < 40; ++attempt) {
        std::vector<TileId> wall;
        for (TileId t = 0; t < kSuitedTileCount; ++t) {
            for (int k = 0; k < 4; ++k) wall.push_back(t);
        }
        std::shuffle(wall.begin(), wall.end(), rng_);
        Hand h;
        for (int k = 0; k < 13; ++k) h.add(wall[k]);
        int c0 = h.count_suit(Suit::Wan);
        int c1 = h.count_suit(Suit::Tong);
        int c2 = h.count_suit(Suit::Tiao);
        int mn = std::min({c0, c1, c2});
        int mx = std::max({c0, c1, c2});
        if (mn >= 2 && mx <= 7) {
            sc.self_hand = h;
            break;
        }
    }
    if (sc.self_hand.total_concealed() == 0) {
        auto perm = random_suit_perm(rng_);
        sc.self_hand = build_permuted_hand("23456m 4565p 1389s", perm);
    }

    sc.rebuild_visible_pool(space);
    return sc;
}

TableScenario ScenarioGenerator::generate_koujue_chaidada(const IRuleset& ruleset, const GenerateOptions& opts) {
    // Curated templates covering 六搭不拆三、有将打边肚/无将打大肚、三对拆对、一四七、先拆边后拆卡
    // Always 14 tiles across perm[0] and perm[1] (void = perm[2])
    static const std::vector<std::pair<std::string, std::string>> kTemplates = {
        {"233m 45m 78m 12p 56p 77p 9p", "六搭不拆三 · 中对搭 vs 边搭"},
        {"344m 67m 89m 23p 55p 78p 9p", "六搭不拆三 · 两对保留中对搭"},
        {"123m 4456m 23p 56p 88p 1p",   "有将打边肚 · 靠搭留好形"},
        {"123m 3445m 456p 78p 2p 9p",   "无将打大肚 · 靠对快速做将"},
        {"22m 456m 77m 34p 67p 88p 1p", "三对拆对 · 保持顺子进张效率"},
        {"147m 345m 23p 56p 88p 12p",   "一四七打一与先拆边后拆卡"},
        {"233m 56m 78m 24p 56p 88p 9p", "六搭不拆三与嵌搭取舍"},
        {"22m 44m 66m 88m 23p 55p 79p", "五对摸一 · 七对与碰碰胡分水岭"}
    };

    auto perm = random_suit_perm(rng_);
    const auto& pick = kTemplates[std::uniform_int_distribution<size_t>(0, kTemplates.size() - 1)(rng_)];

    TableScenario sc;
    sc.id = "koujue_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::KoujueChaidada;
    sc.title = "口诀拆搭 · " + pick.second;
    sc.prompt_hint = "运用《麻将口诀》拆搭原则，选择效率最高的一张出牌";
    sc.self_void_suit = ruleset.requires_void_suit() ? perm[2] : Suit::None;
    sc.self_hand = build_permuted_hand(pick.first, perm);
    auto sorted = sc.self_hand.to_sorted_tiles();
    if (!sorted.empty()) {
        sc.self_hand.drawn_tile = sorted[std::uniform_int_distribution<size_t>(0, sorted.size() - 1)(rng_)];
    }

    int turn = pick_turn_for_filter(opts.phase_filter == PhaseFilter::Any ? PhaseFilter::Opening : opts.phase_filter, rng_);
    populate_realistic_context(sc, ruleset.tile_space(), std::max(4, turn), opts.force_defense_threat);
    return sc;
}

TableScenario ScenarioGenerator::generate_must_know_shapes(const IRuleset& ruleset, const GenerateOptions& opts) {
    // 14-tile hands built around 麻将必须记牌型.md (四人抬轿 / 七人抬轿 / 强靠对 / 顺子传递)
    static const std::vector<std::pair<std::string, std::string>> kTemplates = {
        {"123m 456m 789p 45p 78m 1p",   "标准四人抬轿（双面+双面 8门28张）"},
        {"123m 456m 789p 45p 79m 2p",   "卡搭型四人抬轿（双面+卡搭）"},
        {"123p 34567m 78p 222m 9p",     "标准七人抬轿（五连+双面）"},
        {"123p 34456m 78p 456p 9p",     "七人抬轿（中1112+双面）"},
        {"123p 6667m 78p 2p 456p 9p",   "无将型七人抬轿（暗刻带单+双面）"},
        {"23345667m 456p 78p 1p",       "强靠对结构（双大肚 6门18张）"},
        {"123p 2223345m 567p 9p",       "强靠对结构（暗刻+边肚 4门13张）"},
        {"123p 112334m 456p 89p",       "顺子传递与1212结构"}
    };

    auto perm = random_suit_perm(rng_);
    const auto& pick = kTemplates[std::uniform_int_distribution<size_t>(0, kTemplates.size() - 1)(rng_)];

    TableScenario sc;
    sc.id = "shapes_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::MustKnowShapes;
    sc.title = "必记牌型 · " + pick.second;
    sc.prompt_hint = "识别《麻将必须记牌型》中的高效组合，切出多余杂牌保留最强结构";
    sc.self_void_suit = ruleset.requires_void_suit() ? perm[2] : Suit::None;
    sc.self_hand = build_permuted_hand(pick.first, perm);
    // Ensure exactly 14 tiles
    auto sorted = sc.self_hand.to_sorted_tiles();
    if (!sorted.empty()) sc.self_hand.drawn_tile = sorted.back();

    int turn = pick_turn_for_filter(opts.phase_filter == PhaseFilter::Any ? PhaseFilter::Middle : opts.phase_filter, rng_);
    populate_realistic_context(sc, ruleset.tile_space(), turn, opts.force_defense_threat);
    return sc;
}

TableScenario ScenarioGenerator::generate_tenpai_speed(const IRuleset& ruleset) {
    // 13-tile tenpai puzzles grounded in 00 听牌牌型.md + common/02_复合形与多面听速查.md
    static const std::vector<std::pair<std::string, std::string>> kTenpaiTemplates = {
        {"456p 789p 123p 3334m",     "暗刻+单张（听 3 门）"},
        {"456p 789p 123p 3335m",     "暗刻+跳张（听 2 门）"},
        {"456p 789p 123p 4567m",     "四连牌型（听两头）"},
        {"234p 678p 34567m 88p",     "五连牌型（听筋线 3 门）"},
        {"234p 678p 1234567m",       "七连牌型（听筋线 3 门）"},
        {"234p 678p 2223345m",       "复合听牌 · 暗刻+边肚（听 4 门 13 张）"},
        {"234p 678p 2223445m",       "复合听牌 · 暗刻+大肚（听 3 门 9 张）"},
        {"234p 678p 2223456m",       "复合听牌 · 暗刻+四连（听 5 门 17 张）"},
        {"234p 678p 2223444m",       "复合听牌 · 双暗刻夹单（听 5 门 13 张）"},
        {"234p 678p 3455567m",       "复合听牌 · 中暗刻对称（听 3 门 9 张）"},
        {"234p 678p 1234456m",       "复合听牌 · 4连+顺子（听 3 门 9 张）"},
        {"1112345678999m",           "清一色终极 · 纯正九莲（听 9 门）"}
    };

    auto perm = random_suit_perm(rng_);
    const auto& pick = kTenpaiTemplates[std::uniform_int_distribution<size_t>(0, kTenpaiTemplates.size() - 1)(rng_)];

    TableScenario sc;
    sc.id = "tenpai_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::TenpaiSpeed;
    sc.title = "听牌速算 · " + pick.second;
    sc.prompt_hint = "请在下方选牌板中多选出该手牌的全部有效听牌，选完点击提交";
    sc.self_void_suit = ruleset.requires_void_suit() ? perm[2] : Suit::None;
    sc.self_hand = build_permuted_hand(pick.first, perm);
    sc.self_hand.drawn_tile = kInvalidTile;
    sc.turn = 8;
    sc.phase = RoundPhase::Middle;
    init_opponent_shells(sc);
    for (int i = 0; i < 3; ++i) {
        sc.opponents[i].void_suit = ruleset.requires_void_suit() ? perm[(i + 1) % 3] : Suit::None;
    }
    sc.rebuild_visible_pool(ruleset.tile_space());
    return sc;
}

TableScenario ScenarioGenerator::generate_xuanjiao_defense(const IRuleset& ruleset, const GenerateOptions& opts) {
    // Mid/late game scenarios with active high-severity threats (天缺 + 清一色/对对胡)
    static const std::vector<std::pair<std::string, std::string>> kDefenseTemplates = {
        {"123p 456p 34m 778m 11p 5m",   "两对半选叫 + 对手大番盯防"},
        {"123p 456p 789p 45m 78m 6p",   "四人抬轿进攻 vs 尾盘防点炮"},
        {"234p 567p 88p 34m 56m 9p 1m", "中盘控牌与单调/双面取舍"},
        {"11p 456p 789p 234m 5m 8m 9p", "单调将选叫（边熟 vs 中生）"},
        {"222p 456p 34m 67m 88m 5p 1m", "对手天缺警戒下的攻守平衡"}
    };

    auto perm = random_suit_perm(rng_);
    const auto& pick = kDefenseTemplates[std::uniform_int_distribution<size_t>(0, kDefenseTemplates.size() - 1)(rng_)];

    TableScenario sc;
    sc.id = "defense_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::XuanjiaoDefense;
    sc.title = (ruleset.requires_void_suit() ? "选叫与盯防 · " : "选叫与防守 · ") + pick.second;
    sc.prompt_hint = ruleset.requires_void_suit()
        ? "注意观察对手天缺与副露大番趋势，在中尾盘做好攻守与选叫权衡"
        : "注意观察对手副露大番与摸切/手切信号，在中尾盘做好攻守与选叫权衡";
    sc.self_void_suit = ruleset.requires_void_suit() ? perm[2] : Suit::None;
    sc.self_hand = build_permuted_hand(pick.first, perm);
    auto sorted = sc.self_hand.to_sorted_tiles();
    if (!sorted.empty()) sc.self_hand.drawn_tile = sorted.back();

    int turn = (opts.phase_filter == PhaseFilter::Late)
                   ? std::uniform_int_distribution<int>(12, 15)(rng_)
                   : std::uniform_int_distribution<int>(8, 13)(rng_);
    populate_realistic_context(sc, ruleset.tile_space(), turn, true);
    return sc;
}

TableScenario ScenarioGenerator::generate_swap_three(const IRuleset& ruleset) {
    // Mix of curated instructive Sichuan Swap-3 patterns (60%) and fresh random 13-tile hands (40%)
    static const std::vector<std::pair<std::string, std::string>> kSwapTemplates = {
        {"345m 678m 1489p 225s",   "弱门去边孤张 · 留对子与主力骨架"},
        {"123m 456m 1389p 456s",   "防白送中张连顺 · 优换孤散花色"},
        {"11234567m 45p 189s",     "清一色主架保护 · 清空弱门抢天缺"},
        {"22m 55m 88p 33p 77s 189s", "多对子七对路线 · 留对换孤边"},
        {"234m 67m 456p 89p 149s", "三张弱门清空 · 一步抢占天缺优势"}
    };

    TableScenario sc;
    sc.id = "swap3_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::SwapThree;
    sc.turn = 1;
    sc.phase = RoundPhase::Opening;
    sc.self_void_suit = Suit::None;
    sc.prompt_hint = "请选择 3 张【同花色】手牌换出（留整舍零、防送连顺、优先清空弱门）";

    bool use_curated = (std::uniform_int_distribution<int>(0, 9)(rng_) < 6);
    if (use_curated) {
        auto perm = random_suit_perm(rng_);
        const auto& pick = kSwapTemplates[std::uniform_int_distribution<size_t>(0, kSwapTemplates.size() - 1)(rng_)];
        sc.title = "换三张专项 · " + pick.second;
        sc.self_hand = build_permuted_hand(pick.first, perm);
    } else {
        sc.title = "换三张专项 · 随机起手 13 张";
        auto space = ruleset.tile_space();
        for (int attempt = 0; attempt < 25; ++attempt) {
            std::vector<TileId> wall;
            wall.reserve(108);
            for (TileId t = 0; t < kSuitedTileCount; ++t) {
                if (!space.allows(t)) continue;
                for (int k = 0; k < 4; ++k) wall.push_back(t);
            }
            std::shuffle(wall.begin(), wall.end(), rng_);
            Hand h;
            for (int i = 0; i < 13; ++i) h.add(wall[i]);
            int eligible_suits = 0;
            for (int s = 0; s < 3; ++s) {
                if (h.count_suit(static_cast<Suit>(s)) >= 3) ++eligible_suits;
            }
            if (eligible_suits >= 2) {
                sc.self_hand = h;
                break;
            }
        }
    }

    sc.self_hand.drawn_tile = kInvalidTile;
    init_opponent_shells(sc);
    sc.rebuild_visible_pool(ruleset.tile_space());
    return sc;
}

TableScenario ScenarioGenerator::generate_peng_gang_decision(const IRuleset& ruleset, const GenerateOptions& opts) {
    struct PengGangCase {
        std::string hand_tmpl;       // Concealed hand template using m/p/s (void suit = perm[2])
        int open_peng_suit_idx;      // -1 if none, else 0(m)/1(p)
        int open_peng_rank;          // 1..9 if open_peng_suit_idx >= 0
        int target_suit_idx;         // 0(m) or 1(p)
        int target_rank;             // 1..9
        int from_seat;               // 0=自摸, 1=下家, 2=对家, 3=上家
        std::vector<MeldAction> actions;
        int min_turn;
        int max_turn;
        bool inject_danger_on_target_suit;
        std::string subtitle;
        std::string hint;
    };

    static const std::vector<PengGangCase> kCases = {
        {
            "234m 567m 88p 34p 66m 9p", -1, 0, 0, 6, 1,
            {MeldAction::Pass, MeldAction::Peng}, 6, 10, false,
            "碰牌直接听双面", "下家打出关键张，判断是立刻碰牌听牌还是门清摸打"
        },
        {
            "123m 55m 88m 22p 56p 88p", -1, 0, 0, 5, 3,
            {MeldAction::Pass, MeldAction::Peng}, 5, 9, false,
            "四对碰牌抢节奏", "手牌多对且上家打出对子张，权衡碰牌提速与门清弹性"
        },
        {
            "123m 67m 3445p 678p 9m", -1, 0, 1, 4, 3,
            {MeldAction::Pass, MeldAction::Peng}, 4, 8, false,
            "大肚唯一将眼 · 谨防乱碰", "注意观察唯一将眼与大肚复合形，判断这张牌该不该碰"
        },
        {
            "22m 44m 6666m 11p 55p 8p 9p", -1, 0, 0, 6, 0,
            {MeldAction::Pass, MeldAction::ConcealedGang}, 6, 11, false,
            "龙七对路线 · 暗杠陷阱", "刚摸入第 4 张同牌，权衡开暗杠下雨与保留龙七对带根"
        },
        {
            "1111m 345m 78m 234p 66p", -1, 0, 0, 1, 0,
            {MeldAction::Pass, MeldAction::ConcealedGang}, 4, 8, false,
            "孤立暗刻 · 安全暗杠下雨", "听牌/一进听阶段摸入第 4 张边刻，判断是否开暗杠下雨"
        },
        {
            "234m 678m 34p 88p 5p", 1, 5, 1, 5, 0,
            {MeldAction::Pass, MeldAction::AddedGang}, 11, 14, true,
            "尾盘面下补杠 · 防抢杠胡", "对手已呈高危听牌/大番态势，摸入碰牌第 4 张是否补杠？"
        },
        {
            "234m 56m 234p 77p 9m", 0, 9, 0, 9, 0,
            {MeldAction::Pass, MeldAction::AddedGang}, 3, 6, false,
            "序盘边张补杠刮风", "序盘局势平稳，刚摸入已碰边张第 4 张，判断是否补杠刮风"
        },
        {
            "999m 234m 56m 345p 77p", -1, 0, 0, 9, 1,
            {MeldAction::Pass, MeldAction::Peng, MeldAction::ExposedGang}, 4, 8, false,
            "过 / 碰 / 直杠三选一", "手握边张暗刻且下家打出第 4 张，在过、碰、直杠间做出最佳抉择"
        },
        {
            "45556p 234m 678m 88m", -1, 0, 1, 5, 2,
            {MeldAction::Pass, MeldAction::Peng, MeldAction::ExposedGang}, 10, 14, true,
            "中张顺刻 · 高危直杠权衡", "对家打出中张第 4 张，注意顺子结构与场上大番防杠上炮风险"
        }
    };

    // Filter by phase_filter / force_defense_threat and ruleset capabilities (skip 龙七对 case when 4!=2 pairs)
    std::vector<size_t> pool_idx;
    for (size_t i = 0; i < kCases.size(); ++i) {
        if (i == 3 && !ruleset.allow_four_as_two_pairs()) continue;
        bool match = true;
        if (opts.force_defense_threat && !kCases[i].inject_danger_on_target_suit) match = false;
        if (opts.phase_filter == PhaseFilter::Opening && kCases[i].min_turn > 5) match = false;
        if (opts.phase_filter == PhaseFilter::Late && kCases[i].max_turn < 11) match = false;
        if (match) pool_idx.push_back(i);
    }
    if (pool_idx.empty()) {
        for (size_t i = 0; i < kCases.size(); ++i) {
            if (i == 3 && !ruleset.allow_four_as_two_pairs()) continue;
            pool_idx.push_back(i);
        }
    }

    const auto& cs = kCases[pool_idx[std::uniform_int_distribution<size_t>(0, pool_idx.size() - 1)(rng_)]];
    auto perm = random_suit_perm(rng_);

    TableScenario sc;
    sc.id = "pg_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::PengGangDecision;
    sc.title = "碰杠抉择 · " + cs.subtitle;
    sc.prompt_hint = cs.hint;
    sc.self_void_suit = ruleset.requires_void_suit() ? perm[2] : Suit::None;
    sc.self_hand = build_permuted_hand(cs.hand_tmpl, perm);

    if (cs.open_peng_suit_idx >= 0) {
        TileId pt = make_tile(perm[cs.open_peng_suit_idx], cs.open_peng_rank);
        sc.self_hand.melds.push_back({MeldType::Peng, pt, 3});
    }

    TileId target = make_tile(perm[cs.target_suit_idx], cs.target_rank);
    sc.meld_opportunity.target_tile = target;
    sc.meld_opportunity.from_seat = cs.from_seat;
    sc.meld_opportunity.legal_actions = cs.actions;
    sc.self_hand.drawn_tile = (cs.from_seat == 0) ? target : kInvalidTile;

    int turn = std::uniform_int_distribution<int>(cs.min_turn, cs.max_turn)(rng_);
    populate_realistic_context(sc, ruleset.tile_space(), turn, cs.inject_danger_on_target_suit || opts.force_defense_threat);

    // If this scenario tests high-danger robbing-kong / gang-on-cannon on target suit, align opponent threat suit!
    if (cs.inject_danger_on_target_suit) {
        Suit danger_suit = tile_suit(target);
        auto& opp = sc.opponents[1]; // 对家
        if (ruleset.requires_void_suit()) {
            opp.void_suit = (danger_suit == perm[0]) ? perm[2] : perm[0];
            opp.void_cleared_turn = 2;
        } else {
            opp.void_suit = Suit::None;
            opp.void_cleared_turn = 0;
        }
        opp.melds.clear();
        // Two open Peng melds in danger_suit (distinct from target rank)
        int r1 = (cs.target_rank <= 3) ? 7 : 2;
        int r2 = (cs.target_rank >= 7) ? 3 : 8;
        opp.melds.push_back({MeldType::Peng, make_tile(danger_suit, r1), 1});
        opp.melds.push_back({MeldType::Peng, make_tile(danger_suit, r2), 3});
        // Remove target from rivers so target stays a genuinely dangerous live tile!
        for (auto& o : sc.opponents) {
            o.discards.erase(
                std::remove_if(o.discards.begin(), o.discards.end(), [&](const TimedDiscard& d) { return d.tile == target; }),
                o.discards.end());
        }
        sc.self_discards.erase(
            std::remove_if(sc.self_discards.begin(), sc.self_discards.end(), [&](const TimedDiscard& d) { return d.tile == target; }),
            sc.self_discards.end());
        sc.rebuild_visible_pool(ruleset.tile_space());
        analyze_opponents(sc);
    }

    return sc;
}

TableScenario ScenarioGenerator::generate_endgame_chajiao(const IRuleset& ruleset, const GenerateOptions& opts) {
    (void)opts;
    auto space = ruleset.tile_space();
    auto perm = random_suit_perm(rng_);
    Suit s0 = perm[0]; // Primary suit 'm'
    Suit s1 = perm[1]; // Secondary suit 'p'
    Suit sv = perm[2]; // Self void suit 's'

    int variant = std::uniform_int_distribution<int>(0, 5)(rng_);

    TableScenario sc;
    sc.id = "endgame_" + std::to_string(seq_counter_);
    sc.ruleset_id = ruleset.id();
    sc.mode = DrillMode::EndgameChajiao;
    sc.self_void_suit = sv;
    init_opponent_shells(sc);

    // Helper to build physically valid late-game rivers targeting a desired remaining wall count
    auto fill_endgame_rivers = [&](int target_wall,
                                   const std::vector<TileId>& forbidden_river_tiles,
                                   const std::vector<TileId>& guaranteed_genbutsu_tiles,
                                   int tenpai_opp_mask,
                                   bool sudden_tedashi_opp0) {
        std::array<uint8_t, kMaxTileTypes> pool{};
        for (TileId t = 0; t < kSuitedTileCount; ++t) {
            if (!space.allows(t)) continue;
            pool[t] = static_cast<uint8_t>(std::max(0, 4 - static_cast<int>(sc.self_hand.counts[t])));
        }
        auto deduct_meld = [&](const Meld& m) {
            int n = (m.type == MeldType::Peng) ? 3 : 4;
            pool[m.base_tile] = static_cast<uint8_t>(std::max(0, static_cast<int>(pool[m.base_tile]) - n));
        };
        for (const auto& m : sc.self_hand.melds) deduct_meld(m);
        for (const auto& o : sc.opponents) {
            for (const auto& m : o.melds) deduct_meld(m);
        }
        for (TileId f : forbidden_river_tiles) {
            if (is_valid_tile(f)) pool[f] = 0;
        }

        // Seed guaranteed genbutsu tiles into every active high-threat opponent's river first
        for (TileId g : guaranteed_genbutsu_tiles) {
            if (!is_valid_tile(g)) continue;
            for (int i = 0; i < 3; ++i) {
                if (sc.opponents[i].void_suit == tile_suit(g)) continue;
                if (pool[g] > 0) {
                    pool[g]--;
                    sc.opponents[i].discards.push_back({g, 4 + i, false});
                }
            }
        }

        // Compute how many total river tiles we need so wall_remaining hits target_wall cleanly
        sc.rebuild_visible_pool(space);
        int needed = std::max(0, sc.visible_pool.wall_remaining - target_wall);
        int per_player_base = needed / 4;
        int extra = needed % 4;

        auto pick_for_opp = [&](int opp_idx, int turn_num, bool is_tsumo) {
            Suit pref = (turn_num <= 2) ? sc.opponents[opp_idx].void_suit : Suit::None;
            // Avoid discarding opponent's own meld suit if they have 2+ melds in that suit
            Suit avoid_suit = Suit::None;
            if (sc.opponents[opp_idx].melds.size() >= 2) {
                avoid_suit = tile_suit(sc.opponents[opp_idx].melds.front().base_tile);
            }
            if (pref == Suit::None && avoid_suit != Suit::None) {
                for (Suit cand_s : {s0, s1, sv}) {
                    if (cand_s != avoid_suit && cand_s != sc.opponents[opp_idx].void_suit) {
                        pref = cand_s;
                        break;
                    }
                }
            }
            TileId picked = pick_from_pool(pool, pref);
            if (is_valid_tile(picked)) {
                sc.opponents[opp_idx].discards.push_back({picked, turn_num, is_tsumo});
            }
        };

        // Fill self river
        int self_need = per_player_base + (extra > 0 ? 1 : 0);
        for (int k = 0; k < self_need; ++k) {
            Suit pref = (k < 3) ? sv : Suit::None;
            TileId picked = pick_from_pool(pool, pref);
            if (is_valid_tile(picked)) {
                sc.self_discards.push_back({picked, k + 1, k >= 6 && (k % 2 == 0)});
            }
        }

        // Fill each opponent river with clean turn ordering + tsumogiri rhythm
        for (int i = 0; i < 3; ++i) {
            int opp_need = per_player_base + (extra > (i + 1) ? 1 : 0);
            int cur_sz = static_cast<int>(sc.opponents[i].discards.size());
            int total_target = cur_sz + opp_need;
            bool is_tenpai_opp = ((tenpai_opp_mask & (1 << i)) != 0);

            for (int k = 0; k < opp_need; ++k) {
                int idx_final = cur_sz + k;
                int turn_num = idx_final + 1;
                bool tsumo = false;
                if (is_tenpai_opp && idx_final >= total_target - 3) {
                    tsumo = !(sudden_tedashi_opp0 && i == 0 && idx_final == total_target - 1);
                } else {
                    tsumo = (idx_final >= 5 && (idx_final % 3 == 0));
                }
                pick_for_opp(i, turn_num, tsumo);
            }
            // Re-number turns monotonically 1..N while keeping guaranteed genbutsu in middle
            for (size_t idx = 0; idx < sc.opponents[i].discards.size(); ++idx) {
                sc.opponents[i].discards[idx].turn = static_cast<int>(idx) + 1;
            }
            if (is_tenpai_opp && sc.opponents[i].discards.size() >= 3) {
                size_t n = sc.opponents[i].discards.size();
                sc.opponents[i].discards[n - 3].is_tsumogiri = true;
                sc.opponents[i].discards[n - 2].is_tsumogiri = true;
                sc.opponents[i].discards[n - 1].is_tsumogiri = !(sudden_tedashi_opp0 && i == 0);
            }
        }
    };

    if (variant == 0) {
        // Case 1: 已有暗杠防退税 · 切现物保小叫 vs 切高危中张贪清一色
        sc.title = "残局查叫 · 暗杠防退税保叫 vs 贪大番";
        sc.prompt_hint = "牌山仅剩约 8 张且我方已有暗杠，权衡切安全张稳稳保叫锁杠钱，还是冒点清一色风险冲大番";
        sc.turn = 13;
        sc.self_hand = build_permuted_hand("234m 567m 888m 1m 5p", perm);
        sc.self_hand.melds.push_back({MeldType::AnGang, make_tile(s0, 9), 0});
        sc.self_hand.drawn_tile = make_tile(s1, 5);

        sc.opponents[0].void_suit = s0;
        sc.opponents[1].void_suit = sv;
        sc.opponents[1].void_cleared_turn = 2;
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(s1, 2), 1});
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(s1, 8), 3});
        sc.opponents[2].void_suit = s0;

        fill_endgame_rivers(8, {make_tile(s1, 5)}, {make_tile(s0, 1)}, 0b010, false);
    } else if (variant == 1) {
        // Case 2: 海底最后 4 张必胡 · 0 番平胡拆听避高危一炮多响
        sc.title = "残局查叫 · 海底最后 4 张防一炮多响";
        sc.prompt_hint = "牌山仅剩最后 4 张进入海底必胡阶段！两家连摸切疑听均未缺该门，权衡维持平胡听口还是拆听切现物避多响";
        sc.turn = 14;
        sc.self_hand = build_permuted_hand("123m 456m 789m 22p 78p 5p", perm);
        sc.self_hand.drawn_tile = make_tile(s1, 5);

        sc.opponents[0].void_suit = sv;
        sc.opponents[0].void_cleared_turn = 2;
        sc.opponents[1].void_suit = s0;
        sc.opponents[1].void_cleared_turn = 3;
        sc.opponents[2].void_suit = sv;

        fill_endgame_rivers(4, {make_tile(s1, 5)}, {make_tile(s0, 1), make_tile(s0, 9)}, 0b011, false);
    } else if (variant == 2) {
        // Case 3: 残局带根 EV 精算（留 1 根 2x vs 拆根平胡 1x）
        sc.title = "残局查叫 · 带根翻倍打点 EV 精算";
        sc.prompt_hint = "结合实际余张与打点倍率，在「留 4 张成根翻倍听口」与「拆根平胡双面听」间做出最高 EV 抉择";
        sc.turn = 11;
        sc.self_hand = build_permuted_hand("111m 457777m 234p 88p", perm);
        sc.self_hand.drawn_tile = make_tile(s0, 7);

        sc.opponents[0].void_suit = sv;
        sc.opponents[1].void_suit = s1;
        sc.opponents[2].void_suit = sv;

        // Place 2 copies of 3m in rivers so cutting 7m (waits 3m/6m, 1x) has 5 copies vs cutting 4m (wait 6m, 2x root) has 4 copies!
        fill_endgame_rivers(14, {make_tile(s0, 6)}, {make_tile(s0, 3)}, 0b000, false);
    } else if (variant == 3) {
        // Case 4: 残局无望 2 向听 · 面对清一色+连摸切彻底弃和
        sc.title = "残局查叫 · 2 向听无望彻底弃和";
        sc.prompt_hint = "牌山仅剩不足 10 张，自身仍在 2 向听且对手大番成型，识别彻底弃和时机并打出绝对安全牌";
        sc.turn = 13;
        sc.self_hand = build_permuted_hand("135m 79m 22m 14p 68p 99p 5p", perm);
        sc.self_hand.drawn_tile = make_tile(s1, 5);

        sc.opponents[0].void_suit = s0;
        sc.opponents[1].void_suit = sv;
        sc.opponents[1].void_cleared_turn = 2;
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(s1, 2), 1});
        sc.opponents[1].melds.push_back({MeldType::Peng, make_tile(s1, 7), 3});
        sc.opponents[2].void_suit = s0;

        fill_endgame_rivers(8, {make_tile(s1, 5), make_tile(s1, 6)}, {make_tile(s0, 1), make_tile(s0, 9)}, 0b010, false);
    } else if (variant == 4) {
        // Case 5: 残局花猪红线 · 宁拆面子也要清最后一门缺
        sc.title = "残局查叫 · 花猪红线优先清缺";
        sc.prompt_hint = "牌山已不足 10 张且手握最后 1 张缺门牌，牢记川麻残局花猪红线做出正确止损";
        sc.turn = 13;
        sc.self_hand = build_permuted_hand("123m 456m 789p 45p 88p 6s", perm);
        sc.self_hand.drawn_tile = make_tile(sv, 6);

        sc.opponents[0].void_suit = s0;
        sc.opponents[1].void_suit = s1;
        sc.opponents[2].void_suit = sv;

        fill_endgame_rivers(8, {}, {}, 0b001, false);
    } else {
        // Case 6: 摸切转手切读牌 · 避开对手刚换听高危区保听
        sc.title = "残局查叫 · 摸切转手切读牌避炮";
        sc.prompt_hint = "注意观察下家牌河「连续摸切后突然手切」的换听/上听信号，在保听前提下切出安全张";
        sc.turn = 12;
        sc.self_hand = build_permuted_hand("123m 456m 789m 234p 1m 5p", perm);
        sc.self_hand.drawn_tile = make_tile(s1, 5);

        sc.opponents[0].void_suit = sv;
        sc.opponents[0].void_cleared_turn = 2;
        sc.opponents[0].melds.push_back({MeldType::Peng, make_tile(s1, 3), 2});
        sc.opponents[0].melds.push_back({MeldType::Peng, make_tile(s1, 8), 3});
        sc.opponents[1].void_suit = s0;
        sc.opponents[2].void_suit = s0;

        fill_endgame_rivers(10, {make_tile(s1, 5)}, {make_tile(s0, 1)}, 0b001, true);
    }

    sc.phase = turn_to_phase(sc.turn);
    sc.rebuild_visible_pool(space);
    analyze_opponents(sc);
    return sc;
}

} // namespace mt
