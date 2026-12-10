#pragma once
#include "core/FeatureSlots.h"

namespace praxis::companion {
// Round-5 user amendment (Review5-Praxis.md): the unfinished/unwanted feature
// work is frozen, not deleted. These modules keep their persisted settings and
// key assignments, but they are hidden from the normal feature cards/search and
// their runtime stays OFF until the user explicitly enables the experimental
// section. This is a UI/routing/activation gate only; no gameplay code changes.
inline constexpr bool isQuarantinedFeature(Feature feature) noexcept {
    switch (feature) {
    case Feature::AngleSnap:
    case Feature::AccurateBlockPlacement:
    case Feature::FastRightClick:
    case Feature::FastLeftClick:
        return true;
    default:
        return false;
    }
}
// FastBlockPlacement is a standalone card without a persisted Feature slot, so
// it is named separately instead of fabricating a slot for it.
inline constexpr bool isQuarantinedStandaloneFeature(char const* stableName) noexcept {
    if (!stableName) return false;
    // Avoid <string_view> here: this header is compiled by the pure policy
    // tests as well as the native client, and a literal comparison keeps the
    // contract obvious at the call sites in GuiBridge.cpp and Runtime.cpp.
    char const* name = stableName;
    char const* expected = "FastBlockPlacement";
    while (*name && *expected && *name == *expected) {
        ++name;
        ++expected;
    }
    return *name == '\0' && *expected == '\0';
}
// The saved ON/OFF value is a request. Runtime publication uses this helper so
// an upgrade with a previously saved ON cannot execute before the opt-in.
inline constexpr bool experimentalRequestEffective(bool optIn, bool requested) noexcept {
    return optIn && requested;
}
} // namespace praxis::companion
