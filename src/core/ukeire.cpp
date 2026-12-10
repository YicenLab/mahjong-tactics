#include "core/ukeire.hpp"

#include <algorithm>

namespace mt {

UkeireSummary compute_ukeire(
    const Hand& hand,
    const TileSpace& space,
    Suit void_suit,
    bool allow_seven_pairs,
    bool allow_four_as_two_pairs,
    const std::array<uint8_t, kMaxTileTypes>* extra_visible,
    bool compute_good_shape,
    int override_target_sets) {
    UkeireSummary out;

    int concealed = hand.total_concealed();
    int melds = hand.meld_count();
    int target_sets = override_target_sets;
    if (target_sets < 0) {
        if (melds > 0) target_sets = std::max(0, 4 - melds);
        else if (concealed >= 13) target_sets = 4;
        else target_sets = std::clamp(concealed / 3, 0, 4);
    }

    auto base = compute_shanten(hand, space, void_suit, allow_seven_pairs, allow_four_as_two_pairs, target_sets);
    out.shanten = base.overall;

    // Case 1: Tenpai (shanten == 0) -> ukeire tiles are the exact winning waits
    if (base.overall == 0) {
        auto waits = compute_waits(hand, space, void_suit, allow_seven_pairs, allow_four_as_two_pairs,
                                   extra_visible, target_sets);
        int wait_kinds = static_cast<int>(waits.size());
        for (const auto& w : waits) {
            int theo_rem = std::max(0, 4 - static_cast<int>(hand.counts[w.tile]));
            UkeireTile ut;
            ut.tile = w.tile;
            ut.remaining = w.remaining;
            ut.is_good_shape = (wait_kinds >= 2);
            ut.resulting_waits = wait_kinds;
            out.tiles.push_back(ut);
            out.theoretical_kinds++;
            out.theoretical_count += theo_rem;
            if (w.remaining > 0) {
                out.ukeire_kinds++;
                out.remaining_count += w.remaining;
            }
        }
        if (wait_kinds >= 2) {
            out.good_shape_kinds = out.theoretical_kinds;
            out.good_shape_remaining = out.remaining_count;
            if (wait_kinds == 2) out.good_double_kinds = out.theoretical_kinds;
            else out.good_triple_plus_kinds = out.theoretical_kinds;
        }
        return out;
    }

    // Case 2: Already winning (shanten == -1)
    if (base.overall < 0) {
        return out;
    }

    // Case 3: shanten >= 1
    Hand test = hand;
    for (TileId t = 0; t < kMaxTileTypes; ++t) {
        if (!space.allows(t)) continue;
        if (void_suit != Suit::None && tile_suit(t) == void_suit) continue;
        if (test.counts[t] >= 4) continue;

        test.counts[t]++;
        auto after_draw = compute_shanten(test, space, void_suit, allow_seven_pairs,
                                          allow_four_as_two_pairs, target_sets);

        if (after_draw.overall < base.overall) {
            int theo_rem = std::max(0, 4 - static_cast<int>(hand.counts[t]));
            int vis = extra_visible ? static_cast<int>((*extra_visible)[t]) : 0;
            int rem = std::max(0, 4 - static_cast<int>(hand.counts[t]) - vis);

            UkeireTile ut;
            ut.tile = t;
            ut.remaining = rem;

            // If 1-shanten, evaluate whether best discard after drawing t yields a good-shape tenpai (>= 2 wait kinds)
            if (compute_good_shape && base.overall == 1 && after_draw.overall == 0) {
                int best_wait_kinds = 0;
                int best_wait_rem = 0;
                for (TileId d = 0; d < kMaxTileTypes; ++d) {
                    if (test.counts[d] == 0) continue;
                    // If hand still has a void tile, must discard a void tile to reach valid tenpai
                    if (void_suit != Suit::None && test.has_suit(void_suit) && tile_suit(d) != void_suit) {
                        continue;
                    }
                    test.counts[d]--;
                    auto sh_d = compute_shanten(test, space, void_suit, allow_seven_pairs,
                                                allow_four_as_two_pairs, target_sets);
                    if (sh_d.overall == 0) {
                        auto waits = compute_waits(test, space, void_suit, allow_seven_pairs,
                                                   allow_four_as_two_pairs, extra_visible, target_sets);
                        int wk = 0;
                        int wr = 0;
                        for (const auto& w : waits) {
                            if (w.remaining > 0 || extra_visible == nullptr) wk++;
                            wr += w.remaining;
                        }
                        if (wk > best_wait_kinds || (wk == best_wait_kinds && wr > best_wait_rem)) {
                            best_wait_kinds = wk;
                            best_wait_rem = wr;
                        }
                    }
                    test.counts[d]++;
                }
                ut.resulting_waits = best_wait_kinds;
                ut.is_good_shape = (best_wait_kinds >= 2);
                if (ut.is_good_shape) {
                    out.good_shape_kinds++;
                    out.good_shape_remaining += rem;
                    if (best_wait_kinds == 2) out.good_double_kinds++;
                    else out.good_triple_plus_kinds++;
                }
            }

            out.tiles.push_back(ut);
            out.theoretical_kinds++;
            out.theoretical_count += theo_rem;
            if (rem > 0) {
                out.ukeire_kinds++;
                out.remaining_count += rem;
            }
        }
        test.counts[t]--;
    }

    return out;
}

} // namespace mt
