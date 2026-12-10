#pragma once
// BEI-07 runtime step emission over the planStationPlacement() result.
//
// Ported from MiracleForest/BarelyEnoughItems @ 410ecfdeb794dd1b7d7844c0e3ea256091b069c8
// (LGPL-3.0-or-later, license bundle in licenses/BarelyEnoughItems/):
//   src/actions/StationTransfer.cpp
//     transfer()          :351-411  (plan first, evict inputs, place, fuel last, write back on failure)
//     moveToInventory()   :167-194  (same-key room first, then empty slots)
//     hasCursorItem()     :161-165
// The game-side executor binds the emitted steps to native SlotData via the flat address
// space documented on StationStep. Pure core: no mc/ll includes, no game objects.

#include "actions/StationPlacement.h"

#include <optional>
#include <string>
#include <vector>

namespace bei::actions {

/// One observed stack of a player-inventory or station slot (empty key = empty slot).
/// Pure mirror of the native observation; the game layer fills it from the live manager.
struct StationStack {
    core::ItemKey key;
    int  count    = 0;
    int  maxStack = 64;
    bool locked   = false; ///< Sort-pinned inventory stack; never consumed as a source.
};

/// One native move in the flat address space shared with the executor:
///   0..35  player inventory (hotbar first, same order as the Praxis inventory snapshot),
///   36+    station slots in StationPlan::steps slot order (crafting: row-major grid cells;
///          furnace-like: 36=input 37=fuel; smithing: 36=template 37=base 38=addition).
struct StationStep {
    int source{}, target{}, amount{};
};

/// Complete validated native run for one plan. Rejections are total: `ok` is false with an
/// English `rejectReason` and empty steps, and the executor never touches the game.
struct StationRun {
    bool                     ok{};
    std::string              rejectReason;
    std::vector<StationStep> steps; ///< Empty when !ok.
};

/// Observed station slot count implied by `plan` (-1 for a malformed plan: rejected).
[[nodiscard]] int stationSlotCount(StationPlan const& plan) noexcept;

/// Copy of `recipe` where every ingredient alternative with aux == -1 (Bedrock's "any aux"
/// in descriptors) is widened to ItemKey::ANY_AUX, so the planner's matches() sees what the
/// descriptor meant. The display path is unaffected.
[[nodiscard]] core::RecipeView normalizedForMatching(core::RecipeView const& recipe);

/// Pure, fail-closed emission of the ordered native move sequence for one StationPlan.
///
/// Order follows BEI StationTransfer.cpp:351-411:
///   1. every station slot the plan writes is emptied back into the inventory first
///      (crafting: the whole grid; furnace-like: the input slot, the fuel slot is kept;
///      smithing: template/base/addition), using moveToInventory's :167-194 ordering;
///   2. each planned input stack is drawn from the inventory (slot order, several stacks
///      may feed one cell);
///   3. fuel last, only when the fuel slot is empty after seating the input (whole best
///      stack, addFuel's :294-312 semantics; an empty plan fuel skips the step).
/// Every step is validated against a running simulation that mirrors applyMove()'s
/// invariants (same key + same maximum on a stocked destination, bounded by source count).
/// Any unsatisfiable step rejects the whole run before the executor touches the game.
[[nodiscard]] StationRun runStationPlacement(core::RecipeView const& recipe, StationPlan const& plan,
                                             std::vector<StationStack> const& inventory,
                                             std::vector<StationStack> const& stationSlots,
                                             int maxSteps = 128);

/// Replays the run's first `stepsUpTo` steps over copies of the observation
/// and reports the expected resulting stacks. This is the replay contract the
/// native executor checks itself against before each further write: the live
/// observation must equal this preview or the run is void. Fails closed:
/// false when the run is not ok, when `stepsUpTo` exceeds the step count, or
/// when any step would not apply against the replayed state (a malformed run
/// or a stale observation). The inputs are never modified.
[[nodiscard]] bool previewStationRun(StationRun const& run,
                                     std::vector<StationStack> const& inventory,
                                     std::vector<StationStack> const& station,
                                     std::size_t stepsUpTo,
                                     std::vector<StationStack>& outInventory,
                                     std::vector<StationStack>& outStation);

/// BEI StationTransfer.cpp:396-401 write-back ("Don't leave half-filled slots behind") as a
/// step emitter, exactly like planTransferRollback() for storage transfers: move every
/// non-empty station slot of `stationSlots` back into `inventory` (same-key room first, then
/// empty slots), bounded by `maxSteps`. nullopt when the write-back cannot be completed --
/// either because it would exceed `maxSteps` or because the inventory has no room left. A
/// partial restore is never returned: the caller must treat nullopt as "still stranded".
[[nodiscard]] std::optional<std::vector<StationStep>> planStationRollback(
    std::vector<StationStack> const& inventory, std::vector<StationStack> const& stationSlots,
    int maxSteps);

} // namespace bei::actions
