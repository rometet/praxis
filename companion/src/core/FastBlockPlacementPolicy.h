#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <string_view>
namespace praxis::companion {
inline constexpr bool fastPlacementFullCube(std::string_view id) noexcept {
    // Explicit allowlist: don't accelerate oriented/interactive or thin blocks.
    // Expand only after world tests. Include the most-used building blocks.
    constexpr std::array<std::string_view,19> types{{
        "minecraft:stone","minecraft:cobblestone","minecraft:dirt",
        "minecraft:grass_block","minecraft:deepslate","minecraft:cobbled_deepslate",
        "minecraft:stone_bricks","minecraft:bricks","minecraft:glass",
        "minecraft:obsidian","minecraft:netherrack","minecraft:end_stone",
        "minecraft:oak_planks","minecraft:spruce_planks","minecraft:birch_planks",
        "minecraft:acacia_planks","minecraft:cherry_planks",
        "minecraft:smooth_stone","minecraft:white_concrete"
    }};
    for(auto candidate:types)if(candidate==id)return true;
    // Other unrotated ordinary full building cubes, with no block-state
    // orientation. Exclude suffixes such as stairs, walls, slabs, doors,
    // trapdoors, logs, observers and redstone machinery.
    constexpr std::array<std::string_view,7> suffixes{{
        "_planks","_wool","_concrete","_terracotta",
        "_stained_glass","_bricks","_glass"
    }};
    if(!id.starts_with("minecraft:") || id.ends_with("_glazed_terracotta"))return false;
    for(auto suffix:suffixes)
        if(id.size()>suffix.size() && id.ends_with(suffix))return true;
    constexpr std::array<std::string_view,16> extra{{
        "minecraft:andesite","minecraft:polished_andesite",
        "minecraft:granite","minecraft:polished_granite",
        "minecraft:diorite","minecraft:polished_diorite",
        "minecraft:calcite","minecraft:tuff","minecraft:polished_tuff",
        "minecraft:chiseled_tuff","minecraft:blackstone","minecraft:polished_blackstone",
        "minecraft:sandstone","minecraft:red_sandstone",
        "minecraft:mud_bricks","minecraft:quartz_block"
    }};
    for(auto name:extra)if(name==id)return true;
    // Ordinary mineral storage cubes and ores. Generic _block is NOT a
    // whitelist: piston, command blocks, honey, bone, hay etc. stay excluded.
    constexpr std::array<std::string_view,17> storage{{
        "iron_block","gold_block","diamond_block","emerald_block",
        "lapis_block","redstone_block","coal_block","netherite_block",
        "copper_block","raw_iron_block","raw_gold_block",
        "raw_copper_block","amethyst_block","quartz_block",
        "moss_block","clay","packed_mud"
    }};
    auto const shortId=id.substr(sizeof("minecraft:")-1);
    for(auto candidate:storage)if(candidate==shortId)return true;
    constexpr std::array<std::string_view,17> ores{{
        "coal_ore","iron_ore","copper_ore","gold_ore",
        "redstone_ore","lapis_ore","diamond_ore","emerald_ore",
        "deepslate_coal_ore","deepslate_iron_ore",
        "deepslate_copper_ore","deepslate_gold_ore",
        "deepslate_redstone_ore","deepslate_lapis_ore",
        "deepslate_diamond_ore","deepslate_emerald_ore",
        "nether_gold_ore"
    }};
    for(auto candidate:ores)if(candidate==shortId)return true;
    return false;
}
// Prefer the placed-block ID if available; ItemStack::getTypeName can be
// reported differently from Block::getTypeName in some Bedrock builds.
inline constexpr bool fastPlacementEligibleHeld(
    std::string_view itemId,std::string_view blockId,
    bool hasBlockRef,bool isBlockPlanter,bool nullOrEmpty) noexcept {
    if(nullOrEmpty || (!hasBlockRef && !isBlockPlanter))return false;
    return fastPlacementFullCube(itemId) || fastPlacementFullCube(blockId);
}
// There is no separate multiplayer enable gate: the persisted master toggle is
// the only user-facing switch, and a joined multiplayer world auto-arms the
// bounded remote trial below (per-target/per-tick fence, rollback trip,
// cooldown re-arm). Offline play needs no arm at all.
// FastRightClick cannot repeat block placement in multiplayer (the
// independent safety gate in FastClick.cpp explicitly disallows it).
// Hence only OFFLINE fast-right advanced placement competes with
// FastBlockPlacement's native continuation. Do not silently veto the BDS
// experiment merely because the unrelated checkbox remains enabled.
inline constexpr bool fastPlacementCompetingBlockRepeat(
    bool multiplayer,bool fastRightEnabled,bool fastRightBlockPlacement) noexcept {
    return !multiplayer && fastRightEnabled && fastRightBlockPlacement;
}
// Offline continuation trusts the native support/face; multiplayer requires the
// latest hit to be the same unsnapped target so a stale prediction cannot become
// a ghost block. Regression for "worked once, then stopped after moving".
inline constexpr bool fastPlacementTargetAcceptable(bool multiplayer,bool hitMatches) noexcept {
    return !multiplayer || hitMatches;
}
// Remote BDS trial: at most one accelerated *native continuation* every
// three real client simulation ticks (150 ms at 20 TPS), with no repeated
// support+face target, even when render ticks accumulate many HitResults.
// This is NOT proof that a server accepts one placement per three ticks.
struct FastPlacementRemoteFence {
    std::uint64_t generation{},lastTick{};
    int lastX{},lastY{},lastZ{},lastFace{-1};
    bool reserve(std::uint64_t gen,std::uint64_t tick,int x,int y,int z,int face,
                 int minTicks=3) noexcept {
        if(!gen||!tick||face<0||face>=6)return false;
        minTicks=std::clamp(minTicks,3,40);
        if(generation!=gen) {reset();generation=gen;}
        if(lastTick && (tick<=lastTick || tick-lastTick<static_cast<std::uint64_t>(minTicks)))return false;
        if(lastTick && x==lastX && y==lastY && z==lastZ && face==lastFace)return false;
        lastTick=tick;lastX=x;lastY=y;lastZ=z;lastFace=face;
        return true;
    }
    void reset() noexcept {
        generation=lastTick=0;
        lastX=lastY=lastZ=0;lastFace=-1;
    }
};
// Per-target multiplayer continuation fence. The native $continueBuildBlock
// callback already carries the authoritative support+face, so an old
// HitResult must not gate it (that was the "stops after moving" bug). This
// fence only tracks actual emitted targets: one place per minTicks globally,
// one pending attempt per target, and pending attempts expire instead of
// permanently disabling the feature. Actual rollback/rejection detection lives
// in the runtime pending-prediction table, which distinguishes "still air"
// (missed/rejected) from "different block" (user or world change).
struct FastPlacementPendingFence {
    struct Entry {
        int x{}, y{}, z{}, face{};
        std::uint64_t tick{};
    };
    static constexpr std::size_t capacity = 32;
    std::array<Entry, capacity> entries{};
    std::size_t count{};
    std::uint64_t generation{}, lastTick{};

    void reset() noexcept {
        entries = {};
        count = 0;
        generation = lastTick = 0;
    }
    void prune(std::uint64_t tick) noexcept {
        constexpr std::uint64_t expiryTicks = 64;
        for (std::size_t i = 0; i < count;) {
            if (tick > entries[i].tick && tick - entries[i].tick >= expiryTicks) {
                entries[i] = entries[--count];
            } else {
                ++i;
            }
        }
    }
    bool admit(std::uint64_t gen, std::uint64_t tick, int x, int y, int z, int face,
               int minTicks = 3) noexcept {
        if (!gen || !tick || face < 0 || face >= 6) return false;
        minTicks = std::clamp(minTicks, 3, 40);
        if (gen != generation) { reset(); generation = gen; }
        if (lastTick && (tick <= lastTick || tick - lastTick < static_cast<std::uint64_t>(minTicks)))
            return false;
        prune(tick);
        for (std::size_t i = 0; i < count; ++i) {
            if (entries[i].x == x && entries[i].y == y && entries[i].z == z
                && entries[i].face == face) {
                // A still-pending same target is a duplicate; after expiry the
                // entry was pruned and a legitimate re-arm is allowed.
                return false;
            }
        }
        if (count >= capacity) return false;
        entries[count++] = Entry{x, y, z, face, tick};
        lastTick = tick;
        return true;
    }
    // A reservation describes one *emitted* native attempt, not a guaranteed
    // placement. When the native call demonstrably had no effect (the build
    // clock did not move and the destination is still empty), the reservation
    // must be released instead of blocking the same support+face for the whole
    // 64-tick expiry window. That starvation was the "almost every hook call
    // fence-rejected" behaviour in the round-3 real-device log.
    bool release(std::uint64_t gen, int x, int y, int z, int face) noexcept {
        if (gen != generation) return false;
        for (std::size_t i = 0; i < count; ++i) {
            auto const& entry = entries[i];
            if (entry.x == x && entry.y == y && entry.z == z && entry.face == face) {
                entries[i] = entries[--count];
                return true;
            }
        }
        return false;
    }
};
enum class FastPlacementPredictionDisposition {
    Pending, Matching, Rejected, Replaced, Expired
};
// A matching client prediction is not a server ACK. Keep observing it until
// the bounded 32-tick window expires; only still-air after three ticks counts
// as one rejection, and a different block is a user/world replacement.
inline constexpr FastPlacementPredictionDisposition fastPlacementPredictionDisposition(
    std::uint64_t elapsedTicks,bool matches,bool air) noexcept {
    if(elapsedTicks>=32) {
        if(matches)return FastPlacementPredictionDisposition::Expired;
        return air?FastPlacementPredictionDisposition::Rejected
            :FastPlacementPredictionDisposition::Replaced;
    }
    if(matches)return FastPlacementPredictionDisposition::Matching;
    if(elapsedTicks<3)return FastPlacementPredictionDisposition::Pending;
    return air?FastPlacementPredictionDisposition::Rejected
        :FastPlacementPredictionDisposition::Replaced;
}
using FastPlacementClock=std::chrono::steady_clock;
// The trial itself writes forcedClock. Comparing only with beforeClock would
// count that own write as native evidence, so require a distinct third value.
inline constexpr bool fastPlacementNativeClockMoved(
    FastPlacementClock::time_point beforeClock,
    FastPlacementClock::time_point forcedClock,
    FastPlacementClock::time_point afterClock) noexcept {
    return forcedClock!=beforeClock && afterClock!=forcedClock && afterClock!=beforeClock;
}
enum class FastPlacementClockRestore { PreserveNative, RestoreOriginal, SetNow };
inline constexpr FastPlacementClockRestore fastPlacementClockRestore(
    bool nativeClockMoved,bool nativeEffect) noexcept {
    if(nativeClockMoved)return FastPlacementClockRestore::PreserveNative;
    return nativeEffect?FastPlacementClockRestore::SetNow
        :FastPlacementClockRestore::RestoreOriginal;
}

// A native continuation is only evidence of an actual placement when the
// GameMode build clock advanced or the destination stopped being air. Writing
// buildingTickDelay (or a zeroed delay scale) without either signal is not
// proof that a block was placed and must not be counted as acceleration.
inline constexpr bool fastPlacementNativeEffect(
    bool buildClockMoved, bool destinationOccupied) noexcept {
    return buildClockMoved || destinationOccupied;
}
// 26.60's continuation path can update BuildContext (mHasLastBuiltPosition /
// mLastBuiltBlockPosition) without moving mLastBuildTime on the same call, and
// a drag-built line advances mNextBuildPos rather than the adjacent cell. Any
// of the three native signals is proof that the continuation did something;
// requiring only the clock was the round-3 false-negative.
inline constexpr bool fastPlacementNativeEffectDetailed(
    bool buildClockMoved, bool destinationOccupied, bool lastBuiltMoved) noexcept {
    return fastPlacementNativeEffect(buildClockMoved, destinationOccupied) || lastBuiltMoved;
}
// The hook receives the native buildDelayScale. Use the ratio between the
// trial delay and the vanilla delay instead of only mutating the field that
// 26.60's continuation gate does not re-read (observed in the round-3 log as
// nativeDelayOverwrites=0 / nativeBuildClockUpdates=0).
inline constexpr float fastPlacementTrialScale(
    float originalDelayMs, float trialDelayMs) noexcept {
    if (!(originalDelayMs > 0.0f) || !(trialDelayMs > 0.0f)) return 1.0f;
    float const ratio = trialDelayMs / originalDelayMs;
    return ratio >= 1.0f ? 1.0f : (ratio < 0.05f ? 0.05f : ratio);
}
// After this many consecutive no-effect attempts for a world, the bounded
// experiment stops instead of logging a fake "accelerated" path forever. OFF/ON
// of the persisted master toggle clears the latch and retries.
inline constexpr unsigned fastPlacementNoEffectStopLimit = 8;
struct FastPlacementAdmission {
    bool moduleEnabled{}, focused{}, nativeInput{}, held{}, creative{};
    bool fullCube{}, supportSolid{}, interactive{}, modifierHeld{}, competing{};
};
inline constexpr bool fastPlacementAdmitted(FastPlacementAdmission const& a) noexcept {
    return a.moduleEnabled && a.focused && a.nativeInput && a.held && a.creative
        && a.fullCube && a.supportSolid && !a.interactive
        && !a.modifierHeld && !a.competing;
}
// The persisted fastBlockPlacement toggle is the only user-facing switch.
// Multiplayer auto-arming is therefore master-driven: a joined world arms the
// existing per-target/per-tick BDS fence, and the user's OFF/ON simply resets
// that world's latch so a transient rejection can be retried. A rollback trip
// still falls back to vanilla timing immediately, but it is a bounded cooldown
// (not a permanent per-world lockout).
inline constexpr std::uint64_t fastPlacementAutoRearmCooldownTicks = 200;
inline constexpr bool fastPlacementAutoArmAllowed(
    bool masterEnabled,bool remote,bool trialEnabled,bool stopped,
    std::uint64_t stoppedAtTick,std::uint64_t tick,
    std::uint64_t armedWorld,std::uint64_t worldGeneration) noexcept {
    if(!masterEnabled||!remote||trialEnabled||!worldGeneration)return false;
    if(armedWorld==worldGeneration)return false;
    if(!stopped)return true;
    return stoppedAtTick!=0&&tick>stoppedAtTick
        &&tick-stoppedAtTick>=fastPlacementAutoRearmCooldownTicks;
}
// The historical confirmed Max=2 policy is a safety bound, not a claim that
// the native client/server accepts two real transactions in one tick.
struct FastPlacementBudget {
    std::uint64_t generation{},tick{};
    int used{};
    bool consume(std::uint64_t world,std::uint64_t nativeTick) noexcept {
        if(!nativeTick)return false;
        if(generation!=world||tick!=nativeTick){generation=world;tick=nativeTick;used=0;}
        if(used>=2)return false;
        ++used;return true;
    }
    void reset() noexcept {generation=tick=0;used=0;}
};
} // namespace praxis::companion
