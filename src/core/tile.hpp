#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mt {

using TileId = uint8_t;
inline constexpr TileId kMaxTileTypes = 34;      // 0..26 suited, 27..33 honors (reserved)
inline constexpr TileId kSuitedTileCount = 27;   // 1m..9m, 1p..9p, 1s..9s
inline constexpr TileId kInvalidTile = 255;

enum class Suit : uint8_t {
    Wan = 0,   // 万 (0..8)
    Tong = 1,  // 筒 (9..17)
    Tiao = 2,  // 条 (18..26)
    Honor = 3, // 字 (27..33, reserved for non-Sichuan rulesets)
    None = 255
};

enum class MeldType : uint8_t {
    Peng,
    MingGang,
    AnGang,
    Chi // Reserved for non-Sichuan rulesets
};

struct Meld {
    MeldType type = MeldType::Peng;
    TileId base_tile = kInvalidTile;
    int from_seat = -1; // -1 = self (AnGang), 0..3 = seat index
};

struct Hand {
    std::array<uint8_t, kMaxTileTypes> counts{};
    std::vector<Meld> melds;
    TileId drawn_tile = kInvalidTile; // Visual separation of 14th tile when applicable

    int total_concealed() const;
    int meld_count() const { return static_cast<int>(melds.size()); }
    int count_suit(Suit suit) const;
    bool has_suit(Suit suit) const { return count_suit(suit) > 0; }
    bool add(TileId tile);
    bool remove(TileId tile);
    std::vector<TileId> to_sorted_tiles() const;
    std::string to_string_zh() const;
    std::string to_string_code() const;
};

constexpr bool is_valid_tile(TileId t) {
    return t < kMaxTileTypes;
}

constexpr bool is_suited_tile(TileId t) {
    return t < kSuitedTileCount;
}

constexpr Suit tile_suit(TileId t) {
    if (t < 9) return Suit::Wan;
    if (t < 18) return Suit::Tong;
    if (t < 27) return Suit::Tiao;
    if (t < 34) return Suit::Honor;
    return Suit::None;
}

// Returns 1..9 for suited tiles, 1..7 for honors, 0 if invalid.
constexpr int tile_rank(TileId t) {
    if (t < 27) return static_cast<int>(t % 9) + 1;
    if (t < 34) return static_cast<int>(t - 27) + 1;
    return 0;
}

constexpr TileId make_tile(Suit suit, int rank) {
    if (suit == Suit::Wan && rank >= 1 && rank <= 9) return static_cast<TileId>(rank - 1);
    if (suit == Suit::Tong && rank >= 1 && rank <= 9) return static_cast<TileId>(9 + rank - 1);
    if (suit == Suit::Tiao && rank >= 1 && rank <= 9) return static_cast<TileId>(18 + rank - 1);
    if (suit == Suit::Honor && rank >= 1 && rank <= 7) return static_cast<TileId>(27 + rank - 1);
    return kInvalidTile;
}

constexpr bool is_terminal(TileId t) {
    if (!is_suited_tile(t)) return false;
    int r = tile_rank(t);
    return r == 1 || r == 9;
}

constexpr bool is_middle_tile(TileId t) {
    if (!is_suited_tile(t)) return false;
    int r = tile_rank(t);
    return r >= 3 && r <= 7;
}

std::string suit_to_zh(Suit suit);
std::string suit_to_code(Suit suit);
std::optional<Suit> parse_suit(std::string_view text);

std::string tile_to_zh(TileId t);
std::string tile_to_code(TileId t);
std::string tiles_to_compact_zh(const std::vector<TileId>& tiles);
std::string tiles_to_compact_code(const std::vector<TileId>& tiles);

// Parses strings like "34567m 78p 223s", "34567万+78筒", "45筒+78条", etc.
std::optional<Hand> parse_hand(std::string_view text);
std::vector<TileId> parse_tile_list(std::string_view text);

} // namespace mt
