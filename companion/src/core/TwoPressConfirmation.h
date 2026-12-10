#pragma once
// Shared two-press admission used by action features that need an explicit
// second press before they may execute. It owns no game state.
#include <cstdint>

namespace praxis::companion {
struct ConfirmationState {
    bool armed{};
    std::uint64_t armedAt{};
    bool press(std::uint64_t now, std::uint32_t windowMs = 5000) noexcept {
        if (armed && now >= armedAt && now - armedAt <= windowMs) { armed = false; return true; }
        armed = true;
        armedAt = now;
        return false;
    }
    void clear() noexcept { *this = {}; }
};
} // namespace praxis::companion
