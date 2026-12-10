#pragma once

#include "core/ruleset.hpp"

namespace mt {

class SichuanRuleset final : public IRuleset {
public:
    std::string id() const override { return "sichuan"; }
    std::string short_name() const override { return "四川麻将"; }
    std::string display_name() const override { return "四川麻将（血战/川麻）"; }
    std::string tag_summary() const override { return "108张无字 · 换三张 · 定缺 · 查大叫与刮风下雨"; }
    std::string description() const override {
        return "万/筒/条共 108 张无字牌，必须定缺一门，不可吃牌，支持换三张、碰杠抉择、平胡/清一色/龙七对与残局查叫。";
    }
    TileSpace tile_space() const override { return TileSpace{true, true, true, false}; }

    bool requires_void_suit() const override { return true; }
    bool supports_swap_three() const override { return true; }
    bool allow_chi() const override { return false; }
    bool allow_seven_pairs() const override { return true; }
    bool allow_four_as_two_pairs() const override { return true; }

    std::vector<DrillDescriptor> supported_drills() const override {
        return {
            {DrillMode::Dingque,          "定缺专项",   "开局三门对比选缺"},
            {DrillMode::SwapThree,        "换三张专项", "同色换3张 · 留整舍零"},
            {DrillMode::KoujueChaidada,   "口诀拆搭",   "六搭不拆三 · 边肚大肚"},
            {DrillMode::MustKnowShapes,   "必记牌型",   "四人/七人抬轿 · 强靠对"},
            {DrillMode::TenpaiSpeed,      "听牌速算",   "多面听与复合听口多选"},
            {DrillMode::XuanjiaoDefense,  "选叫与盯防", "一进听分级 · 天缺控牌"},
            {DrillMode::PengGangDecision, "碰杠抉择",   "过碰杠 · 刮风防抢杠"},
            {DrillMode::EndgameChajiao,   "残局查叫",   "查大叫退税 · 海底防多响"}
        };
    }

    AnalysisReport analyze_discards(const TableScenario& scenario) const override;
    DingqueReport evaluate_dingque(const Hand& hand) const override;
    SwapThreeReport evaluate_swap_three(const Hand& hand) const override;
    MeldDecisionReport evaluate_meld_decision(const TableScenario& scenario) const override;
};

} // namespace mt
