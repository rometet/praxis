#pragma once
// Internal, owned crosshair snapshot consumed by the native Jade-style panel.
// This header intentionally includes the SDK ItemStack type; it is only used by
// the client-tick probe and the native UI renderer, never by pure policy tests.
#include "mc/world/item/ItemStack.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace praxis::companion {
struct BlockInfoHudSnapshot {
    std::uint64_t generation{};
    unsigned long long observedMs{};
    std::string line;                 // legacy compact line (96-char cap)
    std::string title;                // localized block/entity name
    std::vector<std::string> details; // properties, health, distance
    // Jade-style attribution: "Minecraft" for vanilla, the add-on namespace
    // otherwise. Empty when no source is known; never a guessed mod name.
    std::string provider;
    // Registry identifier when known (for example minecraft:stone).
    std::string identifier;
    ItemStack icon;                   // owned copy of the block/item icon
    bool hasIcon{};
    bool entity{};
};
std::shared_ptr<BlockInfoHudSnapshot const> blockInfoSnapshotForHud();
} // namespace praxis::companion
