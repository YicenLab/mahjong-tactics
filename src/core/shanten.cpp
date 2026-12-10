#include "core/shanten.hpp"

#include <algorithm>
#include <array>

namespace mt {

namespace {

struct SuitDecomp {
    // max_t[m] = max taatsu achievable with exactly m complete melds (-1 if unreachable)
    std::array<int, 5> no_head{-1, -1, -1, -1, -1};
    std::array<int, 5> with_head{-1, -1, -1, -1, -1};
};

int dfs_taatsu(std::array<uint8_t, 9>& a, int idx) {
    while (idx < 9 && a[idx] == 0) ++idx;
    if (idx >= 9) return 0;

    int best = 0;
    // Option 1: pair
    if (a[idx] >= 2) {
        a[idx] -= 2;
        best = std::max(best, 1 + dfs_taatsu(a, idx));
        a[idx] += 2;
    }
    // Option 2: adjacent (ryanmen/penchan)
    if (idx + 1 < 9 && a[idx] >= 1 && a[idx + 1] >= 1) {
        a[idx]--;
        a[idx + 1]--;
        best = std::max(best, 1 + dfs_taatsu(a, idx));
        a[idx]++;
        a[idx + 1]++;
    }
    // Option 3: gapped (kanchan)
    if (idx + 2 < 9 && a[idx] >= 1 && a[idx + 2] >= 1) {
        a[idx]--;
        a[idx + 2]--;
        best = std::max(best, 1 + dfs_taatsu(a, idx));
        a[idx]++;
        a[idx + 2]++;
    }
    // Option 4: skip one tile at idx
    a[idx]--;
    best = std::max(best, dfs_taatsu(a, idx));
    a[idx]++;
    return best;
}

void dfs_melds(std::array<uint8_t, 9>& a, int idx, int melds, std::array<int, 5>& out) {
    while (idx < 9 && a[idx] == 0) ++idx;
    if (idx >= 9) {
        if (melds <= 4) {
            int t = dfs_taatsu(a, 0);
            if (t > out[melds]) out[melds] = t;
        }
        return;
    }

    if (melds < 4) {
        // Triplet
        if (a[idx] >= 3) {
            a[idx] -= 3;
            dfs_melds(a, idx, melds + 1, out);
            a[idx] += 3;
        }
        // Sequence
        if (idx + 2 < 9 && a[idx] >= 1 && a[idx + 1] >= 1 && a[idx + 2] >= 1) {
            a[idx]--;
            a[idx + 1]--;
            a[idx + 2]--;
            dfs_melds(a, idx, melds + 1, out);
            a[idx]++;
            a[idx + 1]++;
            a[idx + 2]++;
        }
    }

    // Skip taking a meld starting at idx
    dfs_melds(a, idx + 1, melds, out);
}

SuitDecomp analyze_suited(const std::array<uint8_t, 9>& orig) {
    SuitDecomp res;
    std::array<uint8_t, 9> a = orig;
    dfs_melds(a, 0, 0, res.no_head);

    for (int i = 0; i < 9; ++i) {
        if (a[i] >= 2) {
            a[i] -= 2;
            dfs_melds(a, 0, 0, res.with_head);
            a[i] += 2;
        }
    }
    return res;
}

SuitDecomp analyze_honors(const std::array<uint8_t, 7>& orig) {
    SuitDecomp res;
    int m = 0;
    int pairs = 0;
    for (int i = 0; i < 7; ++i) {
        if (orig[i] >= 3) {
            m++;
        } else if (orig[i] == 2) {
            pairs++;
        }
    }
    if (m <= 4) res.no_head[m] = pairs;

    // Also allow using any tile with >= 2 copies as head (even splitting a triplet into pair + single)
    for (int h = 0; h < 7; ++h) {
        if (orig[h] >= 2) {
            int mh = 0;
            int ph = 0;
            for (int i = 0; i < 7; ++i) {
                int c = orig[i] - (i == h ? 2 : 0);
                if (c >= 3) mh++;
                else if (c == 2) ph++;
            }
            if (mh <= 4 && ph > res.with_head[mh]) {
                res.with_head[mh] = ph;
            }
        }
    }
    return res;
}

} // namespace

ShantenResult compute_shanten(
    const Hand& hand,
    const TileSpace& space,
    Suit void_suit,
    bool allow_seven_pairs,
    bool allow_four_as_two_pairs,
    int override_target_sets) {
    ShantenResult result;

    int concealed = hand.total_concealed();
    int melds = hand.meld_count();
    int target_sets = override_target_sets;
    if (target_sets < 0) {
        if (melds > 0) {
            target_sets = std::max(0, 4 - melds);
        } else if (concealed >= 13) {
            target_sets = 4;
        } else {
            // Partial shape (e.g., 4/5 tiles -> 1 set, 7/8 tiles -> 2 sets, 10/11 tiles -> 3 sets)
            target_sets = std::clamp(concealed / 3, 0, 4);
        }
    }

    // Build filtered useful counts (excluding disallowed tiles and Sichuan void_suit tiles)
    std::array<uint8_t, kMaxTileTypes> useful{};
    int useful_total = 0;
    int void_count = 0;
    for (TileId t = 0; t < kMaxTileTypes; ++t) {
        uint8_t c = hand.counts[t];
        if (c == 0) continue;
        if (void_suit != Suit::None && tile_suit(t) == void_suit) {
            void_count += c;
            continue;
        }
        if (!space.allows(t)) {
            void_count += c;
            continue;
        }
        useful[t] = c;
        useful_total += c;
    }
    result.void_tile_count = void_count;

    // Decompose each suit independently
    std::array<SuitDecomp, 4> decomps;
    for (int s = 0; s < 3; ++s) {
        std::array<uint8_t, 9> arr{};
        for (int r = 0; r < 9; ++r) arr[r] = useful[s * 9 + r];
        decomps[s] = analyze_suited(arr);
    }
    {
        std::array<uint8_t, 7> arr{};
        for (int r = 0; r < 7; ++r) arr[r] = useful[27 + r];
        decomps[3] = analyze_honors(arr);
    }

    // Combine across all 4 suits via DP over total melds (0..4)
    std::array<int, 5> dp_no{-1, -1, -1, -1, -1};
    std::array<int, 5> dp_with{-1, -1, -1, -1, -1};
    dp_no[0] = 0;

    for (int s = 0; s < 4; ++s) {
        std::array<int, 5> next_no{-1, -1, -1, -1, -1};
        std::array<int, 5> next_with{-1, -1, -1, -1, -1};

        for (int m1 = 0; m1 <= 4; ++m1) {
            for (int m2 = 0; m1 + m2 <= 4; ++m2) {
                int m = m1 + m2;
                if (dp_no[m1] >= 0 && decomps[s].no_head[m2] >= 0) {
                    next_no[m] = std::max(next_no[m], dp_no[m1] + decomps[s].no_head[m2]);
                }
                if (dp_no[m1] >= 0 && decomps[s].with_head[m2] >= 0) {
                    next_with[m] = std::max(next_with[m], dp_no[m1] + decomps[s].with_head[m2]);
                }
                if (dp_with[m1] >= 0 && decomps[s].no_head[m2] >= 0) {
                    next_with[m] = std::max(next_with[m], dp_with[m1] + decomps[s].no_head[m2]);
                }
            }
        }
        dp_no = next_no;
        dp_with = next_with;
    }

    int winning_tiles = 3 * target_sets + 2;
    int best_std = 99;
    for (int m = 0; m <= target_sets; ++m) {
        if (dp_no[m] >= 0) {
            int eff_t = std::min(dp_no[m], target_sets - m);
            int r = useful_total - 3 * m - 2 * eff_t;
            int miss = (target_sets - m - eff_t) + 1;
            int kept = 3 * m + 2 * eff_t + std::min(std::max(0, r), miss);
            int sh = (winning_tiles - kept) - 1;
            best_std = std::min(best_std, sh);
        }
        if (dp_with[m] >= 0) {
            int eff_t = std::min(dp_with[m], target_sets - m);
            int r = useful_total - 3 * m - 2 * eff_t - 2;
            int miss = target_sets - m - eff_t;
            int kept = 3 * m + 2 * eff_t + 2 + std::min(std::max(0, r), miss);
            int sh = (winning_tiles - kept) - 1;
            best_std = std::min(best_std, sh);
        }
    }
    result.standard = best_std;

    // Seven Pairs (only for full 13/14-tile hands with no open melds)
    int best_7p = 99;
    if (allow_seven_pairs && melds == 0 && target_sets == 4 && concealed >= 13) {
        if (allow_four_as_two_pairs) {
            // Sichuan Mahjong (龙七对 allows 4 identical tiles as 2 pairs)
            int pairs = 0;
            for (TileId t = 0; t < kMaxTileTypes; ++t) {
                pairs += useful[t] / 2;
            }
            pairs = std::min(pairs, 7);
            int singles = std::max(0, useful_total - 2 * pairs);
            int kept = 2 * pairs + std::min(singles, 7 - pairs);
            best_7p = (14 - kept) - 1;
        } else {
            // Standard Chiitoitsu (7 distinct pairs required)
            int pairs = 0;
            int kinds = 0;
            for (TileId t = 0; t < kMaxTileTypes; ++t) {
                if (useful[t] >= 2) pairs++;
                if (useful[t] >= 1) kinds++;
            }
            pairs = std::min(pairs, 7);
            int need_distinct = std::max(0, 7 - kinds);
            best_7p = std::max(6 - pairs + need_distinct, (14 - useful_total) - 1);
        }
    }
    result.seven_pairs = best_7p;
    result.overall = std::min(best_std, best_7p);
    result.is_seven_pairs_best = (best_7p < best_std);
    return result;
}

std::vector<WaitTileInfo> compute_waits(
    const Hand& hand,
    const TileSpace& space,
    Suit void_suit,
    bool allow_seven_pairs,
    bool allow_four_as_two_pairs,
    const std::array<uint8_t, kMaxTileTypes>* extra_visible,
    int override_target_sets) {
    std::vector<WaitTileInfo> waits;

    // Cannot win if holding void-suit tiles
    if (void_suit != Suit::None && hand.has_suit(void_suit)) {
        return waits;
    }

    int concealed = hand.total_concealed();
    int melds = hand.meld_count();
    int target_sets = override_target_sets;
    if (target_sets < 0) {
        if (melds > 0) target_sets = std::max(0, 4 - melds);
        else if (concealed == 13) target_sets = 4;
        else target_sets = std::clamp(concealed / 3, 0, 4);
    }

    // Must be in 3k+1 waiting state
    if (concealed != 3 * target_sets + 1) {
        return waits;
    }

    Hand test = hand;
    for (TileId t = 0; t < kMaxTileTypes; ++t) {
        if (!space.allows(t)) continue;
        if (void_suit != Suit::None && tile_suit(t) == void_suit) continue;
        if (test.counts[t] >= 4) continue;

        int used = test.counts[t] + (extra_visible ? (*extra_visible)[t] : 0);
        int rem = std::max(0, 4 - used);

        test.counts[t]++;
        auto sh = compute_shanten(test, space, void_suit, allow_seven_pairs, allow_four_as_two_pairs, target_sets);
        test.counts[t]--;

        if (sh.overall == -1) {
            waits.push_back(WaitTileInfo{t, rem});
        }
    }
    return waits;
}

} // namespace mt
