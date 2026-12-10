// BEI-07 runtime (companion; see THIRD_PARTY_NOTICES.md for BEI provenance).
// Drives one validated bei::actions::StationRun through the native
// ContainerScreenController of the currently open station screen.
//
// Fail-closed rules, matching the inventory tools:
//  - a run is armed only from a complete live observation of the open screen;
//  - screen identity (view pointer), observed stacks and world generation must
//    keep matching between steps or the run is aborted;
//  - request lifecycle rides the shared InventoryRequest barrier
//    (beginRequest/finishRequest), never a bare handlePlaceAmount.
#include "platform/StationPlacementRunner.h"

#include "core/Settings.h"
#include "platform/InventorySnapshot.h"

#include "ll/api/event/EventBus.h"
#include "ll/api/event/render/UIRenderEvent.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/gui/screens/controllers/ContainerScreenController.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/deps/shared_types/legacy/ContainerType.h"
#include "mc/world/containers/managers/controllers/ContainerManagerController.h"

#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bei::actions {
struct StationRun;
std::optional<StationRun> runStationPlacementForGui(bei::core::RecipeView const&, Station,
                                                    std::vector<bei::actions::StationStack> const&,
                                                    std::vector<bei::actions::StationStack> const&, int);
} // namespace bei::actions

namespace praxis::companion::bei_station {
namespace {

using namespace bei::actions;
using namespace bei::core;

struct ArmedRun {
    std::uint64_t             view{};      // ScreenView identity at arm time
    std::vector<StationStep>  steps;       // emitted by runStationPlacement
    std::vector<StationStack> inventory;   // observation the plan was validated against
    std::vector<StationStack> station;     // station observation at plan time
    std::string               stationCollection;
    Station                   stationKind{};
    std::size_t               next{};      // first step not yet acknowledged
    std::uint64_t             token{};     // live InventoryRequest lease, 0 when idle
    std::uint64_t             started{};   // GetTickCount64 at arm time
};

std::mutex               gMutex;
std::optional<RecipeView> gPending;
int                      gPendingSets{1};
std::optional<ArmedRun>  gRun;
std::string              gStatus{"idle"};

constexpr std::uint64_t kStepPacingMs  = 50;
constexpr std::uint64_t kPendingTtlMs  = 5000;
constexpr std::uint64_t kRunDeadlineMs = 60000;

void setStatus(std::string text) { gStatus = std::move(text); }

// Station kind for the open container screen, or nullopt for unsupported screens.
std::optional<Station> stationForContainerType(int raw) {
    using SharedTypes::Legacy::ContainerType;
    switch (static_cast<ContainerType>(raw)) {
    case ContainerType::Workstation:   return Station::Crafting;
    case ContainerType::Furnace:       return Station::Furnace;
    case ContainerType::BlastFurnace:  return Station::BlastFurnace;
    case ContainerType::Smoker:        return Station::Smoker;
    case ContainerType::SmithingTable: return Station::SmithingTable;
    default: return std::nullopt;
    }
}

// The station slots live in exactly one native collection. It is discovered
// from the live container controller map (never guessed): the collection is
// valid only when its size equals the plan's station slot count and it is not
// one of the player's own collections.
bool discoverStationCollection(ContainerManagerController& manager, int slots, Run& out,
                               std::string& rejectReason) {
    auto const& controllers = manager.mContainers.get();
    std::string found;
    for (auto const& [name, controller] : controllers) {
        if (name == "inventory_items" || name == "hotbar_items" || name == "armor_items"
            || name == "offhand_items") {
            continue;
        }
        if (!controller) continue;
        try {
            if (manager.getContainerSize(name) != slots) continue;
        } catch (...) { continue; }
        if (!found.empty() && found != name) {
            rejectReason = "ambiguous station slot collection";
            return false;
        }
        found = name;
    }
    if (found.empty()) {
        rejectReason = "no station slot collection of the expected size is open";
        return false;
    }
    out.stationCollection.assign(1, found);
    return true;
}

// The flat player inventory, in exactly the order the pure core expects
// (mirrors InventoryActions::context(): hotbar first when the screen splits it).
bool observeInventory(ContainerManagerController& manager, Run& out, std::string& rejectReason) {
    if (!manager.hasContainerController("inventory_items")) {
        rejectReason = "player inventory collection is not observable";
        return false;
    }
    int const size = manager.getContainerSize("inventory_items");
    if (size == 27) {
        if (!manager.hasContainerController("hotbar_items")
            || manager.getContainerSize("hotbar_items") != 9) {
            rejectReason = "player hotbar collection is not observable";
            return false;
        }
        for (int i = 0; i < 9; ++i) out.inventoryCollections.emplace_back("hotbar_items");
    } else if (size != 36) {
        rejectReason = "unsupported player inventory layout";
        return false;
    }
    for (int i = 0; i < size; ++i) out.inventoryCollections.emplace_back("inventory_items");
    if (out.inventoryCollections.size() != 36) {
        rejectReason = "player inventory observation is incomplete";
        return false;
    }
    for (int i = 0; i < 36; ++i) {
        try {
            auto const& raw = manager.getItemStack(out.inventoryCollections[static_cast<std::size_t>(i)], i);
            auto const value = stackValue(raw);
            StationStack slot;
            slot.count = value.count;
            slot.maxStack = value.maximum > 0 ? value.maximum : 64;
            slot.locked = value.locked;
            if (value.count > 0) {
                auto key = ItemKey::parse(value.key);
                if (!key) {
                    rejectReason = "unparsable observed item identity";
                    return false;
                }
                slot.key = *key;
            }
            out.inventory.push_back(slot);
        } catch (...) {
            rejectReason = "player inventory stack is unreadable";
            return false;
        }
    }
    return true;
}

bool observeStationSlots(ContainerManagerController& manager, Run& out, int slots,
                         std::string& rejectReason) {
    auto const& name = out.stationCollection.front();
    for (int i = 0; i < slots; ++i) {
        try {
            auto const& raw = manager.getItemStack(name, i);
            auto const value = stackValue(raw);
            StationStack slot;
            slot.count = value.count;
            slot.maxStack = value.maximum > 0 ? value.maximum : 64;
            slot.locked = value.locked;
            if (value.count > 0) {
                auto key = ItemKey::parse(value.key);
                if (!key) {
                    rejectReason = "unparsable station item identity";
                    return false;
                }
                slot.key = *key;
            }
            out.station.push_back(slot);
        } catch (...) {
            rejectReason = "station slot is unreadable";
            return false;
        }
    }
    return true;
}

// The BEI write-back: return every non-empty station slot to the inventory.
// Built from the *live* observation so it repairs whatever actually landed.
std::optional<std::vector<StationStep>> rollbackSteps(ContainerManagerController& manager, Run& run) {
    std::vector<StationStack> inventory;
    for (int i = 0; i < 36; ++i) {
        try {
            auto const value = stackValue(manager.getItemStack(run.inventoryCollections[static_cast<std::size_t>(i)], i));
            StationStack slot;
            slot.count = value.count;
            slot.maxStack = value.maximum > 0 ? value.maximum : 64;
            slot.locked = value.locked;
            if (value.count > 0) {
                auto key = ItemKey::parse(value.key);
                if (!key) return std::nullopt;
                slot.key = *key;
            }
            inventory.push_back(slot);
        } catch (...) { return std::nullopt; }
    }
    auto const& name = run.stationCollection.front();
    auto const slots = static_cast<int>(run.station.size());
    std::vector<StationStack> station;
    for (int i = 0; i < slots; ++i) {
        try {
            auto const value = stackValue(manager.getItemStack(name, i));
            StationStack slot;
            slot.count = value.count;
            slot.maxStack = value.maximum > 0 ? value.maximum : 64;
            slot.locked = value.locked;
            if (value.count > 0) {
                auto key = ItemKey::parse(value.key);
                if (!key) return std::nullopt;
                slot.key = *key;
            }
            station.push_back(slot);
        } catch (...) { return std::nullopt; }
    }
    return planStationRollback(inventory, station, 128);
}

void forgetPending() {
    gPending.reset();
}

// Arm from the pending request using a fresh observation of the open screen.
void tryArm(ContainerScreenController& screen, ContainerManagerController& manager,
            std::uint64_t generation, std::uintptr_t view, Service const& noSrv) {
    std::string rejectReason;
    Station station{Station::None};
    if (!stationForContainerType(static_cast<int>(manager.getContainerType()), station)) {
        setStatus("waiting for a supported station screen");
        return;
    }
    Run run;
    run.view = view;
    run.generation = generation;
    if (!observeInventory(manager, run, rejectReason)
        || !discoverStationCollection(manager,
                                      station == Station::Crafting ? 9 : 3 /* expanded below */,
                                      run, rejectReason)) {
        setStatus("cannot place: " + rejectReason);
        return;
    }
    int const slots =
        station == Station::Crafting
            ? (manager.getContainerSize(run.stationCollection.front()))
            : static_cast<int>(run.stationCollection.size());
    if (!observeStationSlots(manager, run, slots, rejectReason)) {
        setStatus("cannot place: " + rejectReason);
        return;
    }
    // Pool for the planner: aggregate the observed inventory.
    std::vector<PoolEntry> pool;
    for (auto const& slot : run.inventory) {
        if (slot.count <= 0 || slot.locked || slot.key.empty()) continue;
        bool merged = false;
        for (auto& entry : pool) {
            if (entry.key == slot.key && entry.maxStack == slot.maxStack) {
                entry.count += slot.count;
                merged = true;
                break;
            }
        }
        if (!merged) pool.push_back({slot.key, slot.count, slot.maxStack});
    }
    int const expectedGridSlots = station == Station::Crafting ? slots : -1;
    auto plan = planStationPlacement(*gPending, station, pool, gPendingSets, {}, {}, expectedGridSlots);
    if (!plan.ok) {
        setStatus("cannot place: " + plan.rejectReason);
        forgetPending();
        return;
    }
    auto emitted = runStationPlacement(*gPending, plan, run.inventory, run.station, 128);
    if (!emitted.ok || emitted.steps.empty()) {
        setStatus("cannot place: " + (emitted.rejectReason.empty() ? std::string("empty plan") : emitted.rejectReason));
        forgetPending();
        return;
    }
    run.started = GetTickCount64();
    run.lastStep = GetTickCount64();
    gRun.emplace(std::move(run));
    gArmedSteps = std::move(emitted.steps);
    setStatus("placing");
}
