#pragma once

#include "ll/api/mod/ModManagerRegistry.h"

namespace praxis::compat {
// Resolve on every use so a reload never leaves a cached module behind.
inline auto schematicMod() {
    auto& registry = ll::mod::ModManagerRegistry::getInstance();
    auto mod = registry.getMod("Altematica");
    if (mod) return mod;
    return registry.getMod("LHolo");
}
} // namespace praxis::compat
