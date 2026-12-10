// Pure catalog assembly and classification policy for the item catalog.
//
// Ported from MiracleForest/BarelyEnoughItems @ 410ecfdeb794dd1b7d7844c0e3ea256091b069c8,
// src/game/items/ItemCatalog.{h,cpp} (LGPL-3.0-or-later); license bundle in
// licenses/BarelyEnoughItems/. Game-free by design: the native adapter
// (platform/BeiItemCatalog.cpp) resolves translations and snapshots the client's
// creative registry / item registry into CatalogItemSpec values, then calls
// assembleCatalog(). Everything here can run on the host test harness.
#pragma once

#include "core/model/ItemEntry.h"
#include "core/model/ItemKey.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bei::game {

/// One candidate item, resolved on the game thread by native adapter code.
/// displayName/englishName must already have formatting codes stripped and translations
/// resolved. An empty displayName marks the item as untranslated; the assembler drops it.
struct CatalogItemSpec {
    core::ItemKey            key;
    std::string              displayName; ///< Localized name (current language).
    std::string              englishName; ///< en_US name, falls back to displayName.
    std::vector<std::string> tags;        ///< Item tags without leading '#'.
    std::string              groupName;   ///< Localized creative group, may be empty.
};

/// Result of assembling the item list: entries plus the lookup structures and the
/// skip counters of the upstream rebuild log line.
struct CatalogAssembly {
    std::vector<bei::core::ItemEntry>                                     entries;
    std::unordered_map<bei::core::ItemKey, std::size_t, bei::core::ItemKeyHash> index;
    std::unordered_map<std::string, std::size_t>                          firstById;
    std::size_t creativeCount = 0; ///< Creative inventory entries kept.
    std::size_t extraCount    = 0; ///< Registry-only entries kept.
    std::size_t duplicates    = 0; ///< Same id/aux, different NBT (enchanted books, ...).
    std::size_t hidden        = 0; ///< Hidden ids, command-hidden or block-form ids.
    std::size_t untranslated  = 0; ///< Registry extras without any translation.
    std::size_t sameName      = 0; ///< Registry extras whose name is already listed.
};

/// Lowercases ASCII; leaves other bytes untouched (upstream lowerAscii).
[[nodiscard]] std::string lowerAscii(std::string_view text);

/// Removes Minecraft formatting codes ("§x"); the format code's whole UTF-8
/// sequence is skipped so multibyte characters after a lone § byte survive.
[[nodiscard]] std::string stripFormatting(std::string_view text);

/// Ids that are never shown, even if a server lists them in the creative inventory.
[[nodiscard]] bool isHiddenId(std::string_view id);

/// Vanilla registry entries that only exist as a block form (technical states, fluids,
/// crops, legacy ids). Only meaningful for registry items missing from the creative
/// inventory; anything the creative content lists is always shown.
[[nodiscard]] bool isBlockFormId(std::string_view id);

/// Builds entries/index/firstById from the creative list (kept in order) and the
/// registry-only extras (sorted by id internally for a stable order). Registry extras
/// are deduplicated against both their id and the lowercased display name of every
/// already-listed entry (legacy aliases), except distinct variants like light_block_<n>.
CatalogAssembly assembleCatalog(std::vector<CatalogItemSpec> const& creative,
                                std::vector<CatalogItemSpec> const& registryExtras);

[[nodiscard]] bei::core::ItemEntry const* catalogFind(CatalogAssembly const& assembly,
                                                     bei::core::ItemKey const& key);
[[nodiscard]] bei::core::ItemEntry const* catalogFindByNameId(CatalogAssembly const& assembly,
                                                             std::string_view id);

} // namespace bei::game
