#include "test_framework.hpp"

#include "core/shanten.hpp"
#include "core/sichuan_ruleset.hpp"
#include "core/tile.hpp"
#include "core/ukeire.hpp"

using namespace mt;

MT_TEST(tile_parse_ascii_and_chinese) {
    auto h1 = parse_hand("34567m 78p");
    auto h2 = parse_hand("34567万+78筒");
    MT_ASSERT(h1.has_value());
    MT_ASSERT(h2.has_value());
    MT_ASSERT_EQ(h1->total_concealed(), 7);
    MT_ASSERT(h1->counts == h2->counts);
}

MT_TEST(shanten_full_hands_and_void_suit_correction) {
    TileSpace sc_space{true, true, true, false};

    // 14-tile winning hand -> shanten -1
    auto win = parse_hand("123m 456m 789p 234p 55p").value();
    auto sh_win = compute_shanten(win, sc_space, Suit::Tiao, true, true);
    MT_ASSERT_EQ(sh_win.overall, -1);

    // 13-tile tenpai tanki -> shanten 0
    auto tenpai = parse_hand("123m 456m 789p 234p 5p").value();
    auto sh_tp = compute_shanten(tenpai, sc_space, Suit::Tiao, true, true);
    MT_ASSERT_EQ(sh_tp.overall, 0);

    // CRITICAL Sichuan void-suit edge case:
    // 123m 456m 789p 45p + 2 void tiles (1s 9s) -> needs >= 3 draws to win -> exact shanten MUST be 2!
    auto void2_a = parse_hand("123m 456m 789p 45p 1s 9s").value();
    auto sh_v2a = compute_shanten(void2_a, sc_space, Suit::Tiao, true, true);
    MT_ASSERT_EQ(sh_v2a.overall, 2);
    MT_ASSERT_EQ(sh_v2a.void_tile_count, 2);

    // 123m 456m 789p 44p + 2 void tiles (1s 9s) -> missing full meld from scratch -> exact shanten MUST be 2!
    auto void2_b = parse_hand("123m 456m 789p 44p 1s 9s").value();
    auto sh_v2b = compute_shanten(void2_b, sc_space, Suit::Tiao, true, true);
    MT_ASSERT_EQ(sh_v2b.overall, 2);

    // 13-tile with 1 void tile: 123m 456m 789p 456p + 1s -> exact shanten = 1
    auto void1 = parse_hand("123m 456m 789p 456p 1s").value();
    auto sh_v1 = compute_shanten(void1, sc_space, Suit::Tiao, true, true);
    MT_ASSERT_EQ(sh_v1.overall, 1);
}

MT_TEST(shanten_sichuan_long_qidui_vs_riichi) {
    TileSpace sc_space{true, true, true, false};

    // 1111m 22m 33p 44p 55p 66p -> Sichuan 龙七对 (4 identical = 2 pairs -> WIN -1!)
    auto lqd = parse_hand("1111m 22m 33p 44p 55p 66p").value();
    auto sh_sc = compute_shanten(lqd, sc_space, Suit::Tiao, true, true);
    MT_ASSERT_EQ(sh_sc.seven_pairs, -1);
    MT_ASSERT_EQ(sh_sc.overall, -1);

    // Under Riichi rules (allow_four_as_two_pairs = false), NOT a valid Chiitoitsu win!
    auto sh_riichi = compute_shanten(lqd, sc_space, Suit::None, true, false);
    MT_ASSERT(sh_riichi.seven_pairs >= 0);
}

MT_TEST(ukeire_river_subtraction) {
    TileSpace sc_space{true, true, true, false};
    auto h = parse_hand("123m 456m 789p 45p 88p").value(); // Tenpai waiting on 3p, 6p (8 copies raw)

    auto raw_uk = compute_ukeire(h, sc_space, Suit::Tiao, true, true, nullptr);
    MT_ASSERT_EQ(raw_uk.shanten, 0);
    MT_ASSERT_EQ(raw_uk.ukeire_kinds, 2);
    MT_ASSERT_EQ(raw_uk.remaining_count, 8);

    // Put 3 copies of 3p and 1 copy of 6p into visible river
    std::array<uint8_t, kMaxTileTypes> river{};
    river[make_tile(Suit::Tong, 3)] = 3;
    river[make_tile(Suit::Tong, 6)] = 1;
    auto riv_uk = compute_ukeire(h, sc_space, Suit::Tiao, true, true, &river);
    MT_ASSERT_EQ(riv_uk.ukeire_kinds, 2);
    MT_ASSERT_EQ(riv_uk.remaining_count, 4); // (4-3) + (4-1) = 4
}
