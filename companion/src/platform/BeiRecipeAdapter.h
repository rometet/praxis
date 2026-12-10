#pragma once
// BEI recipe adapter (BEI-02/BEI-03): walks the game's recipe store on the client
// thread and snapshots it into pure bei::core::RecipeView rows for the RecipeIndex.
//
// Ported from MiracleForest/BarelyEnoughItems @ 410ecfdeb794dd1b7d7844c0e3ea256091b069c8
// src/game/recipes/* (LGPL-3.0-or-later); adapted to the Praxis platform layer like
// platform/BeiItemCatalog. No game object is kept between snapshots: every collected
// RecipeView owns only plain strings and bei::core keys.
//
// Threading: snapshot() must run on the client (render/tick) thread, like the item
// catalog adapter. view() is safe off-thread; it returns the last completed snapshot
// together with its generation, never a partially built one.

#include "core/model/RecipeView.h"

#include <atomic>
#include <shared_mutex>
#include <string>
#include <vector>

namespace praxis::companion::bei {

class RecipeStore {
public:
    static RecipeStore& get();

    /// Rebuild the snapshot from the given level's recipe store. Client thread only.
    /// Returns the new generation, or 0 when there is no level (snapshot cleared).
    std::uint64_t snapshot(void const* level);

    /// Last completed snapshot; empty when no snapshot has been taken yet.
    [[nodiscard]] std::vector<::bei::core::RecipeView> const& views() const noexcept { return mViews; }
    /// Incremented on every completed snapshot(); consumers cache derived data by it.
    [[nodiscard]] std::uint64_t generation() const noexcept { return mGeneration.load(std::memory_order_acquire); }

    /// One-line diagnostics for the recipe page ("recipes 123, generation 4"); client thread.
    [[nodiscard]] std::string status() const;

    /// Install join/exit listeners so a snapshot is scheduled on the client thread whenever
    /// a level's recipe store can be read. Mirrors the item catalog's driver; the recipe
    /// store never changes mid-session, so no packet hooks are needed. Called once from
    /// the mod enable path.
    void install();
    /// Idempotent: when install() never ran (or already uninstalled), only drop the
    /// snapshot; never remove a listener that is not installed.
    void uninstall();
    /// Schedule a snapshot on the client thread. Coalesced; safe to call from any hook.
    void requestSnapshot();

    void clear();

private:
    mutable std::shared_mutex mMutex;
    std::vector<::bei::core::RecipeView> mViews;
    std::atomic<std::uint64_t>           mGeneration{0};
    std::atomic<bool>                    mSnapshotQueued{false};
};

} // namespace praxis::companion::bei
