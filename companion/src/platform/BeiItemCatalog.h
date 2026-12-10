#pragma once
// Item catalog adapter: snapshots the client's creative inventory and the item registry
// into the pure BEI core model (entries, localized names, tags, groups).
//
// Ported from MiracleForest/BarelyEnoughItems @ 410ecfdeb794dd1b7d7844c0e3ea256091b069c8
// src/game/items/ItemCatalog.{h,cpp} (LGPL-3.0-or-later); license bundle in
// licenses/BarelyEnoughItems/. Classification and assembly live in
// core/bei/game/CatalogModel.* (host-tested by BeiCoreTests); this header only declares
// the adapter's surface, and its .cpp is the only place that touches game objects.
//
// Threading: rebuild()/clear()/displayStack()/displayName() run on the client
// (render/tick) thread, like the upstream catalog. status() is safe off-thread.
// Lifetime: rebuilt on level join and when creative content or the language changes;
// cleared on level exit. No ItemStack may outlive a rebuild()/clear().
#include "core/model/ItemEntry.h"
#include "core/model/ItemKey.h"
#include "game/CatalogModel.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class ItemStack;
class ItemStackBase;

namespace praxis::companion::bei {

class ItemCatalog {
public:
    static ItemCatalog& get();

    ItemCatalog(ItemCatalog const&)            = delete;
    ItemCatalog& operator=(ItemCatalog const&) = delete;
    ~ItemCatalog(); ///< Drops cached ItemStacks; never runs game destructors at static teardown.

    /// Install level join/exit listeners plus the creative-content and language-change
    /// hooks, so rebuild() is scheduled on the client thread automatically.
    /// Called once from the mod enable path.
    void install();
    void uninstall();

    /// Rebuild from the current client level. No-op (and clears) when not in a level.
    /// Must be called on the client thread.
    void rebuild();
    void clear();

    /// Schedule a rebuild on the client thread. Coalesced; safe to call from any hook.
    void requestRebuild();

    [[nodiscard]] std::vector<::bei::core::ItemEntry> const& entries() const noexcept { return mAssembly.entries; }
    /// Incremented by every rebuild()/clear(); consumers cache derived data by generation.
    [[nodiscard]] std::uint64_t generation() const noexcept { return mGeneration; }
    [[nodiscard]] ::bei::core::ItemEntry const* find(::bei::core::ItemKey const& key) const;
    /// First (lowest-order) entry with this item id and any aux; nullptr if the id is not listed.
    [[nodiscard]] ::bei::core::ItemEntry const* findByNameId(std::string_view id) const;
    /// Game language code the names were built for (e.g. "en_US"); empty when not built.
    [[nodiscard]] std::string const& languageCode() const noexcept { return mLanguage; }

    /// One-line diagnostics for the settings/status surface; client thread only.
    [[nodiscard]] std::string status() const;

    /// Cached display stack for a key (count 1). Wildcard keys resolve to the first listed
    /// variant (aux 0 if the id is not listed). Creative entries keep their creative NBT/block
    /// state. Returns nullptr for unknown items. Valid until the next rebuild()/clear().
    [[nodiscard]] ItemStack const* displayStack(::bei::core::ItemKey const& key);
    /// Localized display name for any key (falls back to the id).
    [[nodiscard]] std::string displayName(::bei::core::ItemKey const& key);

    /// Build a fresh stack (caller-owned). nullptr for unknown items. Wildcard keys and aux
    /// values the item does not accept fall back to aux 0; count is clamped to 1..255.
    [[nodiscard]] static std::unique_ptr<ItemStack> makeStack(::bei::core::ItemKey const& key, int count = 1);
    /// Key for a game stack (empty key for null stacks).
    [[nodiscard]] static ::bei::core::ItemKey keyOf(ItemStackBase const& stack);

private:
    ItemCatalog() = default;

    ::bei::game::CatalogAssembly mAssembly;
    std::unordered_map<::bei::core::ItemKey, std::unique_ptr<ItemStack>, ::bei::core::ItemKeyHash> mStacks;
    std::string                 mLanguage;
    std::uint64_t               mGeneration    = 0;
    std::atomic<bool>           mRebuildQueued{false};
};

} // namespace praxis::companion::bei
