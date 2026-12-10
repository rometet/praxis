#include "platform/BlockInfoRuntime.h"
#include "platform/BlockInfoSnapshot.h"
#include "core/BlockInfoPolicy.h"
#include "core/BlockInfoPanelPolicy.h"
#include "core/BlockRaycast.h"
#include "core/Settings.h"
#include "runtime/InformationRuntime.h"
#include "gui/GuiBridge.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/client/ClientExitLevelEvent.h"
#include "ll/api/event/world/ClientLevelTickEvent.h"
#include "ll/api/service/Bedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/dimension/Dimension.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/block/states/BuiltInBlockStates.h"
#include "mc/world/item/DiggerItem.h"
#include "mc/world/item/Item.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/item/ItemTier.h"
#include "mc/world/interactions/mining/MineBlockItemEffectType.h"
#include "mc/world/Direction.h"
#include "mc/world/phys/HitResult.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/item/ItemActor.h"
#include "mc/world/actor/player/Inventory.h"
#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace praxis::companion {
namespace {
std::mutex mutex;
std::atomic_bool installed{};
std::atomic_bool loggedFirstLine{};
std::atomic<unsigned> shown{};
// Bounded snapshot-side icon diagnostics (round 6). These run on the client
// tick thread, where the owned ItemStack is created, and answer "did the probe
// actually produce a renderable stack?" without spamming the log.
std::atomic<unsigned> iconSnapshotTraceBudget{};
ll::event::ListenerPtr tickListener;
ll::event::ListenerPtr exitListener;

// The HUD only ever reads this owned copy. The probe that fills it runs on the
// client level thread, the same thread that mutates the level/chunk storage, so
// it cannot race a world update or chunk swap (the crash traces showed native
// getBlock/getLiquidBlock under WorldUpdateHook/TitleUpdateHook).
std::atomic<std::shared_ptr<BlockInfoHudSnapshot const>> publication{
    std::make_shared<BlockInfoHudSnapshot>()};
std::atomic<unsigned long long> lastProbeMs{};

// Reach used for the crosshair probe. The vanilla pick reach is 5 blocks in creative
// survival; the panel follows what the player could actually touch.
constexpr double blockInfoReach = 5.0;

// Only states exposed by the SDK's typed built-in state objects are read. A
// block that lacks one simply omits it; nothing is inferred from legacy data
// values. Bedrock facing ids: 0 down, 1 up, 2 north, 3 south, 4 west, 5 east.
std::vector<std::string> blockStateParts(Block const& block) {
    std::vector<std::string> parts;
    if (auto facing = block.getState<uchar>(BuiltInBlockStates::FacingDirection())) {
        switch (*facing) {
        case 0: parts.emplace_back("向き=下"); break;
        case 1: parts.emplace_back("向き=上"); break;
        case 2: parts.emplace_back("向き=北"); break;
        case 3: parts.emplace_back("向き=南"); break;
        case 4: parts.emplace_back("向き=西"); break;
        case 5: parts.emplace_back("向き=東"); break;
        default: break;
        }
    }
    if (auto direction = block.getState<Direction::Type>(BuiltInBlockStates::CardinalDirection())) {
        switch (*direction) {
        case Direction::Type::North: parts.emplace_back("方角=北"); break;
        case Direction::Type::South: parts.emplace_back("方角=南"); break;
        case Direction::Type::West: parts.emplace_back("方角=西"); break;
        case Direction::Type::East: parts.emplace_back("方角=東"); break;
        default: break;
        }
    }
    // VerticalHalf is not exported by the pinned 26.60 import library; leave it
    // out rather than reaching into its storage.
    return parts;
}

std::string stripFormatting(std::string text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\xc2' && i + 2 < text.size() && text[i + 1] == '\xa7') {
            i += 2;
            continue;
        }
        if (text[i] == '\xa7' && i + 1 < text.size()) {
            ++i;
            continue;
        }
        result.push_back(text[i]);
    }
    return result;
}

// Java Jade's harvest indicator relies on the actual loot/tool predicate.
// The pinned Bedrock SDK only exposes this block-level requirement here: never
// infer harvestability or a tool tier from destruction speed.
void appendMiningDetails(Block const& block, std::vector<std::string>& details) {
    if (block.getBlockType().mRequiresCorrectToolForDrops)
        details.emplace_back("採取: 適正道具が必要");
}


std::string distanceText(double distance) {    if (!(distance >= 0.0) || distance > 1.0e6) return {};
    char text[32]{};
    std::snprintf(text, sizeof(text), "%.1fm", distance);
    return text;
}

// Jade shows the provider/mod attribution when the source is known. For
// Bedrock the namespace before ':' is the only authoritative attribution the
// client receives; vanilla is "Minecraft", add-ons keep their own namespace.
std::string providerFor(std::string const& identifier) {
    auto const colon = identifier.find(':');
    if (colon == std::string::npos || colon == 0) return {};
    std::string const ns = identifier.substr(0, colon);
    if (ns == "minecraft") return "Minecraft";
    return ns;
}

// The crosshair target is resolved with Insight's outline-accurate raycast rather than
// ClientInstance::getLatestHitResult(), because the latter reports a thin block (torch,
// fence, flower, button, slab) as its whole cell: aiming at the empty half of the cell
// still named the torch. See core/BlockRaycast.h for the rationale and provenance.
// No SDK reference is allowed to be stored by this module: probeSnapshot() copies the eye and
// view vector, re-fetches the region from the live dimension, and returns an owned string.

// The chunks that can possibly be read are those within blockInfoReach of the eye, because
// every read below (the clip, the own-shape check, getChunkAt, getBlock) is confined to that
// sphere. `r` is in block units, so the reach is rounded up, and the cell under the eye is
// included too. Without this check a read that lands on a chunk the client does not have (a
// dimension edge, the first frames after a teleport, a chunk the server has not sent) makes
// BlockSource index a chunk folder that is not there: the classic 0xC0000005 nobody can
// catch with try/catch, because it is not an exception but a bad dereference.
bool probeVolumeLoaded(BlockSource const& region, Vec3 const& eye) noexcept {
    int const radius = static_cast<int>(blockInfoReach) + 1;
    // One tick in each axis: a partial block at the edge of the reach must be inside the
    // loaded volume, not one cell outside it.
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dz = -1; dz <= 1; ++dz) {
            BlockPos const cell{
                static_cast<int>(std::floor(eye.x)) + dx,
                static_cast<int>(std::floor(eye.y)),
                static_cast<int>(std::floor(eye.z)) + dz,
            };
            if (!region.hasChunksAt(cell, radius, /*ignoreClientChunk=*/false)) return false;
        }
    }
    return true;
}

// Never retain a BlockSource across frames. `Dimension::getBlockSourceFromMainChunkSource()`
// hands back the dimension's OWN mutable source, and the dimension destroys/replaces it
// when the level goes away (menu, disconnect, dimension change) or a remote chunk swap
// restacks its chunk source. The HUD draws once per frame, so every probe re-fetches the
// region from the live player and uses it only for the duration of this call; everything
// that outlives the call (eye, view vector, the formatted line) is an owned copy.
// Verified locally 2026-11-24: the same probe sequence with a retained source reads a
// retired source on the next frame and faults with 0xC0000005; re-fetching returns "".
std::shared_ptr<BlockInfoHudSnapshot> probeSnapshot() {
    auto       client = ll::service::getClientInstance();
    if (!client) return {};
    LocalPlayer* player = client->getLocalPlayer();
    if (!player) return {};
    // Only a player that is actually in a level has a dimension with a main chunk source;
    // asking a connecting/leaving player for one is what made the HUD unsafe on transition
    // frames.
    if (!player->isAlive()) return {};

    Vec3 const eye  = player->getEyePos();
    Vec3 const look = player->getViewVector(1.0f);
    if (!std::isfinite(eye.x) || !std::isfinite(eye.y) || !std::isfinite(eye.z)
        || !std::isfinite(look.x) || !std::isfinite(look.y) || !std::isfinite(look.z)) {
        return {};
    }

    // Fetched here, not earlier: the reference below is only valid while `player` and its
    // dimension are. Nothing stores it.
    BlockSource& region = player->getDimension().getBlockSourceFromMainChunkSource();
    if (!probeVolumeLoaded(region, eye)) return {};

    auto const hit = raycastToBlock(region, eye, look, blockInfoReach, /*passLiquids=*/false);
    if (!hit) {
        // No block in reach: fall back to the engine's own entity pick (the
        // same result the attack/interact path uses). Only real fields are
        // formatted; a missing name is reported as "?".
        auto const& latest = client->getLatestHitResult();
        if (latest.mType != HitResultType::Entity) return {};
        auto* actor = latest.getEntity();
        if (!actor) return {};
        auto const settings = informationOptions();
        auto const* options = settings.get();
        if (options && !options->blockInfoEntities) return {};
        std::string name = actor->getNameTag();
        if (name.empty()) name = actor->getTypeName();
        name = stripFormatting(name);
        auto const pos = actor->getPosition();
        double const dx = pos.x - eye.x, dy = pos.y - eye.y, dz = pos.z - eye.z;
        double const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
        auto snapshot = std::make_shared<BlockInfoHudSnapshot>();
        snapshot->entity = true;
        snapshot->title = name.empty() ? "?" : name;
        snapshot->identifier = actor->getTypeName();
        snapshot->provider = providerFor(snapshot->identifier);
        // Jade renders the actual dropped item icon for item entities. The
        // copy is taken on the client level thread; the render thread never
        // touches the ItemActor.
        if (auto* itemActor = ItemActor::tryGetFromEntity(actor->getEntityContext(), false)) {
            try {
                auto const& item = itemActor->item();
                if (!item.isNull()) {
                    snapshot->icon = item;
                    snapshot->icon.mShowPickUp = false;
                    snapshot->hasIcon = true;
                    auto itemName = item.getName();
                    if (!itemName.empty()) snapshot->title = stripFormatting(std::move(itemName));
                    if (item.mCount > 1)
                        snapshot->details.emplace_back("x" + std::to_string(item.mCount));
                }
            } catch (...) {
                snapshot->hasIcon = false;
            }
        }
        if (!actor->isAlive()) snapshot->details.emplace_back("死亡");
        if (options && options->blockInfoShowHealth && actor->getMaxHealth() > 0
            && actor->getHealth() >= 0) {
            char health[64]{};
            std::snprintf(health, sizeof(health), "HP %d/%d",
                actor->getHealth(), actor->getMaxHealth());
            snapshot->details.emplace_back(health);
        }
        if (options && options->blockInfoShowId && !snapshot->identifier.empty())
            snapshot->details.emplace_back(snapshot->identifier);
        if (auto text = distanceText(distance); !text.empty()
            && (!options || options->blockInfoShowDistance))
            snapshot->details.emplace_back(std::move(text));
        snapshot->line = blockInfoEntityLine(snapshot->title, actor->isAlive(),
            actor->getHealth(), actor->getMaxHealth(), distance,
            options ? options->blockInfoShowHealth : true,
            options ? options->blockInfoShowDistance : true);
        return snapshot;
    }

    // The hit cell must belong to a chunk this source currently has. The raycast can name a
    // cell at the reach edge that was unloaded between the clip and this read, and an
    // unguarded getBlock() indexes a null chunk (the classic border crash).
    if (!region.getChunkAt(hit->pos)) return {};
    Block const& block = region.getBlock(hit->pos);
    if (block.isAir()) return {};

    BlockInfoInput in;
    in.name   = hit->typeName;
    in.liquid = isLiquidBlock(block);
    in.air    = false;
    if (in.name.empty()) return {};

    auto const information = informationOptions();
    auto const* settings = information.get();
    BlockInfoOptions options;
    if (settings) {
        options.showStates = settings->blockInfoShowStates;
        options.useDisplayName = settings->blockInfoShowDisplayName;
        options.maxParts = static_cast<std::size_t>(std::clamp(settings->blockInfoMaxParts, 1, 6));
    }
    options.showHardness = false; // no SDK hardness getter on 26.60; never guess
    if (options.useDisplayName) in.displayName = stripFormatting(block.getDisplayName());
    if (options.showStates) in.states = blockStateParts(block);
    if (!blockInfoVisible(in, options)) return {};
    auto snapshot = std::make_shared<BlockInfoHudSnapshot>();
    snapshot->title = stripFormatting(blockInfoTitle(in, options));
    if (snapshot->title.empty()) snapshot->title = in.name;
    snapshot->identifier = in.name;
    snapshot->provider = providerFor(snapshot->identifier);
    appendMiningDetails(block, snapshot->details);
    auto const distance = (!settings || settings->blockInfoShowDistance)
        ? distanceText(hit->distance) : std::string{};
    bool const showId = settings && settings->blockInfoShowId && !snapshot->identifier.empty();
    std::size_t const stateBudget = blockInfoStateBudget(snapshot->details.size(),
        showId, !distance.empty());
    std::size_t parts = 0;
    if (options.showStates) {
        for (auto const& state : in.states) {
            if (parts >= std::min(options.maxParts, stateBudget) || state.empty()) break;
            if (state.find_first_of("\r\n\t") != std::string::npos) continue;
            snapshot->details.push_back(state);
            ++parts;
        }
    }
    // Upstream Jade shows the registry id only when the user enables it; it is
    // long, ASCII and lower value than the block data, so it is opt-in here too.
    if (showId) snapshot->details.emplace_back(snapshot->identifier);
    if (!distance.empty()) snapshot->details.emplace_back(distance);
    // Actual item/block icon, copied on the client thread. The render thread
    // only sees this owned ItemStack, never the live BlockSource.
    try {
        snapshot->icon.reinit(block, 1);
        snapshot->hasIcon = !snapshot->icon.isNull();
        if (snapshot->hasIcon) {
            // A freshly reinit'ed stack has no inventory pickup history. The
            // item renderer's GuiItemPopTransform is the only animation on this
            // path, and the verified Shulker preview disables the same pop
            // transform for injected icons; do the same for the owned HUD copy
            // so a pickup-pop state cannot shrink the icon.
            snapshot->icon.mShowPickUp = false;
        }
        if (iconSnapshotTraceBudget.fetch_add(1, std::memory_order_relaxed) < 6) {
            char message[224]{};
            std::snprintf(message, sizeof(message),
                "BLOCKINFO_ICON_SNAPSHOT block=%.96s hasIcon=%d stack=%s item=%.72s",
                snapshot->identifier.c_str(), snapshot->hasIcon ? 1 : 0,
                snapshot->icon.isNull() ? "null" : "ok",
                snapshot->icon.isNull() ? "" : snapshot->icon.getTypeName().c_str());
            logGuiInfo(message);
        }
    } catch (...) {
        snapshot->hasIcon = false;
        logGuiInfo("BLOCKINFO_ICON_SNAPSHOT block-icon reinit threw; icon omitted");
    }
    // Distance is appended inside the policy so the 96-character cap is still enforced.
    snapshot->line = blockInfoLineWithDistance(in, options, hit->distance,
                                               settings ? settings->blockInfoShowDistance : true);
    return snapshot;
}

void clearPublishedSnapshot() noexcept {
    auto current = publication.load(std::memory_order_acquire);
    if (current && !current->line.empty())
        publication.store(std::make_shared<BlockInfoHudSnapshot const>(), std::memory_order_release);
}

// Runs on the client level thread (ClientLevelTickEvent), never on the ImGui
// render thread. All borrowed Minecraft references die inside this call.
void collect() noexcept {
    if (!installed.load(std::memory_order_acquire) || !runtimeReady.load(std::memory_order_acquire))
        return;
    auto options = informationOptions();
    auto const* o = options.get();
    if (!o || !o->blockInfoHud) { clearPublishedSnapshot(); return; }
    std::lock_guard lock(mutex);
    auto const generation = worldGeneration.load(std::memory_order_acquire);
    if (generation == 0) { clearPublishedSnapshot(); return; }
    // The HUD is frame-driven; one probe per client tick is enough and keeps
    // the crosshair read cheap.
    auto const now = GetTickCount64();
    auto const previous = lastProbeMs.load(std::memory_order_relaxed);
    if (previous && now - previous < 40) return;
    lastProbeMs.store(now, std::memory_order_relaxed);
    std::shared_ptr<BlockInfoHudSnapshot> snapshot;
    try {
        snapshot = probeSnapshot();
    } catch (...) {
        clearPublishedSnapshot();
        return;
    }
    if (worldGeneration.load(std::memory_order_acquire) != generation
        || !runtimeReady.load(std::memory_order_acquire)) {
        clearPublishedSnapshot();
        return;
    }
    if (!snapshot || snapshot->line.empty()) { clearPublishedSnapshot(); return; }
    snapshot->generation = generation;
    snapshot->observedMs = now;
    publication.store(std::move(snapshot), std::memory_order_release);
}
} // namespace

bool installBlockInfoRuntime() {
    if (installed.exchange(true)) return true;
    try {
        tickListener = ll::event::EventBus::getInstance().emplaceListener<ll::event::ClientLevelTickEvent>(
            [](auto&) {
                try { collect(); } catch (...) { clearPublishedSnapshot(); }
            });
        exitListener = ll::event::EventBus::getInstance().emplaceListener<ll::event::ClientExitLevelEvent>(
            [](auto&) { clearPublishedSnapshot(); });
    } catch (...) {
        tickListener.reset();
        exitListener.reset();
        installed.store(false);
        return false;
    }
    if (!tickListener) {
        exitListener.reset();
        installed.store(false);
        return false;
    }
    logGuiInfo("BLOCKINFO_RUNTIME_READY client-tick-snapshot raycast=Insight-outline-line-of-sight reach=5.0");
    return true;
}

void stopBlockInfoRuntime() noexcept {
    installed.store(false);
    if (tickListener) {
        (void)ll::event::EventBus::getInstance().removeListener<ll::event::ClientLevelTickEvent>(tickListener);
        tickListener.reset();
    }
    if (exitListener) {
        (void)ll::event::EventBus::getInstance().removeListener<ll::event::ClientExitLevelEvent>(exitListener);
        exitListener.reset();
    }
    clearPublishedSnapshot();
    lastProbeMs.store(0, std::memory_order_relaxed);
}

// Called once per frame by the native Jade-style panel. Only the owned
// snapshot is touched: no World, BlockSource, Block or actor is dereferenced
// on the render thread.
std::shared_ptr<BlockInfoHudSnapshot const> blockInfoSnapshotForHud() {
    if (!installed.load(std::memory_order_acquire)) return {};
    auto snapshot = publication.load(std::memory_order_acquire);
    if (!snapshot || snapshot->line.empty()) return {};
    if (!blockInfoSnapshotFresh(snapshot->generation,
            worldGeneration.load(std::memory_order_acquire),
            snapshot->observedMs, GetTickCount64())) return {};
    return snapshot;
}

// Called once per frame by the GUI host; returns the line to draw (empty = nothing).
// This path touches only the owned snapshot: no World, BlockSource, Block or
// actor is dereferenced on the render thread.
std::string blockInfoLineForHud() {
    auto snapshot = blockInfoSnapshotForHud();
    if (!snapshot) return {};
    if (!loggedFirstLine.exchange(true)) {
        // One-shot evidence line: proves the client-tick probe -> snapshot -> HUD
        // path actually ran in a live client.
        std::string message = "BLOCKINFO_FIRST_LINE ";
        message += snapshot->line;
        logGuiInfo(message.c_str());
    }
    ++shown;
    return snapshot->line;
}

bool blockInfoRuntimeReady() noexcept {
    if (!installed.load(std::memory_order_acquire)) return false;
    try {
        auto client = ll::service::getClientInstance();
        return client && client->getLocalPlayer();
    } catch (...) {
        return false;
    }
}

std::string blockInfoStatus() {
    char text[160]{};
    std::snprintf(text, sizeof(text), "BlockInfo %s shown=%u",
                  installed.load() ? "ready" : "off", shown.load());
    return text;
}
} // namespace praxis::companion
