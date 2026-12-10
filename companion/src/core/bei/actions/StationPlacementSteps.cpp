// BEI-07 runtime step emission; see StationPlacementSteps.h for the contract.
#include "actions/StationPlacementSteps.h"

#include <algorithm>
#include <utility>

namespace bei::actions {

namespace {

/// Flat simulation slot; mirrors the invariants applyMove() enforces on StackValue.
struct SimSlot {
    core::ItemKey key;
    int           count{};
    int           maximum{};
    bool          locked{};
};

bool validObservation(std::vector<StationStack> const& values) {
    if (values.size() > 54) return false;
    for (auto const& s : values)
        if (s.count < 0 || s.maxStack < 0 || s.maxStack > 255 || (s.count > 0 && (s.key.empty() || s.key.isWildcard()
                || s.maxStack < 1 || s.count > s.maxStack)))
            return false;
    return true;
}

bool applyStep(std::vector<SimSlot>& values, StationStep const& step) {
    if (step.source < 0 || step.target < 0 || step.source == step.target
        || step.source >= static_cast<int>(values.size()) || step.target >= static_cast<int>(values.size()))
        return false;
    auto& from = values[static_cast<std::size_t>(step.source)];
    auto& to   = values[static_cast<std::size_t>(step.target)];
    if (from.locked || to.locked) return false;
    if (from.count <= 0 || step.amount <= 0 || step.amount > from.count) return false;
    if (to.count > 0 && (!(to.key == from.key) || to.maximum != from.maximum)) return false;
    if (to.count + step.amount > from.maximum) return false;
    int const stocked = to.count;
    if (!stocked) { to = {from.key, 0, from.maximum, false}; }
    to.count   = stocked + step.amount;
    from.count -= step.amount;
    if (!from.count) from = {};
    return true;
}

/// An empty slot carries maximum 0 so a stocked destination can never inherit capacity it
/// was never observed to have; applyStep() only reads the maximum of stocked slots.
SimSlot simSlotOf(StationStack const& s) {
    return {s.key, s.count, s.count > 0 || !s.key.empty() ? s.maxStack : 0, s.locked};
}

void toSim(std::vector<StationStack> const& values, std::vector<SimSlot>& out) {
    out.clear();
    out.reserve(values.size());
    for (auto const& s : values) out.push_back(simSlotOf(s));
}

/// BEI moveToInventory() :167-194 ordering: same-key stacks with room first, then empty slots.
/// Returns false when a leftover must stay in the slot (inventory full).
bool ejectSlot(std::vector<SimSlot>& values, int stationIndex, std::vector<StationStep>& steps,
               bool& stepCapHit, int maxSteps) {
    while (values[static_cast<std::size_t>(stationIndex)].count > 0) {
        int target = -1, amount = 0;
        for (int pass = 0; pass < 2 && target < 0; ++pass) {
            for (int i = 0; i < 36; ++i) {
                auto const& src = values[static_cast<std::size_t>(stationIndex)];
                auto const& dst = values[static_cast<std::size_t>(i)];
                if (dst.locked) continue;
                if (pass == 0) { // same key, still has room
                    if (dst.count <= 0 || !(dst.key == src.key) || dst.maximum != src.maximum) continue;
                    int const room = dst.maximum - dst.count;
                    if (room <= 0) continue;
                    target = i, amount = std::min(src.count, room);
                } else {         // then any empty slot
                    if (dst.count > 0) continue;
                    target = i, amount = src.count;
                }
                break;
            }
        }
        if (target < 0) return false;
        if (static_cast<int>(steps.size()) >= maxSteps) { stepCapHit = true; return false; }
        StationStep step{stationIndex, target, amount};
        if (!applyStep(values, step)) return false;
        steps.push_back(step);
    }
    return true;
}

} // namespace

int stationSlotCount(StationPlan const& plan) noexcept {
    switch (plan.station) {
    case Station::Crafting: return plan.gridSize > 0 ? plan.gridSize * plan.gridSize : -1;
    case Station::Furnace:
    case Station::BlastFurnace:
    case Station::Smoker: return 2;
    case Station::SmithingTable: return 3;
    default: return -1;
    }
}

core::RecipeView normalizedForMatching(core::RecipeView const& recipe) {
    auto widen = [](std::vector<core::IngredientView> slots) {
        for (auto& slot : slots)
            for (auto& alt : slot.alternatives)
                if (alt.aux == -1) alt.aux = core::ItemKey::ANY_AUX;
        return slots;
    };
    core::RecipeView out = recipe;
    out.inputs    = widen(recipe.inputs);
    out.outputs   = widen(recipe.outputs);
    out.catalysts = widen(recipe.catalysts);
    return out;
}

StationRun runStationPlacement(core::RecipeView const& recipe, StationPlan const& plan,
                               std::vector<StationStack> const& inventory,
                               std::vector<StationStack> const& stationSlots, int maxSteps) {
    auto reject = [](StationRun& run, char const* why) {
        run.rejectReason = why;
        run.steps.clear();
        return run;
    };

    StationRun run;
    if (!plan.ok) return reject(run, "plan was rejected");
    if (maxSteps < 1) return reject(run, "step cap too small");
    if (inventory.size() != 36) return reject(run, "inventory observation incomplete");
    // Inventory shorter than the full observation; the faulty station slots give a targeted rejection.
    if (!validObservation(inventory) || !validObservation(stationSlots))
        return reject(run, "malformed slot observation");
    int const slots = stationSlotCount(plan);
    if (slots < 0) return reject(run, "malformed plan");
    if (static_cast<int>(stationSlots.size()) != slots) return reject(run, "station slot observation incomplete");

    // The plan must still describe this recipe: re-derive the grid mapping and bound every
    // planned count by the recipe's own need (a stale plan/recipe pair never reaches the game).
    {
        int const sets = plan.sets;
        if (sets < 1) return reject(run, "plan has no accepted sets");
        if (plan.station == Station::Crafting) {
            auto mapping = mapToGrid(recipe, plan.gridSize);
            if (!mapping.fits) return reject(run, "recipe does not fit the planned grid");
            for (auto const& placement : plan.steps) {
                int owner = -1;
                for (int i = 0; i < static_cast<int>(mapping.cellOfInput.size()); ++i)
                    if (mapping.cellOfInput[static_cast<std::size_t>(i)] == placement.slot) owner = i;
                if (owner < 0 || recipe.inputs[static_cast<std::size_t>(owner)].empty()
                    || placement.count > std::max(1, recipe.inputs[static_cast<std::size_t>(owner)].count) * sets)
                    return reject(run, "planned slot does not match the recipe");
            }
        } else if (plan.station == Station::SmithingTable) {
            for (auto const& placement : plan.steps) {
                if (static_cast<std::size_t>(placement.slot) >= recipe.inputs.size()
                    || recipe.inputs[static_cast<std::size_t>(placement.slot)].empty()
                    || placement.count
                           > std::max(1, recipe.inputs[static_cast<std::size_t>(placement.slot)].count) * sets)
                    return reject(run, "planned slot does not match the recipe");
            }
        } else { // furnace-like
            if (plan.steps.size() != 1 || recipe.inputs.size() != 1 || recipe.inputs[0].empty()
                || plan.steps.front().slot != 0 || plan.steps.front().count > std::max(1, recipe.inputs[0].count) * sets)
                return reject(run, "planned slot does not match the recipe");
        }
    }

    std::vector<SimSlot> values;
    toSim(inventory, values);
    values.reserve(36 + static_cast<std::size_t>(slots));
    for (auto const& s : stationSlots) values.push_back(simSlotOf(s));
    std::vector<StationStep>& steps = run.steps;

    // 1. Evict: crafting resets the whole grid, furnace-like clears only the input slot (the
    // fuel slot is kept, BEI addFuel skips a stocked slot), smithing clears all three inputs.
    for (int slot = 0; slot < slots; ++slot) {
        bool const evicted = [&] {
            if (plan.station == Station::Crafting) return true;
            if (plan.station == Station::Furnace || plan.station == Station::BlastFurnace
                || plan.station == Station::Smoker)
                return slot == 0;
            return true; // smithing
        }();
        if (!evicted) continue;
        bool capHit = false;
        if (!ejectSlot(values, 36 + slot, steps, capHit, maxSteps))
            return reject(run, capHit ? "step cap exceeded while clearing the station"
                                      : "inventory is too full to empty the station");
    }

    // 2. Seat each planned input. The chosen key is concrete; count may need several stacks.
    for (auto const& placement : plan.steps) {
        if (placement.slot < 0 || placement.slot >= slots) return reject(run, "planned slot is out of the station");
        int const target = 36 + placement.slot;
        if (placement.key.empty() || placement.key.isWildcard() || placement.count <= 0)
            return reject(run, "planned placement is empty");
        int need = placement.count;
        for (int i = 0; i < 36 && need > 0; ++i) {
            auto const& src = values[static_cast<std::size_t>(i)];
            if (src.locked || !(src.key == placement.key) || src.count <= 0) continue;
            int amount;
            if (values[static_cast<std::size_t>(target)].count <= 0) amount = std::min(need, src.count);
            else {
                auto const& to = values[static_cast<std::size_t>(target)];
                if (to.maximum != src.maximum) continue; // incompatible stack kinds: skip, fail closed later
                int const room = to.maximum - to.count;
                if (room <= 0) continue;
                amount = std::min({need, room, src.count});
            }
            if (static_cast<int>(steps.size()) >= maxSteps) return reject(run, "step cap exceeded while seating inputs");
            StationStep step{i, target, amount};
            if (!applyStep(values, step)) return reject(run, "simulated placement step is not applicable");
            steps.push_back(step);
            need -= amount;
        }
        if (need > 0) return reject(run, "the inventory no longer covers the planned input");
    }

    // 3. Fuel last when the fuel slot is empty (BEI addFuel :294-312). A stocked slot is left
    // alone, exactly like BEI; a different stocked fuel means vanilla keeps burning its own.
    if (plan.station == Station::Furnace || plan.station == Station::BlastFurnace || plan.station == Station::Smoker) {
        constexpr int fuelSlot = 37;
        if (!plan.fuel.empty() && values[static_cast<std::size_t>(fuelSlot)].count <= 0) {
            if (plan.fuel.isWildcard()) return reject(run, "planned fuel is a wildcard");
            int best = -1;
            for (int i = 0; i < 36; ++i) {
                auto const& src = values[static_cast<std::size_t>(i)];
                if (src.locked || !(src.key == plan.fuel) || src.count <= 0) continue;
                if (best < 0 || src.count > values[static_cast<std::size_t>(best)].count) best = i;
            }
            if (best < 0) return reject(run, "the planned fuel is no longer in the inventory");
            StationStep step{best, fuelSlot, values[static_cast<std::size_t>(best)].count};
            if (static_cast<int>(steps.size()) >= maxSteps) return reject(run, "step cap exceeded while seating the fuel");
            if (!applyStep(values, step)) return reject(run, "simulated fuel step is not applicable");
            steps.push_back(step);
        }
    }

    run.ok = true;
    return run;
}

std::optional<std::vector<StationStep>> planStationRollback(std::vector<StationStack> const& inventory,
                                                            std::vector<StationStack> const& stationSlots,
                                                            int maxSteps) {
    if (maxSteps < 1 || inventory.size() != 36 || stationSlots.empty() || stationSlots.size() > 54) return std::nullopt;
    std::vector<SimSlot> values;
    toSim(inventory, values);
    for (auto const& s : stationSlots) values.push_back(simSlotOf(s));
    std::vector<StationStep> steps;
    for (int slot = 0; slot < static_cast<int>(stationSlots.size()); ++slot) {
        bool capHit = false;
        if (!ejectSlot(values, 36 + slot, steps, capHit, maxSteps)) return std::nullopt;
    }
    return steps;
}

} // namespace bei::actions
