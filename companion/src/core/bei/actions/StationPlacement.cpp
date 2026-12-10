// BEI-07 station transfer composition (see StationPlacement.h).
#include "actions/StationPlacement.h"

#include <algorithm>

namespace bei::actions {

namespace {
int poolEntryMaxStack(std::vector<PoolEntry> const& pool, core::ItemKey const& key) {
    for (auto const& entry : pool)
        if (entry.key == key) return entry.maxStack;
    return 64; // unknown entry: vanilla default
}
} // namespace

StationPlan planStationPlacement(core::RecipeView const& recipe, Station station,
                                 std::vector<PoolEntry> const& pool, int sets,
                                 std::vector<core::ItemKey> const& fuels,
                                 std::vector<PoolEntry> const& fuelPool, int expectedGridSlots) {
    StationPlan plan;
    plan.station = station;
    if (station == Station::None) { plan.rejectReason = "category is not transferable"; return plan; }
    if (sets < 1) { plan.rejectReason = "set count must be positive"; return plan; }
    sets = std::min(sets, 64);

    auto reject = [&](char const* why) {
        plan.rejectReason = why;
        plan.steps.clear();
        plan.fuel = {};
        plan.sets = 0;
        return plan;
    };

    switch (station) {
    case Station::Crafting: {
        if (mapToGrid(recipe, 3).fits && (expectedGridSlots != 4 || !mapToGrid(recipe, 2).fits))
            plan.gridSize = 3;                         // prefer the full table
        else if (mapToGrid(recipe, 2).fits) plan.gridSize = 2; // inventory 2x2
        else return reject("recipe does not fit the grid");
        if (expectedGridSlots > 0 && plan.gridSize * plan.gridSize != expectedGridSlots)
            return reject("recipe does not fit the observed grid");
        break;
    }
    case Station::Furnace:
    case Station::BlastFurnace:
    case Station::Smoker: {
        if (recipe.inputs.size() != 1 || recipe.inputs[0].empty())
            return reject("smelting expects exactly one input");
        break;
    }
    case Station::SmithingTable: {
        if (recipe.inputs.size() != 3) return reject("smithing expects template, base and addition");
        break;
    }
    case Station::None:
        return reject("category is not transferable");
    }

    int const affordable = maxSets(recipe, pool, sets);
    if (affordable < 1) return reject("inputs cannot be satisfied from the pool");
    plan.sets = affordable;
    auto assignment = assign(recipe, pool, plan.sets);
    if (!assignment.complete())
        return reject("inputs cannot be satisfied from the pool"); // race with maxSets: fail closed

    if (station == Station::Crafting) {
        auto mapping = mapToGrid(recipe, plan.gridSize);
        if (!mapping.fits) return reject("recipe does not fit the grid"); // cannot happen: re-derive fail closed
        for (std::size_t input = 0; input < recipe.inputs.size(); ++input) {
            int const cell = mapping.cellOfInput[input];
            if (cell < 0) continue; // empty input slot
            PlacementStep step;
            step.slot  = cell;
            step.key   = assignment.chosen[input];
            step.count = std::min(recipe.inputs[input].count * plan.sets,
                                  poolEntryMaxStack(pool, step.key));
            plan.steps.push_back(std::move(step));
        }
    } else if (station == Station::SmithingTable) {
        for (std::size_t input = 0; input < recipe.inputs.size(); ++input) {
            PlacementStep step;
            step.slot  = static_cast<int>(input);
            step.key   = assignment.chosen[input];
            step.count = std::min(recipe.inputs[input].count * plan.sets,
                                  poolEntryMaxStack(pool, step.key));
            plan.steps.push_back(std::move(step));
        }
    } else { // Furnace-like: input + fuel (fuel is mandatory per fail-closed acceptance).
        PlacementStep step;
        step.slot  = 0;
        step.key   = assignment.chosen[0];
        step.count = std::min(recipe.inputs[0].count * plan.sets,
                              poolEntryMaxStack(pool, step.key));
        core::ItemKey const inputKey = step.key; // kept before the move: the input itself is never fuel
        plan.steps.push_back(std::move(step));
        plan.fuel = pickFuel(fuels, fuelPool, inputKey);
        if (plan.fuel.empty() && fuels.empty()) {
            // No explicit preference: the first usable fuel in the pool wins (never the input).
            for (auto const& entry : (fuelPool.empty() ? pool : fuelPool)) {
                if (entry.count > 0 && !(entry.key == inputKey)) {
                    plan.fuel = entry.key;
                    break;
                }
            }
        }
        if (plan.fuel.empty()) return reject("no usable fuel in the pool");
    }
    plan.ok = true;
    return plan;
}

} // namespace bei::actions
