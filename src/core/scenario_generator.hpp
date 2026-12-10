#pragma once

#include "core/ruleset.hpp"
#include "core/situation.hpp"

#include <cstdint>
#include <optional>
#include <random>

namespace mt {

enum class PhaseFilter : uint8_t {
    Any = 0,
    Opening,
    Middle,
    Late
};

struct GenerateOptions {
    DrillMode mode = DrillMode::RandomMatch;
    PhaseFilter phase_filter = PhaseFilter::Any;
    bool force_defense_threat = false;
    std::optional<uint32_t> seed; // Deterministic seed for reproducible tests
};

class ScenarioGenerator {
public:
    explicit ScenarioGenerator(uint32_t seed = std::random_device{}());

    TableScenario generate(const IRuleset& ruleset, const GenerateOptions& opts = {});

private:
    std::mt19937 rng_;
    uint64_t seq_counter_ = 0;

    TableScenario generate_random_match(const IRuleset& ruleset, const GenerateOptions& opts);
    TableScenario generate_dingque(const IRuleset& ruleset);
    TableScenario generate_swap_three(const IRuleset& ruleset);
    TableScenario generate_koujue_chaidada(const IRuleset& ruleset, const GenerateOptions& opts);
    TableScenario generate_must_know_shapes(const IRuleset& ruleset, const GenerateOptions& opts);
    TableScenario generate_tenpai_speed(const IRuleset& ruleset);
    TableScenario generate_xuanjiao_defense(const IRuleset& ruleset, const GenerateOptions& opts);
    TableScenario generate_peng_gang_decision(const IRuleset& ruleset, const GenerateOptions& opts);
    TableScenario generate_endgame_chajiao(const IRuleset& ruleset, const GenerateOptions& opts);

    void populate_realistic_context(
        TableScenario& sc,
        const TileSpace& space,
        int target_turn,
        bool inject_strong_threat);
    TileId pick_from_pool(std::array<uint8_t, kMaxTileTypes>& remaining_pool, Suit preferred_suit = Suit::None);
};

} // namespace mt
