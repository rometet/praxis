// Pure part of the item catalog; see CatalogModel.h for the ported provenance.
#include "game/CatalogModel.h"

#include <algorithm>
#include <array>
#include <unordered_set>

namespace bei::game {

namespace {

using namespace std::string_view_literals;

// Ids that are never shown, even if a server puts them into the creative inventory.
constexpr std::array kHiddenIds{
    "minecraft:air"sv,
    "minecraft:unknown"sv,
    "minecraft:info_update"sv,
    "minecraft:info_update2"sv,
    "minecraft:reserved6"sv,
    "minecraft:moving_block"sv,
    "minecraft:movingblock"sv,
    "minecraft:piston_arm_collision"sv,
    "minecraft:sticky_piston_arm_collision"sv,
    "minecraft:client_request_placeholder_block"sv,
};

// Vanilla registry entries that only exist as a block form (placed/technical states, fluids,
// crops, legacy pre-flattening ids). Only applied to registry items missing from the creative
// inventory; anything a server lists in its creative content is always shown.
constexpr std::array kBlockFormPaths{
    "fire"sv,
    "soul_fire"sv,
    "water"sv,
    "lava"sv,
    "portal"sv,
    "end_portal"sv,
    "end_gateway"sv,
    "bubble_column"sv,
    "frosted_ice"sv,
    "powder_snow"sv,
    "potatoes"sv,
    "carrots"sv,
    "cocoa"sv,
    "trip_wire"sv,
    "redstone_wire"sv,
    "sweet_berry_bush"sv,
    "bamboo_sapling"sv,
    "daylight_detector_inverted"sv,
    "standing_sign"sv,
    "wall_sign"sv,
    "standing_banner"sv,
    "wall_banner"sv,
    "light_block"sv, // legacy; the flattened light_block_<n> ids remain
    "melon_stem"sv,
    "pumpkin_stem"sv,
    "lit_furnace"sv,
    "lit_blast_furnace"sv,
    "lit_smoker"sv,
    "lit_redstone_lamp"sv,
    "lit_redstone_ore"sv,
    "lit_deepslate_redstone_ore"sv,
    "unlit_redstone_torch"sv,
    "powered_comparator"sv,
    "powered_repeater"sv,
    "unpowered_comparator"sv,
    "unpowered_repeater"sv,
};

constexpr std::array kBlockFormPrefixes{
    "item."sv, // item form of a block whose real item id is in the creative inventory
    "flowing_"sv,
    "deprecated_"sv,
    "petrified_oak_"sv,
};

constexpr std::array kBlockFormSuffixes{
    "_wall_sign"sv,
    "_standing_sign"sv,
    "_wall_fan"sv,
    "candle_cake"sv,
    "_crop"sv,
};

} // namespace

std::string lowerAscii(std::string_view text) {
    std::string out{text};
    for (auto& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}

std::string stripFormatting(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        // '§' is U+00A7, encoded as C2 A7; the following code point is the format code.
        if (static_cast<unsigned char>(text[i]) == 0xC2 && i + 1 < text.size()
            && static_cast<unsigned char>(text[i + 1]) == 0xA7) {
            i += 2; // now at the format code; skip its whole UTF-8 sequence
            while (i + 1 < text.size() && (static_cast<unsigned char>(text[i + 1]) & 0xC0) == 0x80) ++i;
            continue;
        }
        out.push_back(text[i]);
    }
    return out;
}

bool isHiddenId(std::string_view id) {
    return std::find(kHiddenIds.begin(), kHiddenIds.end(), id) != kHiddenIds.end();
}

bool isBlockFormId(std::string_view id) {
    auto             colon = id.find(':');
    std::string_view path  = colon == std::string_view::npos ? id : id.substr(colon + 1);
    if (std::find(kBlockFormPaths.begin(), kBlockFormPaths.end(), path) != kBlockFormPaths.end()) return true;
    for (auto p : kBlockFormPrefixes)
        if (path.starts_with(p)) return true;
    for (auto s : kBlockFormSuffixes)
        if (path.ends_with(s)) return true;
    // Double slabs come in many spellings (oak_double_slab, double_cut_copper_slab, waxed_double_cut_copper_slab).
    if (path.find("double_") != std::string_view::npos && path.find("slab") != std::string_view::npos) return true;
    return path.find("cave_vines") != std::string_view::npos;
}

CatalogAssembly assembleCatalog(std::vector<CatalogItemSpec> const& creative,
                                std::vector<CatalogItemSpec> const& registryExtras) {
    CatalogAssembly assembly;

    auto addEntry = [&](CatalogItemSpec const& spec, bool creativePass) {
        bei::core::ItemEntry e;
        e.key         = spec.key;
        e.displayName = spec.displayName;
        e.englishName = spec.englishName;
        e.tags        = spec.tags;
        e.groupName   = spec.groupName;
        e.order       = static_cast<int>(assembly.entries.size());
        assembly.firstById.try_emplace(e.key.id, assembly.entries.size());
        assembly.index.emplace(e.key, assembly.entries.size());
        assembly.entries.push_back(std::move(e));
        if (creativePass) ++assembly.creativeCount;
        else ++assembly.extraCount;
    };

    // 1. Creative inventory, in order.
    for (auto const& spec : creative) {
        if (spec.key.empty() || isHiddenId(spec.key.id)) continue;
        if (assembly.index.contains(spec.key)) {
            ++assembly.duplicates; // same id/aux with different NBT (enchanted books, fireworks, ...)
            continue;
        }
        addEntry(spec, true);
    }

    // 2. Registry items missing from the creative inventory, sorted by id for a stable order.
    std::vector<CatalogItemSpec const*> extras;
    extras.reserve(registryExtras.size());
    for (auto const& spec : registryExtras) {
        if (spec.key.empty() || isHiddenId(spec.key.id) || assembly.firstById.contains(spec.key.id)) continue;
        if (isBlockFormId(spec.key.id)) {
            ++assembly.hidden;
            continue;
        }
        extras.push_back(&spec);
    }
    std::sort(extras.begin(), extras.end(), [](auto const* a, auto const* b) { return a->key.id < b->key.id; });

    // Legacy aliases (e.g. "minecraft:log" = "Oak Log") show up under a name that is already listed.
    std::unordered_set<std::string> knownNames;
    knownNames.reserve(assembly.entries.size() + extras.size());
    for (auto const& entry : assembly.entries) knownNames.insert(lowerAscii(entry.displayName));

    for (auto const* spec : extras) {
        if (spec->displayName.empty()) {
            ++assembly.untranslated; // technical items (education-only, placeholders, ...)
            continue;
        }
        // Light blocks share one name but are distinct variants (light level 0..15).
        bool distinctVariant = std::string_view{spec->key.id}.find(":light_block_") != std::string_view::npos;
        auto name            = lowerAscii(spec->displayName);
        if (knownNames.contains(name) && !distinctVariant) {
            ++assembly.sameName;
            continue;
        }
        knownNames.insert(std::move(name));
        addEntry(*spec, false);
    }

    return assembly;
}

bei::core::ItemEntry const* catalogFind(CatalogAssembly const& assembly, bei::core::ItemKey const& key) {
    auto it = assembly.index.find(key);
    return it == assembly.index.end() ? nullptr : &assembly.entries[it->second];
}

bei::core::ItemEntry const* catalogFindByNameId(CatalogAssembly const& assembly, std::string_view id) {
    auto it = assembly.firstById.find(std::string{id});
    return it == assembly.firstById.end() ? nullptr : &assembly.entries[it->second];
}

} // namespace bei::game
