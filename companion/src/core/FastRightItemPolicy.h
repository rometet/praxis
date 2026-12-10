#pragma once
#include <string_view>

namespace praxis::companion {
// FastRightClick item-use eligibility. Round 3 removed the hardcoded
// experience-bottle exclusion: it was written after a 1.26.51 experiment in
// which sixteen useItem() calls in a single tick appeared to do nothing. The
// native channel carries only one item-use transaction per client tick, so a
// burst could overwrite the transmitted transaction without additional throws.
// The safe fix is not to suppress the item but to respect that channel:
// ordinary air use is limited to one call per tick (see fastRightAirUseBurst)
// while server/item cooldowns remain authoritative. Every item therefore
// remains eligible here; long-use actions (food, bows, charge items) are still
// excluded by the shared FastClickGate.
inline constexpr bool fastRightExtraUseSupported(std::string_view) noexcept {
    return true;
}
// One native item-use/block-action transaction per client input packet. Even
// block-targeted use cannot carry a burst: multiple GameMode calls in one tick
// overwrite the single PlayerAuthInput transaction, and GameMode::useItemOn
// only predicts locally. FastRightClick therefore performs one supported
// native action per sendInput, which is already up to 20 per second; the
// configured burst cannot exceed the wire channel.
inline constexpr unsigned fastRightAirUseBurst(bool /*blockHit*/, unsigned configured) noexcept {
    return configured == 0 ? 0u : 1u;
}
} // namespace praxis::companion
