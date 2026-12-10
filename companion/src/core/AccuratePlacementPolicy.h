#pragma once
#include "core/FlexiblePlacementPolicy.h"
#include "core/HotkeyPolicy.h"
#include <cmath>
#include <string_view>

namespace praxis::companion {
struct AccuratePlacementOptions {
    // Independent of R/G/H flexible modes; no saved block-state mutation.
    int intoKey = 'I';
    int reverseKey = 'O';
    unsigned intoModifiers = anyModifiers;
    unsigned reverseModifiers = anyModifiers;
    bool operator==(AccuratePlacementOptions const&) const noexcept = default;
};
enum class AccurateBlockKind : unsigned char {
    Unsupported, Piston, Observer, Facing6, HorizontalFacing
};
// Which delivery path may run. Accurate placement prefers Praxis's own
// standalone native input because it puts the verified pitch/yaw and the item
// use transaction into the same PlayerAuthInput packet. LHolo's rotation
// rewrite is still used for the flexible R/G/H modes it was verified for.
enum class AccurateDeliveryRoute : unsigned char { Standalone, Lholo, Blocked };
inline AccurateDeliveryRoute accurateDeliveryRoute(
    bool accurate, bool lholoPresent, bool lholoIdle, bool lholoOwned,
    bool lholoAbiUnavailable) noexcept {
    if (lholoOwned) return AccurateDeliveryRoute::Blocked;
    if (accurate) return AccurateDeliveryRoute::Standalone;
    if (!lholoPresent) return AccurateDeliveryRoute::Standalone;
    if (lholoAbiUnavailable) return AccurateDeliveryRoute::Blocked;
    return lholoIdle ? AccurateDeliveryRoute::Lholo : AccurateDeliveryRoute::Blocked;
}
inline constexpr bool accurateEndsWith(std::string_view s, std::string_view suffix) noexcept {
    return s.size() >= suffix.size() && s.substr(s.size()-suffix.size()) == suffix;
}
inline constexpr AccurateBlockKind accurateBlockKind(std::string_view name) noexcept {
    if (accurateEndsWith(name,"sticky_piston") || accurateEndsWith(name,":piston"))
        return AccurateBlockKind::Piston;
    if (accurateEndsWith(name,":observer")) return AccurateBlockKind::Observer;
    if (accurateEndsWith(name,":dropper") || accurateEndsWith(name,":dispenser"))
        return AccurateBlockKind::Facing6;
    if (accurateEndsWith(name,":furnace") || accurateEndsWith(name,":blast_furnace")
        || accurateEndsWith(name,":smoker") || accurateEndsWith(name,":chest")
        || accurateEndsWith(name,":trapped_chest") || accurateEndsWith(name,":ender_chest")
        || accurateEndsWith(name,":barrel")) return AccurateBlockKind::HorizontalFacing;
    return AccurateBlockKind::Unsupported;
}
struct AccurateRotation {
    bool valid{};
    float yaw{}, pitch{};
    FlexibleFace targetFace{FlexibleFace::North};
};
// Into: The piston/dispenser output should point into the clicked side.
// Tweakeroo treats the observer specially: its sensing face points away
// from the clicked block so its redstone output points into it.
// The Bedrock native placement request requires player view angles, not
// an invented Carpet Java hit-coordinate protocol. For piston-like blocks
// the player LOOK is the desired block facing: looking down at a floor
// makes a piston point down into that floor. The previous implementation
// sent the opposite look and then relied on an 18-candidate predictor to
// repair it; that repair failed for several block families and dropped the
// click. Reverse alone points the block out of the clicked face, toward
// the player.
inline AccurateRotation accurateRotation(
    AccurateBlockKind kind, FlexibleFace clickedFace,
    float playerYaw, float playerPitch, bool into, bool reverse) noexcept {
    AccurateRotation out{};
    if (kind == AccurateBlockKind::Unsupported || !validFlexibleFace(clickedFace)
        || (!into && !reverse) || !std::isfinite(playerYaw) || !std::isfinite(playerPitch)
        || std::fabs(playerPitch)>90.0f) return out;
    FlexibleFace target{};
    if (into) {
        // For horizontal-only devices vertical Into does not make sense.
        if (kind==AccurateBlockKind::HorizontalFacing && !isFlexibleHorizontal(clickedFace))
            return out;
        target = kind == AccurateBlockKind::Observer
            ? clickedFace : oppositeFlexibleFace(clickedFace);
        if (reverse) target=oppositeFlexibleFace(target);
    } else {
        target = clickedFace;
    }
    // targetFace is the actual desired block-facing state. The view direction
    // must equal it: the server derives the placed piston/observer facing from
    // the rotation carried by the same native input.
    out.targetFace=target;
    out.pitch=target==FlexibleFace::Up ? -89.5f
        : target==FlexibleFace::Down ? 89.5f : 0.0f;
    if (isFlexibleHorizontal(target)) {
        auto const horizontal = target==FlexibleFace::North ? FlexibleHorizontal::North
            : target==FlexibleFace::South ? FlexibleHorizontal::South
            : target==FlexibleFace::East ? FlexibleHorizontal::East
            : FlexibleHorizontal::West;
        out.yaw = desiredFlexibleYaw(horizontal);
    } else {
        out.yaw = playerYaw; // preserve yaw for vertical actions
    }
    out.valid=std::isfinite(out.yaw)&&std::isfinite(out.pitch);
    return out;
}
inline constexpr bool accurateActionKeyConflict(
    HotkeyChord one, HotkeyChord two) noexcept {
    return hotkeyConflict(one,two);
}
} // namespace praxis::companion
