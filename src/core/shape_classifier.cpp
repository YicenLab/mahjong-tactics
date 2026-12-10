#include "core/shape_classifier.hpp"
#include "core/shanten.hpp"

#include <algorithm>
#include <array>
#include <set>

namespace mt {

namespace {

void scan_suit_patterns(const std::array<uint8_t, 9>& a, BlockSummary& out) {
    // Detect composite shapes directly on raw suit counts
    for (int i = 0; i <= 5; ++i) {
        if (a[i] >= 1 && a[i + 1] >= 1 && a[i + 2] >= 1 && a[i + 3] >= 1) {
            out.has_four_run = true;
        }
    }
    for (int i = 0; i <= 4; ++i) {
        if (a[i] >= 1 && a[i + 1] >= 1 && a[i + 2] >= 1 && a[i + 3] >= 1 && a[i + 4] >= 1) {
            out.has_five_run = true;
        }
    }
    for (int i = 0; i <= 2; ++i) {
        if (a[i] >= 1 && a[i + 1] >= 1 && a[i + 2] >= 1 && a[i + 3] >= 1 &&
            a[i + 4] >= 1 && a[i + 5] >= 1 && a[i + 6] >= 1) {
            out.has_seven_run = true;
        }
    }
    // 边肚: xxy z (4456) or x y zz (4566)
    for (int i = 0; i <= 5; ++i) {
        if ((a[i] >= 2 && a[i + 1] >= 1 && a[i + 2] >= 1) ||
            (a[i] >= 1 && a[i + 1] >= 1 && a[i + 2] >= 2)) {
            if (i <= 6 && a[i] >= 1 && a[i + 1] >= 1 && a[i + 2] >= 1) {
                out.has_biandu = true;
            }
        }
    }
    // 大肚: x y y z (3445)
    for (int i = 0; i <= 6; ++i) {
        if (a[i] >= 1 && a[i + 1] >= 2 && a[i + 2] >= 1) {
            out.has_dadu = true;
        }
    }
    // 暗刻+单张 / 暗刻+跳张
    for (int i = 0; i < 9; ++i) {
        if (a[i] >= 3) {
            if ((i > 0 && a[i - 1] >= 1) || (i < 8 && a[i + 1] >= 1)) out.has_ankou_single = true;
            if ((i > 1 && a[i - 2] >= 1) || (i < 7 && a[i + 2] >= 1)) out.has_ankou_jump = true;
        }
    }
    // 对搭结构 (如 223, 233, 668, 778)
    for (int i = 0; i < 9; ++i) {
        if (a[i] == 2) {
            bool adj_l = (i > 0 && a[i - 1] == 1);
            bool adj_r = (i < 8 && a[i + 1] == 1);
            bool gap_l = (i > 1 && a[i - 2] == 1);
            bool gap_r = (i < 7 && a[i + 2] == 1);
            if (adj_l || adj_r || gap_l || gap_r) {
                out.pair_taatsu++;
                // 中对搭: pair + adjacent middle tile (ranks 2..8, not edge 12/89)
                if ((adj_l && i >= 2 && i <= 7) || (adj_r && i >= 1 && i <= 6)) {
                    out.middle_pair_taatsu++;
                }
            }
        }
    }

    // Greedy extraction of melds, then pairs & taatsu for block count estimation
    std::array<uint8_t, 9> b = a;
    for (int i = 0; i < 9; ++i) {
        while (b[i] >= 3) {
            b[i] -= 3;
            out.complete_melds++;
        }
        while (i <= 6 && b[i] >= 1 && b[i + 1] >= 1 && b[i + 2] >= 1) {
            b[i]--;
            b[i + 1]--;
            b[i + 2]--;
            out.complete_melds++;
        }
    }

    // Track wait targets of remaining taatsu to detect overlapping ukeire
    std::array<int, 9> ukeire_hit{};
    for (int i = 0; i < 9; ++i) {
        if (b[i] >= 2) {
            b[i] -= 2;
            out.pairs++;
            ukeire_hit[i]++;
        }
    }
    for (int i = 0; i < 8; ++i) {
        while (b[i] >= 1 && b[i + 1] >= 1) {
            b[i]--;
            b[i + 1]--;
            if (i == 0 || i == 7) {
                out.penchan++;
                ukeire_hit[i == 0 ? 2 : 6]++;
            } else {
                out.ryanmen++;
                ukeire_hit[i - 1]++;
                ukeire_hit[i + 2]++;
            }
        }
    }
    for (int i = 0; i < 7; ++i) {
        while (b[i] >= 1 && b[i + 2] >= 1) {
            b[i]--;
            b[i + 2]--;
            out.kanchan++;
            ukeire_hit[i + 1]++;
        }
    }
    for (int h : ukeire_hit) {
        if (h >= 2) out.has_overlap_ukeire = true;
    }
}

void push_unique(std::vector<MatchedRuleTag>& list, MatchedRuleTag tag) {
    for (const auto& existing : list) {
        if (existing.tag_id == tag.tag_id) return;
    }
    list.push_back(std::move(tag));
}

} // namespace

BlockSummary analyze_hand_blocks(const Hand& hand, Suit void_suit) {
    BlockSummary out;
    out.complete_melds = hand.meld_count();

    for (int s = 0; s < 3; ++s) {
        if (static_cast<Suit>(s) == void_suit) continue;
        std::array<uint8_t, 9> arr{};
        for (int r = 0; r < 9; ++r) arr[r] = hand.counts[s * 9 + r];
        scan_suit_patterns(arr, out);
    }

    int taatsu = out.ryanmen + out.kanchan + out.penchan;
    out.total_blocks = out.complete_melds + out.pairs + taatsu;

    // Classify canonical 1-shanten structures from core notes (雀理手札)
    if (out.complete_melds == 3 && out.pairs == 0 && taatsu >= 2) {
        out.has_siren_taijiao = true;
        out.yijinting_label = (out.ryanmen >= 2) ? "标准四人抬轿（双面+双面）" : "四人抬轿（无将一向听）";
    }
    if (out.complete_melds == 2 && (out.has_five_run || out.has_four_run || out.has_ankou_single || out.has_ankou_jump) &&
        taatsu >= 1) {
        out.has_qiren_taijiao = true;
        if (out.yijinting_label.empty()) out.yijinting_label = "七人抬轿结构";
    }
    if (out.complete_melds == 2 && out.pairs == 2 && taatsu == 1) {
        out.has_liangduiban = true;
        out.yijinting_label = "两对半（完全一向听 · 高级）";
    } else if (out.complete_melds == 2 && out.pairs == 1 && taatsu >= 2) {
        out.has_yiduishuangda = true;
        out.yijinting_label = "一对双搭（中级一向听）";
    } else if (out.complete_melds == 3 && out.pairs == 1 && taatsu == 0) {
        out.has_yiduisandan = true;
        out.yijinting_label = "一对三单（顶级一向听）";
    }

    return out;
}

std::vector<MatchedRuleTag> classify_discard_tags(
    const Hand& hand14,
    TileId user_discard,
    TileId best_discard,
    Suit void_suit,
    int shanten_after_best,
    int ukeire_kinds_best,
    int ukeire_count_best) {
    std::vector<MatchedRuleTag> tags;

    // 1. Sichuan void suit discipline
    if (void_suit != Suit::None && hand14.has_suit(void_suit)) {
        int vc = hand14.count_suit(void_suit);
        if (tile_suit(user_discard) != void_suit) {
            push_unique(tags, {
                "must_discard_void",
                "川麻有缺先打缺",
                "手牌仍有 " + std::to_string(vc) + " 张定缺花色（" + suit_to_zh(void_suit) +
                    "），按川麻规则未打完缺门前无法胡牌，应优先清缺。",
                100
            });
        } else if (vc >= 2) {
            int ur = tile_rank(user_discard);
            int br = tile_rank(best_discard);
            if ((ur == 1 || ur == 9) && (br >= 3 && br <= 7)) {
                push_unique(tags, {
                    "void_discard_order",
                    "缺门先打中张、后打边张",
                    "多张缺门牌时优先先切中张 " + tile_to_zh(best_discard) +
                        "，避免留到中盘点炮顺子，边张 " + tile_to_zh(user_discard) + " 可后打。",
                    90
                });
            }
        }
    }

    auto blocks14 = analyze_hand_blocks(hand14, void_suit);

    Hand after_best = hand14;
    after_best.remove(best_discard);
    auto blocks_best = analyze_hand_blocks(after_best, void_suit);

    // 2. 六搭不拆三
    if (blocks14.total_blocks >= 6 && blocks14.pair_taatsu >= 1) {
        std::string detail = "当前手牌处于六搭超载且含对搭结构（共 " + std::to_string(blocks14.pairs) + " 对）。";
        if (blocks14.middle_pair_taatsu > 0 && blocks14.pairs >= 2) {
            detail += "中对搭优先保留，优先拆其他孤立弱搭。";
        } else if (blocks14.pairs == 1) {
            detail += "仅一对时遵循「一对定将」，保留独立好搭子。";
        }
        push_unique(tags, {"six_blocks_keep_three", "六搭不拆三", detail, 92});
    }

    // 3. 有将打边肚 / 无将打大肚
    if (blocks14.has_biandu || blocks14.has_dadu) {
        std::string detail = blocks14.pairs >= 1
            ? "手牌已有将眼，遵循「有将打边肚（靠搭）」原则保留高效搭子。"
            : "手牌当前无将，遵循「无将打大肚（靠对）」原则利用中膨复合形快速做将。";
        push_unique(tags, {"biandu_vs_dadu", "有将打边肚、无将打大肚", detail, 84});
    }

    // 4. 一对定将 / 两对拆搭 / 三对拆对 / 四对碰牌 / 五对摸一
    if (blocks14.pairs >= 3) {
        std::string detail;
        if (blocks14.pairs >= 5) {
            detail = "手牌已有 " + std::to_string(blocks14.pairs) + " 对，遵循「五对摸一 / 六对单调」主攻七对（含龙七对）。";
            push_unique(tags, {"qidui_pivot", "七对与龙七对路线", detail, 88});
        } else if (blocks14.pairs == 4) {
            detail = "手牌已有 4 对，遵循「四对碰牌」可兼顾碰碰胡与七对摇摆。";
        } else {
            detail = "手牌已有 3 对，若搭子充足遵循「三对拆对」避免对子过多拖慢顺子进张。";
        }
        push_unique(tags, {"pair_count_rule", "对子口诀（一对定将/三对拆对/五对摸一）", detail, 82});
    }

    // 5. 先拆边后拆卡 & 重叠进张
    if (blocks14.penchan > 0 && (blocks14.kanchan > 0 || blocks14.ryanmen > 0) && blocks14.total_blocks >= 6) {
        push_unique(tags, {
            "edge_before_kanchan",
            "先拆边后拆卡",
            "六搭拆搭时，边搭（12/89）改良极弱，通常优先于嵌搭与双面搭拆除。",
            78
        });
    }
    if (blocks14.has_overlap_ukeire) {
        push_unique(tags, {
            "overlap_ukeire",
            "避免重叠进张损耗",
            "手牌中存在搭子争夺同一张有效进张的情况，拆搭应优先消除重复进张。",
            74
        });
    }

    // 6. 四人抬轿 / 七人抬轿 / 一进听结构分级
    if (blocks_best.has_siren_taijiao) {
        push_unique(tags, {
            "siren_taijiao",
            "四人抬轿结构",
            "切 " + tile_to_zh(best_discard) + " 后形成" + blocks_best.yijinting_label + "，有效进张达 " +
                std::to_string(ukeire_kinds_best) + " 门 " + std::to_string(ukeire_count_best) + " 张。",
            86
        });
    }
    if (blocks_best.has_qiren_taijiao) {
        push_unique(tags, {
            "qiren_taijiao",
            "七人抬轿结构",
            "切 " + tile_to_zh(best_discard) + " 后保留复合连张+搭子的七人抬轿结构，兼具速度与好形率。",
            86
        });
    }
    if (!blocks_best.yijinting_label.empty() && shanten_after_best == 1) {
        push_unique(tags, {
            "yijinting_tier",
            "一进听结构选叫：" + blocks_best.yijinting_label,
            "保留更高等级的一进听结构，可显著提升上听速度与听牌质量。",
            80
        });
    }

    // 7. 强靠对 / 听牌复合形
    if (blocks_best.has_seven_run || (blocks_best.has_ankou_single && (blocks_best.has_biandu || blocks_best.has_dadu))) {
        push_unique(tags, {
            "strong_kaodui",
            "强靠对与复合听牌结构",
            "手牌含高价值单色复合形，切牌应完整保留核心连张与暗刻组合。",
            76
        });
    }

    // 8. 清一色趋势判定 (8+ tiles in one suit after discarding)
    for (int s = 0; s < 3; ++s) {
        Suit su = static_cast<Suit>(s);
        if (su == void_suit) continue;
        int cnt = after_best.count_suit(su);
        for (const auto& m : after_best.melds) {
            if (tile_suit(m.base_tile) == su) cnt += 3;
        }
        if (cnt >= 9) {
            push_unique(tags, {
                "qingyise_pivot",
                "清一色大番趋势",
                suit_to_zh(su) + "子已达 " + std::to_string(cnt) + " 张，可重点权衡清一色转章与平胡速胡。",
                79
            });
            break;
        }
    }

    // 9. 孤立牌与一四七/二五八/三六九筋线口诀
    if (is_terminal(best_discard) && shanten_after_best >= 2) {
        push_unique(tags, {
            "isolated_tile_value",
            "孤立牌价值（中张优于边张）",
            "序中盘优先处理边张孤立牌 " + tile_to_zh(best_discard) + "，保留中张 3~7 的靠张弹性。",
            65
        });
    }
    // Check 1-4-7 / 2-5-8 / 3-6-9 pattern in any suit
    for (int s = 0; s < 3; ++s) {
        if (static_cast<Suit>(s) == void_suit) continue;
        bool has147 = hand14.counts[s * 9 + 0] && hand14.counts[s * 9 + 3] && hand14.counts[s * 9 + 6];
        bool has258 = hand14.counts[s * 9 + 1] && hand14.counts[s * 9 + 4] && hand14.counts[s * 9 + 7];
        bool has369 = hand14.counts[s * 9 + 2] && hand14.counts[s * 9 + 5] && hand14.counts[s * 9 + 8];
        if (has147 || has258 || has369) {
            push_unique(tags, {
                "suji_147_258_369",
                "一四七打一、二五八打五、三六九打九",
                "同色存在筋线跳张组合，无多余联络时可按筋线口诀精简舍牌。",
                68
            });
            break;
        }
    }

    std::sort(tags.begin(), tags.end(),
              [](const MatchedRuleTag& a, const MatchedRuleTag& b) { return a.importance > b.importance; });
    return tags;
}

std::vector<MatchedRuleTag> classify_wait_pattern_tags(const Hand& hand13, Suit void_suit) {
    std::vector<MatchedRuleTag> tags;
    auto b = analyze_hand_blocks(hand13, void_suit);

    if (b.has_seven_run) {
        push_unique(tags, {"wait_patterns", "七连牌型 -> 听筋线", "含七连结构（如 1234567），典型三面筋线听牌。", 90});
    } else if (b.has_five_run) {
        push_unique(tags, {"wait_patterns", "五连牌型 -> 听筋线", "含五连结构（如 34567），向两侧筋线听牌。", 88});
    } else if (b.has_four_run) {
        push_unique(tags, {"wait_patterns", "四连牌型 -> 听两头", "含四连结构（如 4567），典型两头单骑听牌。", 85});
    }

    if (b.has_ankou_single) {
        push_unique(tags, {"multi_wait_shapes", "暗刻+单张 -> 单张+两头", "暗刻旁连单张，既可单调又可拆刻成顺听三面。", 87});
    } else if (b.has_ankou_jump) {
        push_unique(tags, {"multi_wait_shapes", "暗刻+跳张 -> 跳张+中间", "暗刻带跳张，听跳张本身与中间嵌张。", 84});
    }

    if (b.has_biandu || b.has_dadu) {
        push_unique(tags, {"strong_kaodui", "复合型听牌（边肚/大肚）", "先抽暗刻或顺子再定位将眼，避免漏算多面听。", 82});
    }
    return tags;
}

} // namespace mt
