#pragma once
// Bedrock Edition slime chunk predicate, seed independent.
//
// Bedrock decides slime chunks from the chunk coordinates only; every world
// uses the same map. The reverse-engineered MCPE algorithm (protolambda /
// jocopa3, ported by the slime-finder-pe project) is:
//
//   seed = (uint32)chunkX * 0x1f1f1f1f ^ (uint32)chunkZ
//   MT19937 init_genrand(seed); first genrand_int32() % 10 == 0
//
// This file is pure integer code so the production renderer and the offline
// tests share exactly one implementation. Golden fixtures are taken from the
// published slime-finder-pe test suite: chunk (-1, 0) and (109, 3) are slime
// chunks, (0, 0) and (110, 3) are not.
#include <cstdint>

namespace praxis::companion {

// Small, exactly specified MT19937 subset: init_genrand + genrand_int32.
// std::mt19937 is not used because its first output must match the original
// C reference implementation bit for bit regardless of standard library.
class SlimeMt19937 {
public:
    explicit constexpr SlimeMt19937(std::uint32_t seed) noexcept : index_(kN) {
        state_[0] = seed;
        for (std::uint32_t i = 1; i < kN; ++i) {
            state_[i] = 1812433253u * (state_[i - 1] ^ (state_[i - 1] >> 30)) + i;
        }
    }

    std::uint32_t nextU32() noexcept {
        if (index_ >= kN) twist();
        std::uint32_t y = state_[index_++];
        y ^= y >> 11;
        y ^= (y << 7) & 0x9d2c5680u;
        y ^= (y << 15) & 0xefc60000u;
        y ^= y >> 18;
        return y;
    }

private:
    static constexpr std::uint32_t kN = 624;
    static constexpr std::uint32_t kM = 397;
    static constexpr std::uint32_t kMatrix = 0x9908b0dfu;

    void twist() noexcept {
        for (std::uint32_t i = 0; i < kN; ++i) {
            std::uint32_t y = (state_[i] & 0x80000000u)
                | (state_[(i + 1) % kN] & 0x7fffffffu);
            state_[i] = state_[(i + kM) % kN] ^ (y >> 1) ^ ((y & 1u) ? kMatrix : 0u);
        }
        index_ = 0;
    }

    std::uint32_t state_[kN]{};
    std::uint32_t index_{};
};

inline constexpr std::uint32_t bedrockSlimeChunkSeed(
    std::int32_t chunkX, std::int32_t chunkZ) noexcept {
    auto const x = static_cast<std::uint32_t>(chunkX);
    auto const z = static_cast<std::uint32_t>(chunkZ);
    return static_cast<std::uint32_t>(x * 0x1f1f1f1fu) ^ z;
}

inline bool isBedrockSlimeChunk(std::int32_t chunkX, std::int32_t chunkZ) noexcept {
    SlimeMt19937 random(bedrockSlimeChunkSeed(chunkX, chunkZ));
    return random.nextU32() % 10u == 0u;
}

} // namespace praxis::companion
