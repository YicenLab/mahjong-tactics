#pragma once

#include "core/ruleset.hpp"
#include "core/tile.hpp"
#include "core/ukeire.hpp"

#include <string>

namespace mt {

struct SichuanWinValuation {
    bool is_valid_win = false;
    int fan = 0;                // 0=平胡(1x), 1=2x, 2=4x, 3=8x, 4=16x, 5+=32x
    int roots = 0;              // 根数（任意四张同牌：手牌4张 / 暗杠 / 明杠 / 碰+手牌1张）
    double multiplier = 1.0;    // 2^min(fan, 5)
    bool is_qingyise = false;   // 清一色 (+2番)
    bool is_qidui = false;      // 暗七对 (+2番; 叠加根数即龙七对/双龙七对)
    bool is_duiduihu = false;   // 对对胡 (+1番)
    bool is_jingoudiao = false; // 金钩钓 (+1番，四副露单钓)
    bool is_daiyaojiu = false;  // 带幺九 (+2番，每组面子与将眼均含1或9)
    std::string summary;        // e.g. "清一色·龙七对(32x)" / "对对胡·1根(4x)" / "平胡(1x)"
};

struct SichuanValueProfile {
    double expected_fan = 0.0;        // 预期番数（听牌时按余张加权精确计算）
    double expected_multiplier = 1.0; // 预期倍率（1.0x ~ 32.0x）
    int max_fan = 0;                  // 最高可达番数
    int roots = 0;                    // 当前手牌已锁定的根数
    bool qingyise_route = false;      // 清一色路线
    bool qidui_route = false;         // 七对/龙七对路线
    bool duiduihu_route = false;      // 对对胡路线
    std::string label;                // 紧凑标签，如 "平胡 1x"、"1根 2x"、"清一色 4x"、"龙七对 8x"
    std::string detail;               // 完整番型潜力说明
};

// Evaluates exact Sichuan XueZhan fan & yaku for a completed 14-tile equivalent hand.
SichuanWinValuation evaluate_sichuan_win_fan(const Hand& hand14, Suit void_suit);

// Evaluates exact (when shanten == 0) or calibrated structural (when shanten >= 1)
// expected fan & multiplier for a post-discard 13-tile equivalent hand.
SichuanValueProfile evaluate_sichuan_value_profile(
    const Hand& hand13,
    Suit void_suit,
    const UkeireSummary& ukeire,
    const TileSpace& space);

// Counts open + concealed Kong melds (MingGang / AnGang) subject to tax-refund (退税) if not tenpai at draw.
int count_self_kongs(const Hand& hand);

} // namespace mt
