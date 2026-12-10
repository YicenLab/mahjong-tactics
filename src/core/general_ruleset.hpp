#pragma once

#include "core/ruleset.hpp"

namespace mt {

// General 108-tile no-void-suit Chinese Mahjong ruleset (通用无缺麻将 · 基础牌效)
// All 3 suits (Wan / Tong / Tiao) active without Dingque; standard 4-melds+1-pair and standard 7-pairs.
class GeneralRuleset final : public IRuleset {
public:
    std::string id() const override { return "general"; }
    std::string short_name() const override { return "通用麻将"; }
    std::string display_name() const override { return "通用无缺麻将（基础牌效）"; }
    std::string tag_summary() const override { return "108张全三门 · 无定缺 · 牌效拆搭与通用攻守"; }
    std::string description() const override {
        return "万/筒/条三门全用（无定缺约束），支持标准平胡、七对、对对胡与清一色，专注通用牌效与防守训练。";
    }
    TileSpace tile_space() const override { return TileSpace{true, true, true, false}; }

    bool requires_void_suit() const override { return false; }
    bool supports_swap_three() const override { return false; }
    bool allow_chi() const override { return true; }
    bool allow_seven_pairs() const override { return true; }
    bool allow_four_as_two_pairs() const override { return false; }

    std::vector<DrillDescriptor> supported_drills() const override {
        return {
            {DrillMode::KoujueChaidada,   "口诀拆搭",   "六搭不拆三 · 边肚大肚"},
            {DrillMode::MustKnowShapes,   "必记牌型",   "四人/七人抬轿 · 强靠对"},
            {DrillMode::TenpaiSpeed,      "听牌速算",   "多面听与复合听口多选"},
            {DrillMode::XuanjiaoDefense,  "选叫与防守", "牌河生熟张 · 绝张壁牌"},
            {DrillMode::PengGangDecision, "碰杠抉择",   "副露提速与门清攻守"}
        };
    }

    AnalysisReport analyze_discards(const TableScenario& scenario) const override;
    DingqueReport evaluate_dingque(const Hand& hand) const override;
    MeldDecisionReport evaluate_meld_decision(const TableScenario& scenario) const override;
};

} // namespace mt
