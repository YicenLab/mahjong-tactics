#pragma once

#include "core/ruleset.hpp"
#include "core/tile.hpp"

#include <array>
#include <vector>

namespace mt {

struct ShantenResult {
    int overall = 8;
    int standard = 8;
    int seven_pairs = 8;
    bool is_seven_pairs_best = false;
    int void_tile_count = 0;
};

struct WaitTileInfo {
    TileId tile = kInvalidTile;
    int remaining = 0; // Remaining copies outside visible pool
};

// Computes exact shanten for both full hands (13/14 tiles + melds) and partial hands (4/7/10 tiles).
// For partial hands with N % 3 == 1 (4/7/10) and melds == 0, target_sets defaults to N / 3.
// If override_target_sets > 0, that explicit target set count is used.
ShantenResult compute_shanten(
    const Hand& hand,
    const TileSpace& space,
    Suit void_suit = Suit::None,
    bool allow_seven_pairs = true,
    bool allow_four_as_two_pairs = true,
    int override_target_sets = -1);

// Computes all winning waits for a tenpai hand (supports both 13-tile hands and 4/7/10-tile partial shapes).
std::vector<WaitTileInfo> compute_waits(
    const Hand& hand,
    const TileSpace& space,
    Suit void_suit = Suit::None,
    bool allow_seven_pairs = true,
    bool allow_four_as_two_pairs = true,
    const std::array<uint8_t, kMaxTileTypes>* extra_visible = nullptr,
    int override_target_sets = -1);

} // namespace mt
