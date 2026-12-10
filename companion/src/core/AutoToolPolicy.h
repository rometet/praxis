#pragma once
#include <array>
#include <cmath>
#include <cstdint>
namespace praxis::companion {
struct AutoToolOptions {
    bool switchBack = true;
    bool requireImprovement = true;
    bool skipLowDurability = true;
    int cooldownMs = 250;
    bool operator==(AutoToolOptions const&) const = default;
};
inline bool validAutoToolOptions(AutoToolOptions const& o) noexcept {
    return o.cooldownMs >= 0 && o.cooldownMs <= 2000;
}
struct MiningCandidate {
    float speed{};
    int remaining{};
    int maximum{};
    bool protectedItem{};
    // True only when the item is the correct tool for this block
    // (Item::canDestroySpecial). Every non-empty stack reports a positive
    // hand-equivalent destroy speed, so speed alone cannot distinguish a
    // pickaxe from dirt or a torch.
    bool suitable{};
    bool empty{true};
};
inline int chooseMiningTool(std::array<MiningCandidate, 9> const& slots, int current,
                            AutoToolOptions const& o) noexcept {
    if (current < 0 || current >= 9 || !validAutoToolOptions(o)) return -1;
    auto speed = [](MiningCandidate const& c) {
        return std::isfinite(c.speed) && c.speed > 0 ? c.speed : 0.0f;
    };
    auto eligible = [&](MiningCandidate const& c) {
        return !c.empty && c.suitable && std::isfinite(c.speed) && c.speed > 0
            && !(o.skipLowDurability && c.protectedItem);
    };
    int best = -1;
    for (int slot = 0; slot < 9; ++slot) {
        auto const& c = slots[slot];
        if (!eligible(c)) continue;
        if (best < 0) { best = slot; continue; }
        auto const& b = slots[best];
        float const cs = speed(c), bs = speed(b);
        if (cs > bs + 1e-4f) best = slot;
        else if (std::abs(cs - bs) <= 1e-4f) {
            if (c.remaining > b.remaining) best = slot;
            else if (c.remaining == b.remaining && slot == current) best = slot;
            else if (c.remaining == b.remaining && best != current && slot < best) best = slot;
        }
    }
    if (best < 0 || best == current) return best;
    if (o.requireImprovement && eligible(slots[current])
        && speed(slots[best]) <= speed(slots[current]) + 1e-4f) return current;
    return best;
}
// One decision per distinct target; repeated ticks never select a slot again.
//
// Round-8 fix: the cooldown is NOT part of the target identity. Previously a
// target change inside the cooldown window returned false and the state had
// already forgotten that it saw the target, so the very next tick with the same
// block returned false again (hasTarget && target == next) and the switch never
// happened at all. The user-visible symptom was "AutoTool does not switch" or
// "switches a second late". The cooldown now only gates the *edge*, and every
// tick while the edge is gated may retry once the window elapses.
struct MiningTargetKey {
    int x{}, y{}, z{}, dimension{};
    std::uint64_t generation{};
    bool operator==(MiningTargetKey const&) const = default;
};
struct MiningSwitchState {
    MiningTargetKey target{};
    bool hasTarget{};
    // True while this target needs another decision (cooldown or failed
    // selection). Cleared on admission and on release.
    bool pending{};
    int selectedSlot{-1};
    int previousSlot{-1};
    std::uint64_t generation{};
    // Written only after selectSlot succeeds; merely observing a target does
    // not consume the cooldown.
    std::uint64_t lastSwitchMs{};
    // Returns true when the caller must evaluate (and possibly perform) a
    // switch for `next`: a new target, or a pending target whose cooldown has
    // finally elapsed.
    bool observe(MiningTargetKey const& next, std::uint64_t now, std::uint32_t cooldownMs) noexcept {
        if (!hasTarget || !(target == next)) {
            target = next;
            hasTarget = true;
            pending = true;
            // The caller must resolve any outstanding switch-back before
            // observing a new target; never erase its ownership receipt here.
            // A very recent switch still throttles the new target, but it stays
            // pending so the next tick past the window performs it.
            if (lastSwitchMs && now >= lastSwitchMs && cooldownMs && now - lastSwitchMs < cooldownMs)
                return false;
            pending = false;
            return true;
        }
        if (!pending) return false;
        if (lastSwitchMs && now >= lastSwitchMs && cooldownMs && now - lastSwitchMs < cooldownMs)
            return false;
        pending = false;
        return true;
    }
    // The switch could not be applied this tick (slot locked, another mod
    // changed the selection, the inventory was busy). Keep the target pending
    // so the next tick retries instead of waiting for a new mouse hit.
    void retry() noexcept { pending = true; }
    void release() noexcept {
        hasTarget = false;
        pending = false;
        target = {};
        // Keep the restore receipt until a verified switch-back or manual override.
    }
    void clear() noexcept { *this = {}; }
};
// A decision is applied only when it is a real slot change. -1 means "no
// suitable tool / keep the current selection" and must never become selectSlot(0)
// or an ownership/cooldown receipt.
inline bool miningShouldSelect(int chosen, int current) noexcept {
    return chosen >= 0 && chosen < 9 && current >= 0 && current < 9 && chosen != current;
}
// Selection application contract. selectSlot() is advisory: another callback or
// the player can move the hotbar in the same frame, so the caller must verify
// mSelected afterwards. This mirrors the verified WeaponSwitch path.
inline bool miningSelectionApplied(int requested, int observed) noexcept {
    return requested >= 0 && requested < 9 && observed == requested;
}
// The switch-back target is only restored while the automated selection is
// still the one this feature owns. A manual hotbar change must win.
inline bool miningSwitchBackAllowed(int currentSelected, int selectedSlot, int previousSlot,
                                    std::uint64_t stateGeneration,
                                    std::uint64_t worldGeneration) noexcept {
    return selectedSlot >= 0 && previousSlot >= 0 && previousSlot < 9
        && stateGeneration != 0 && stateGeneration == worldGeneration
        && currentSelected == selectedSlot;
}
} // namespace praxis::companion
