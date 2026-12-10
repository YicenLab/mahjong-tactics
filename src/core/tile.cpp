#include "core/tile.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace mt {

int Hand::total_concealed() const {
    int sum = 0;
    for (uint8_t c : counts) sum += c;
    return sum;
}

int Hand::count_suit(Suit suit) const {
    if (suit == Suit::None) return 0;
    int start = 0;
    int end = 0;
    switch (suit) {
        case Suit::Wan:   start = 0;  end = 9;  break;
        case Suit::Tong:  start = 9;  end = 18; break;
        case Suit::Tiao:  start = 18; end = 27; break;
        case Suit::Honor: start = 27; end = 34; break;
        default: return 0;
    }
    int sum = 0;
    for (int i = start; i < end; ++i) sum += counts[i];
    return sum;
}

bool Hand::add(TileId tile) {
    if (!is_valid_tile(tile) || counts[tile] >= 4) return false;
    counts[tile]++;
    return true;
}

bool Hand::remove(TileId tile) {
    if (!is_valid_tile(tile) || counts[tile] == 0) return false;
    counts[tile]--;
    if (drawn_tile == tile && counts[tile] == 0) {
        drawn_tile = kInvalidTile;
    }
    return true;
}

std::vector<TileId> Hand::to_sorted_tiles() const {
    std::vector<TileId> out;
    out.reserve(16);
    for (TileId t = 0; t < kMaxTileTypes; ++t) {
        for (uint8_t k = 0; k < counts[t]; ++k) {
            out.push_back(t);
        }
    }
    return out;
}

std::string Hand::to_string_zh() const {
    return tiles_to_compact_zh(to_sorted_tiles());
}

std::string Hand::to_string_code() const {
    return tiles_to_compact_code(to_sorted_tiles());
}

std::string suit_to_zh(Suit suit) {
    switch (suit) {
        case Suit::Wan:   return "万";
        case Suit::Tong:  return "筒";
        case Suit::Tiao:  return "条";
        case Suit::Honor: return "字";
        default:          return "无";
    }
}

std::string suit_to_code(Suit suit) {
    switch (suit) {
        case Suit::Wan:   return "m";
        case Suit::Tong:  return "p";
        case Suit::Tiao:  return "s";
        case Suit::Honor: return "z";
        default:          return "";
    }
}

std::optional<Suit> parse_suit(std::string_view text) {
    if (text == "m" || text == "M" || text == "w" || text == "W" || text == "万" || text == "萬") {
        return Suit::Wan;
    }
    if (text == "p" || text == "P" || text == "筒" || text == "饼") {
        return Suit::Tong;
    }
    if (text == "s" || text == "S" || text == "条" || text == "索") {
        return Suit::Tiao;
    }
    if (text == "z" || text == "Z" || text == "字") {
        return Suit::Honor;
    }
    return std::nullopt;
}

std::string tile_to_zh(TileId t) {
    if (!is_valid_tile(t)) return "?";
    if (t < 27) {
        return std::to_string(tile_rank(t)) + suit_to_zh(tile_suit(t));
    }
    static constexpr const char* kHonors[7] = {"东", "南", "西", "北", "中", "发", "白"};
    return kHonors[t - 27];
}

std::string tile_to_code(TileId t) {
    if (!is_valid_tile(t)) return "?";
    return std::to_string(tile_rank(t)) + suit_to_code(tile_suit(t));
}

static std::string format_compact(const std::vector<TileId>& tiles, bool zh) {
    if (tiles.empty()) return "";
    std::vector<TileId> sorted = tiles;
    std::sort(sorted.begin(), sorted.end());

    std::string out;
    Suit current_suit = Suit::None;
    std::string digits;
    auto flush = [&]() {
        if (!digits.empty() && current_suit != Suit::None) {
            if (!out.empty()) out += zh ? " " : " ";
            out += digits;
            out += zh ? suit_to_zh(current_suit) : suit_to_code(current_suit);
            digits.clear();
        }
    };
    for (TileId t : sorted) {
        if (!is_valid_tile(t)) continue;
        Suit s = tile_suit(t);
        if (s != current_suit) {
            flush();
            current_suit = s;
        }
        digits += static_cast<char>('0' + tile_rank(t));
    }
    flush();
    return out;
}

std::string tiles_to_compact_zh(const std::vector<TileId>& tiles) {
    return format_compact(tiles, true);
}

std::string tiles_to_compact_code(const std::vector<TileId>& tiles) {
    return format_compact(tiles, false);
}

static bool starts_with_utf8(std::string_view s, size_t pos, std::string_view pat) {
    return pos + pat.size() <= s.size() && s.substr(pos, pat.size()) == pat;
}

std::vector<TileId> parse_tile_list(std::string_view text) {
    std::vector<TileId> result;
    std::vector<int> pending_ranks;

    auto commit_suit = [&](Suit suit) {
        for (int r : pending_ranks) {
            TileId t = make_tile(suit, r);
            if (is_valid_tile(t)) result.push_back(t);
        }
        pending_ranks.clear();
    };

    size_t i = 0;
    while (i < text.size()) {
        unsigned char ch = static_cast<unsigned char>(text[i]);
        if (ch >= '1' && ch <= '9') {
            pending_ranks.push_back(ch - '0');
            ++i;
            continue;
        }
        if (ch == 'm' || ch == 'M' || ch == 'w' || ch == 'W') {
            commit_suit(Suit::Wan);
            ++i;
            continue;
        }
        if (ch == 'p' || ch == 'P') {
            commit_suit(Suit::Tong);
            ++i;
            continue;
        }
        if (ch == 's' || ch == 'S') {
            commit_suit(Suit::Tiao);
            ++i;
            continue;
        }
        if (ch == 'z' || ch == 'Z') {
            commit_suit(Suit::Honor);
            ++i;
            continue;
        }
        // UTF-8 Chinese suit suffixes
        if (starts_with_utf8(text, i, "万") || starts_with_utf8(text, i, "萬")) {
            commit_suit(Suit::Wan);
            i += 3;
            continue;
        }
        if (starts_with_utf8(text, i, "筒") || starts_with_utf8(text, i, "饼")) {
            commit_suit(Suit::Tong);
            i += 3;
            continue;
        }
        if (starts_with_utf8(text, i, "条") || starts_with_utf8(text, i, "索")) {
            commit_suit(Suit::Tiao);
            i += 3;
            continue;
        }
        if (starts_with_utf8(text, i, "字")) {
            commit_suit(Suit::Honor);
            i += 3;
            continue;
        }
        // Ignore separators like '+', ',', space, '、'
        ++i;
    }

    return result;
}

std::optional<Hand> parse_hand(std::string_view text) {
    auto tiles = parse_tile_list(text);
    if (tiles.empty()) return std::nullopt;
    Hand hand;
    for (TileId t : tiles) {
        if (!hand.add(t)) return std::nullopt; // More than 4 copies of a tile
    }
    return hand;
}

} // namespace mt
