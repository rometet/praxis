#pragma once
// BEI-07 station transfer composition: turn a RecipeView into a validated, fail-closed
// placement plan for one vanilla screen (2x2 inventory, 3x3 crafting table, furnace-like
// stations, smithing). Thin composition over the already-ported TransferPlanner pieces
// (stationFor/mapToGrid/assign/maxSets/pickFuel); the game-thread executor connects this
// to the InventoryRequest job machinery in a later step. No mc/ll includes.

#include "actions/TransferPlanner.h"

#include <string>
#include <vector>

namespace bei::actions {

/// One concrete placement: put `count` of `key` into the slot at `slot` of the opened
/// station screen. `slot` meaning depends on the station: crafting grids use row-major
/// cell indices of the gridSize grid; furnace-like screens use 0=input, 1=fuel;
/// smithing uses 0=template, 1=base, 2=addition.
struct PlacementStep {
    int          slot  = -1;
    core::ItemKey key;   ///< Concrete key (never a wildcard, never empty when placed).
    int          count = 0; ///< Min(count * sets, maxStack) — one stack per slot.
};

/// Validated transfer plan for one station screen. `ok` is false with an English
/// `rejectReason` whenever anything cannot be placed (BEI-07 acceptance: rejections
/// fail closed — no partial placement is ever returned).
struct StationPlan {
    Station                station = Station::None;
    int                    gridSize = 0;     ///< 2 or 3 for crafting grids, 0 otherwise.
    bool                   ok = false;
    std::string            rejectReason;
    std::vector<PlacementStep> steps;       ///< Empty when !ok.
    core::ItemKey          fuel;             ///< Furnace-like only; set when ok.
    int                    sets = 0;         ///< Accepted set count (<= requested).
};

/// Build the plan. `sets` requests how many crafts to place (clamped by maxSets).
/// `fuels` lists the player's fuel preference order for furnace-like stations
/// (see pickFuel); other stations ignore it. `expectedGridSlots` binds a crafting plan to
/// the observed station screen (4 for the inventory 2x2 grid, 9 for the crafting table;
/// -1 leaves the choice free): a plan for a different grid is rejected fail closed.
[[nodiscard]] StationPlan planStationPlacement(core::RecipeView const& recipe, Station station,
                                               std::vector<PoolEntry> const& pool, int sets,
                                               std::vector<core::ItemKey> const& fuels = {},
                                               std::vector<PoolEntry> const& fuelPool = {},
                                               int expectedGridSlots = -1);

} // namespace bei::actions
