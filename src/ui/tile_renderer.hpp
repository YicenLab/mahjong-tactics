#pragma once

#include "core/tile.hpp"

#include <imgui.h>
#include <string>

namespace mt::ui {

enum class TileBadge : uint8_t {
    None = 0,
    Optimal,
    Selected,
    Danger,
    VoidSuit,
    GoodShape,
    Correct,
    Wrong,
    Missed
};

struct TileVisualOptions {
    float width = 54.0f;
    float height = 76.0f;
    bool interactive = false;
    bool dimmed = false;
    bool highlighted = false;
    bool lifted = false;
    bool is_void_suit = false;
    bool is_tsumogiri = false; // Subtle cool-gray wash for draw-cut (摸切) river tiles
    TileBadge badge = TileBadge::None;
    std::string sub_label; // Optional tiny footer text e.g. "x3"
};

// Draws a pure-vector Mahjong tile using ImDrawList at current ImGui cursor position.
// Returns true if clicked (when opts.interactive == true).
bool draw_tile_widget(const char* unique_id, TileId tile, const TileVisualOptions& opts = {}, bool* out_hovered = nullptr);

// Convenience: draws a compact horizontal strip of mini tiles (for rivers, ukeire previews, flashcards).
void draw_tile_strip(
    const char* id_prefix,
    const std::vector<TileId>& tiles,
    float tile_w = 34.0f,
    float tile_h = 48.0f,
    Suit void_suit = Suit::None,
    int max_per_row = 14);

} // namespace mt::ui
