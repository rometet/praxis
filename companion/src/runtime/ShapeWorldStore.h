#pragma once
// Production sidecar persistence for the bounded world/dimension shape registry.
// The file lives next to the active profile and contains only MiniHUD shape
// options: no player identity, no coordinates beyond the user's own shape
// anchors, no server data.
#include "core/ShapeWorldScope.h"
#include <filesystem>

namespace praxis::companion {
bool loadShapeWorldStore(std::filesystem::path const& path, ShapeWorldRegistry& registry) noexcept;
bool saveShapeWorldStore(std::filesystem::path const& path, ShapeWorldRegistry const& registry) noexcept;
} // namespace praxis::companion
