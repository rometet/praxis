#pragma once
#include "core/model/RecipeView.h"

namespace praxis::companion::bei_station {

// BEI-07 runtime: drives a validated pure StationRun through the open native
// ContainerScreenController's ContainerManagerController.
//
// requestPlacement only records the recipe (fail-closed: never returns native
// effects by itself). frame() runs on the render thread: it re-derives the
// plan from a live observation every time it drives, without caches, so a
// stale plan can never outlive the stacks it was built from.
//
//  - requestPlacement returns false when a run or an armed plan already exists;
//  - frame() forgets the request after a bounded idle time (kPendingTtl);
//  - statusLine() returns short English state text for the GUI, static storage.
//
// This translation unit is production-only; the pure planner lives in
// core/bei and is exercised by PraxisCompanionBeiCoreTests.
bool requestPlacement(::bei::core::RecipeView const& recipe, int sets);

// Render-thread driver, called once per AfterUIRenderEvent while a container
// screen is open. Performs native calls only when everything re-validated.
void frame();

// One-line English status (static storage, never null).
char const* statusLine() noexcept;

// Abort without native calls; keeps the last status line for the GUI.
void abort() noexcept;

} // namespace praxis::companion::bei_station
