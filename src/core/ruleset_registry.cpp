#include "core/ruleset.hpp"
#include "core/general_ruleset.hpp"
#include "core/sichuan_ruleset.hpp"

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace mt {

RulesetRegistry::RulesetRegistry() {
    register_ruleset(std::make_shared<SichuanRuleset>());
    register_ruleset(std::make_shared<GeneralRuleset>());
}

RulesetRegistry& RulesetRegistry::instance() {
    static RulesetRegistry reg;
    return reg;
}

void RulesetRegistry::register_ruleset(std::shared_ptr<IRuleset> ruleset) {
    if (!ruleset) return;
    auto key = ruleset->id();
    auto it = by_id_.find(key);
    if (it != by_id_.end()) {
        for (auto& ptr : ordered_) {
            if (ptr->id() == key) ptr = ruleset;
        }
        it->second = std::move(ruleset);
    } else {
        ordered_.push_back(ruleset);
        by_id_[key] = std::move(ruleset);
    }
}

std::shared_ptr<IRuleset> RulesetRegistry::get(const std::string& id) const {
    auto it = by_id_.find(id);
    if (it != by_id_.end()) return it->second;
    return ordered_.empty() ? nullptr : ordered_.front();
}

std::vector<std::shared_ptr<IRuleset>> RulesetRegistry::list_all() const {
    return ordered_;
}

std::vector<RulesetCatalogItem> RulesetRegistry::catalog() const {
    std::vector<RulesetCatalogItem> out;
    out.reserve(ordered_.size() + 3);

    // 1. All concretely registered rulesets first (implemented = true)
    for (const auto& r : ordered_) {
        RulesetCatalogItem item;
        item.id = r->id();
        item.short_name = r->short_name();
        item.display_name = r->display_name();
        item.tag_summary = r->tag_summary();
        item.description = r->description();
        item.implemented = true;
        out.push_back(std::move(item));
    }

    // 2. Planned Chinese Mahjong expansion slots (auto-skipped once a concrete ruleset with the same id registers)
    static const std::vector<RulesetCatalogItem> kPlannedSlots = {
        {
            "guobiao",
            "国标麻将",
            "中国国标麻将（MCR）",
            "136张含字牌 · 8番起胡 · 81种番型组合",
            "国际竞技标准规则，注重门清吃碰凑番、番种路线规划与高番和牌效率。",
            false
        },
        {
            "guangdong",
            "广东麻将",
            "广东推倒胡 / 鸡平胡",
            "136张含字牌 · 推倒胡节奏 · 买马与杠牌",
            "快节奏华南主流玩法，强化平胡速听、混一色/清一色转章与碰杠抢听时机。",
            false
        }
    };

    for (const auto& slot : kPlannedSlots) {
        if (by_id_.find(slot.id) == by_id_.end()) {
            out.push_back(slot);
        }
    }
    return out;
}

} // namespace mt
