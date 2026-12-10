#pragma once
#include <cmath>
#include <cstdint>

namespace praxis::companion {
// Adapted from LHolo src/place/ExternalRotationDeliveryPolicy.h (GPL-3.0,
// LHolo e226d71). Only existing native, increasing input ticks may prime
// an orientation change. No synthetic movement tick or retry after send.
struct StandaloneRotationWarmup {
    std::uint64_t lastTick{};
    unsigned primes{};
    bool observed{};
    bool fresh(std::uint64_t tick) const noexcept {return !observed||tick>lastTick;}
    // One forwarded rotation-only native packet is the minimum that lets the
    // server observe the requested look before the interaction packet. The
    // old two-prime requirement added a second tick of visible latency; it
    // was never required by the native delivery contract.
    bool ready(std::uint64_t tick) const noexcept {return primes>=1&&fresh(tick);}
    void forwardedPrime(std::uint64_t tick) noexcept {
        if(!fresh(tick))return;
        observed=true;lastTick=tick;if(primes<2)++primes;
    }
    void reset() noexcept {*this={};}
};
struct StandaloneMoveVector {float x{},y{};};
inline StandaloneMoveVector preserveStandaloneWorldMove(float x,float y,float originalYaw,float transmittedYaw) noexcept {
    auto angle=(originalYaw-transmittedYaw)*0.01745329251994329577f;
    auto c=std::cos(angle),s=std::sin(angle);
    return {c*x-s*y,s*x+c*y};
}
}
