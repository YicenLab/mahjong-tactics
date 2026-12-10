#pragma once

#include "core/ruleset.hpp"
#include "core/shanten.hpp"
#include "core/tile.hpp"

#include <array>
#include <vector>

namespace mt {

struct UkeireTile {
    TileId tile = kInvalidTile;
    int remaining = 0;         // Remaining copies after subtracting hand + visible pool
    bool is_good_shape = false; // True if drawing this reaches >= 2 wait kinds (or good tenpai)
    int resulting_waits = 0;   // Best wait kind count when reaching tenpai
};

struct UkeireSummary {
    int shanten = 8;
    int ukeire_kinds = 0;         // 进张门数 (only counting tiles with remaining > 0 if filter applied, or theoretical)
    int theoretical_kinds = 0;    // 理论进张门数 (ignoring river depletion)
    int remaining_count = 0;      // 剩余进张机会数 (after subtracting visible river/melds)
    int theoretical_count = 0;    // 理论机会数 (only subtracting hand itself)
    int good_shape_kinds = 0;     // 优质进张门数 (双面/三面/多面)
    int good_double_kinds = 0;    // 其中双面听门数
    int good_triple_plus_kinds = 0; // 其中三面及以上门数
    int good_shape_remaining = 0; // 优质进张剩余枚数
    std::vector<UkeireTile> tiles;
};

// Computes ukeire (and 2-step good-shape rate when 1-shanten) for a 3k+1 hand (13 tiles or 4/7/10 partial).
UkeireSummary compute_ukeire(
    const Hand& hand,
    const TileSpace& space,
    Suit void_suit = Suit::None,
    bool allow_seven_pairs = true,
    bool allow_four_as_two_pairs = true,
    const std::array<uint8_t, kMaxTileTypes>* extra_visible = nullptr,
    bool compute_good_shape = true,
    int override_target_sets = -1);

} // namespace mt
