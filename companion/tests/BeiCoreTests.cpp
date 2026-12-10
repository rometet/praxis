// Host tests for the BEI core-layer port (LGPLv3, ported from
// MiracleForest/BarelyEnoughItems @ 410ecfdeb794dd1b7d7844c0e3ea256091b069c8
// under external/bei/source, license bundle in ../../licenses/BarelyEnoughItems/).
// Pure C++ logic only: no LeviLamina, no game process, no network.
#include "core/search/SearchEngine.h"
#include "core/recipe/RecipeIndex.h"
#include "core/model/ItemKey.h"
#include "actions/TransferPlanner.h"
#include "actions/StationPlacement.h"
#include "actions/StationPlacementSteps.h"
#include "game/CatalogModel.h"
#include "game/RecipeScreen.h"

#include <algorithm>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace bei::core;
using namespace bei::actions;

namespace {

std::vector<ItemEntry> sampleItems() {
    std::vector<ItemEntry> items;
    {
        ItemEntry e;
        e.key.id = "minecraft:oak_planks";
        e.displayName = "オークの板";
        e.englishName = "Oak Planks";
        e.tags = {"minecraft:planks"};
        items.push_back(std::move(e));
    }
    {
        ItemEntry e;
        e.key.id = "minecraft:birch_planks";
        e.displayName = "シラカバの板";
        e.englishName = "Birch Planks";
        e.tags = {"minecraft:planks"};
        items.push_back(std::move(e));
    }
    {
        ItemEntry e;
        e.key.id = "minecraft:stick";
        e.displayName = "棒";
        e.englishName = "Stick";
        items.push_back(std::move(e));
    }
    {
        ItemEntry e;
        e.key.id = "minecraft:crafting_table";
        e.displayName = "作業台";
        e.englishName = "Crafting Table";
        items.push_back(std::move(e));
    }
    return items;
}

// TransferPlanner helpers, mirroring upstream tests/actions/TransferPlannerTest.cpp.
IngredientView any(char const* id) { return {{ItemKey{id, ItemKey::ANY_AUX}}, 1}; }
IngredientView exact(char const* id, std::int16_t aux = 0) { return {{ItemKey{id, aux}}, 1}; }

RecipeView shaped(int w, int h, std::vector<IngredientView> inputs) {
    RecipeView r;
    r.category = category::CRAFTING;
    r.width = w;
    r.height = h;
    r.inputs = std::move(inputs);
    return r;
}

RecipeView shapeless(std::vector<IngredientView> inputs) {
    RecipeView r;
    r.category = category::CRAFTING;
    r.shapeless = true;
    r.inputs = std::move(inputs);
    return r;
}

// Item catalog assembly policy, mirroring the upstream game/items/ItemCatalog.cpp
// filtering rules (hidden/block-form ids, NBT duplicates, untranslated and same-name
// registry extras).
bei::game::CatalogItemSpec catalogSpec(char const* id, std::int16_t aux, char const* name) {
    bei::game::CatalogItemSpec spec;
    spec.key.id       = id;
    spec.key.aux      = aux;
    spec.displayName  = name;
    spec.englishName  = name;
    return spec;
}

} // namespace

int main() {
    unsigned checks = 0;
    auto require = [&](bool good, char const* why) {
        ++checks;
        if (!good) throw std::runtime_error(why);
    };
    try {
        // --- ItemKey ---
        {
            auto k = ItemKey::parse("minecraft:oak_planks");
            require(k && k->id == "minecraft:oak_planks" && k->aux == 0, "parse plain id");
            require(k->nameSpace() == "minecraft" && k->path() == "oak_planks", "ns/path split");
            auto kAux = ItemKey::parse("minecraft:stone:3");
            require(kAux && kAux->aux == 3, "parse aux");
            auto kw = ItemKey::parse("minecraft:stone:*");
            require(kw && kw->isWildcard(), "parse wildcard");
            require(!ItemKey::parse("minecraft:::").has_value(), "malformed rejected");
            ItemKey wild{"minecraft:planks", ItemKey::ANY_AUX};
            require(wild.matches(ItemKey{"minecraft:planks", 2}), "wildcard aux matches");
            require(!ItemKey{"minecraft:planks", 1}.matches(ItemKey{"minecraft:planks", 2}), "aux mismatch");
        }

        // --- SearchEngine ---
        {
            auto items = sampleItems();
            SearchEngine engine;
            engine.setItems(&items);

            auto ids = [&](std::string_view q) {
                std::vector<std::string> out;
                for (auto i : engine.filter(q)) out.push_back(items[i].key.id);
                return out;
            };

            require(engine.filter("").size() == 4, "empty query returns all");
            require(engine.filter("   ").size() == 4, "blank query returns all");

            // AND of terms across tags/ids/names, with display-name (Japanese) matching.
            auto planks = ids("plank");
            require(planks.size() == 2, "plank matches both by id path");
            require(ids("板").size() == 2, "display name term 板 matches both planks");
            auto onlyOak = ids("板 -birch");
            require(onlyOak.size() == 1 && onlyOak[0] == "minecraft:oak_planks",
                    "display name term (板) with negation");
            require(ids("棒").size() == 1 && ids("棒")[0] == "minecraft:stick", "display name term 棒");

            // OR alternative.
            auto stickOrBirch = ids("stick|birch_planks");
            require(stickOrBirch.size() == 2, "alternatives OR");

            // Namespace prefix.
            require(ids("@birch_planks").empty(), "unknown namespace prefix no match");
            require(ids("@minecraft stick").size() == 1, "namespace+text");

            // Tag prefix.
            require(ids("#planks").size() == 2, "tag substring");

            // Id prefix.
            require(ids("$oak_").size() == 1, "id substring");

            // Pastable full id.
            require(ids("minecraft:stick").size() == 1, "full id term");

            // Quoted literal with space.
            {
                ItemEntry e;
                e.key.id = "minecraft:wool_white";
                e.displayName = "White Wool";
                e.englishName = "White Wool";
                items.push_back(std::move(e));
                engine.setItems(&items);
            }
            require(ids("\"white wool\"").size() == 1 && ids("white wool").size() == 1,
                    "quoted literal same as raw for ascii");

            // Case and diacritic insensitivity via folded English names.
            {
                ItemEntry e;
                e.key.id = "minecraft:cafe_sign";
                e.displayName = "Café Sign";
                e.englishName = "Café Sign";
                items.push_back(std::move(e));
                engine.setItems(&items);
            }
            require(ids("cafe").size() == 1, "diacritic folding");

            // Narrowing cache: results stay consistent as query grows.
            require(ids("plank").size() == 2 && ids("plank #minecraft:planks").size() == 2,
                    "narrowed query consistent");
            require(engine.lastScanCount() <= items.size(), "bounded scans");

            // Direct match on one entry.
            require(engine.matches(items[0], "oak"), "matches(entry, query)");
            require(!engine.matches(items[2], "oak"), "non-match");
        }

        // --- RecipeIndex ---
        {
            CategoryInfo crafting;
            crafting.id = category::CRAFTING;
            crafting.titleKey = "bei.category.crafting";
            crafting.fallbackTitle = "Crafting";
            crafting.layout = LayoutKind::CraftingGrid;
            crafting.workstations = {ItemKey{"minecraft:crafting_table", ItemKey::ANY_AUX}};
            crafting.order = 10;

            CategoryInfo furnace;
            furnace.id = category::FURNACE;
            furnace.titleKey = "bei.category.furnace";
            furnace.fallbackTitle = "Furnace";
            furnace.layout = LayoutKind::Smelting;
            furnace.workstations = {ItemKey{"minecraft:furnace", ItemKey::ANY_AUX}};
            furnace.order = 20;

            auto logs = ItemKey{"minecraft:oak_log", 0};

            RecipeView planks;
            planks.id = "oak_planks";
            planks.category = category::CRAFTING;
            planks.width = 1;
            planks.height = 1;
            planks.inputs = {IngredientView{{logs}, 1}};
            planks.outputs = {IngredientView{{ItemKey{"minecraft:oak_planks", 0}}, 4}};

            RecipeView sticks;
            sticks.id = "sticks";
            sticks.category = category::CRAFTING;
            sticks.width = 1;
            sticks.height = 2;
            sticks.inputs = {IngredientView{{ItemKey{"minecraft:oak_planks", 0}}, 1},
                             IngredientView{{ItemKey{"minecraft:oak_planks", 0}}, 1}};
            sticks.outputs = {IngredientView{{ItemKey{"minecraft:stick", 0}}, 4}};

            RecipeView smelt;
            smelt.id = "charcoal";
            smelt.category = category::FURNACE;
            smelt.inputs = {IngredientView{{logs}, 1}};
            smelt.outputs = {IngredientView{{ItemKey{"minecraft:charcoal", 0}}, 1}};

            RecipeIndex index;
            index.build({crafting, furnace}, {planks, sticks, smelt});
            require(index.size() == 3, "recipes stored");

            // Recipes(what produces oak_planks)
            auto recipesOfPlanks = index.lookup(ItemKey{"minecraft:oak_planks", 0}, LookupMode::Recipes);
            require(recipesOfPlanks.size() == 1 && recipesOfPlanks[0].category == category::CRAFTING,
                    "recipes: planks produced by crafting");
            require(index.recipesInCategory(recipesOfPlanks[0].category).size() == 2,
                    "category contains 2 crafting recipes");

            // Uses(what consumes oak_planks)
            auto usesOfPlanks = index.lookup(ItemKey{"minecraft:oak_planks", 0}, LookupMode::Uses);
            require(index.has(ItemKey{"minecraft:oak_planks", 0}, LookupMode::Uses), "uses has()");
            std::size_t usesTotal = 0;
            for (auto const& g : usesOfPlanks) usesTotal += g.recipes.size();
            require(usesTotal == 1, "uses: sticks only (logs recipe excluded)");

            // Workstation categories list ALL their recipes in Uses (crafting_table).
            auto usesOfTable = index.lookup(ItemKey{"minecraft:crafting_table", ItemKey::ANY_AUX}, LookupMode::Uses);
            require(index.has(ItemKey{"minecraft:crafting_table", ItemKey::ANY_AUX}, LookupMode::Uses),
                    "workstation has() in uses mode");
            require(usesOfTable.size() == 1 && usesOfTable[0].category == category::CRAFTING
                        && usesOfTable[0].recipes.size() == 2,
                    "workstation category lists all its recipes in uses");

            // oak_log is an input of both planks (crafting) and smelt (furnace).
            auto usesOfLogs = index.lookup(logs, LookupMode::Uses);
            std::size_t logsUses = 0;
            for (auto const& g : usesOfLogs) logsUses += g.recipes.size();
            require(logsUses == 2, "logs used by planks(crafting) and smelt(furnace)");

            // Wildcard aux matching.
            require(index.has(ItemKey{"minecraft:oak_planks", ItemKey::ANY_AUX}, LookupMode::Recipes),
                    "wildcard output lookup");
            require(!index.has(ItemKey{"minecraft:oak_log", ItemKey::ANY_AUX}, LookupMode::Recipes), "input-only item has no output recipe");
            require(index.has(ItemKey{"minecraft:oak_log", ItemKey::ANY_AUX}, LookupMode::Uses), "wildcard input lookup");
            require(!index.has(ItemKey{"minecraft:diamond", 0}, LookupMode::Recipes), "unrelated no recipes");

            // Duplicate recipe ids collapse (first wins).
            RecipeView dup = planks;
            dup.outputs[0].alternatives[0].aux = 1;
            RecipeIndex dupIdx;
            dupIdx.build({crafting}, {planks, dup});
            require(dupIdx.size() == 1, "duplicate recipe id dropped");

            // Duplicate categories merge workstations.
            CategoryInfo crafting2 = crafting;
            crafting2.workstations = {ItemKey{"minecraft:crafting_table", 1}};
            RecipeIndex merged;
            merged.build({crafting, crafting2}, {});
            require(merged.categories().size() == 1 && merged.categories()[0].workstations.size() == 2,
                    "duplicate category merged with extra workstations");

            require(index.lookupCount(ItemKey{"minecraft:stick", 0}, LookupMode::Recipes) == 1,
                    "lookupCount recipes for stick");
            require(index.lookupCount(ItemKey{"minecraft:oak_planks", 0}, LookupMode::Uses) == 1,
                    "lookupCount uses for planks");
            require(index.findCategory(category::CRAFTING) != nullptr, "findCategory");
            require(index.categorySize(category::FURNACE) == 1, "categorySize");
        }

        // --- TransferPlanner (bei::actions, game-independent) ---
        {
            // Shaped: keep shape, placed top-left in a larger grid.
            auto shaped2 = shaped(2, 2, {any("a"), any("b"), any("c"), any("d")});
            auto m3 = mapToGrid(shaped2, 3);
            require(m3.fits && m3.cellOfInput == std::vector<int>{0, 1, 3, 4}, "2x2 shaped maps {0,1,3,4} in 3x3");
            auto m2 = mapToGrid(shaped2, 2);
            require(m2.fits && m2.cellOfInput == std::vector<int>{0, 1, 2, 3}, "2x2 shaped maps row-major in 2x2");

            // Shaped: empty border trimmed, so a bottom-right 2x1 fits a 2x2 grid.
            std::vector<IngredientView> bordered(9);
            bordered[5] = any("a");
            bordered[8] = any("a");
            auto trim = mapToGrid(shaped(3, 3, bordered), 2);
            require(trim.fits, "border-trimmed 3x3 fits 2x2");
            require(trim.cellOfInput[5] == 0 && trim.cellOfInput[8] == 2 && trim.cellOfInput[0] == -1,
                    "border trim places remaining inputs top-left");

            // Too large does not fit; gridSize 0 never fits.
            std::vector<IngredientView> ring(9, any("minecraft:oak_planks"));
            ring[4] = {};
            require(!mapToGrid(shaped(3, 3, ring), 2).fits, "3x3 ring does not fit 2x2");
            require(mapToGrid(shaped(3, 3, ring), 3).fits, "3x3 ring fits 3x3");
            require(!mapToGrid(shaped(3, 3, ring), 0).fits, "gridSize 0 never fits");

            // Shapeless: row-by-row fill, empty inputs skipped.
            auto sl = mapToGrid(shapeless({any("a"), {}, any("b"), any("c")}), 2);
            require(sl.fits && sl.cellOfInput == std::vector<int>{0, -1, 1, 2}, "shapeless fills row by row");
            require(!mapToGrid(shapeless(std::vector<IngredientView>(5, any("a"))), 2).fits,
                    "five shapeless inputs do not fit 2x2");

            // Counts are shared: 4 needed, 3 owned -> exactly one input missing.
            auto fourPlanks = shaped(2, 2, std::vector<IngredientView>(4, any("minecraft:oak_planks")));
            std::vector<PoolEntry> pool;
            addToPool(pool, {"minecraft:oak_planks", 0}, 2, 64);
            addToPool(pool, {"minecraft:oak_planks", 0}, 1, 64);
            require(assign(fourPlanks, pool, 1).missing.size() == 1, "4 needed 3 owned: one input missing");
            addToPool(pool, {"minecraft:oak_planks", 0}, 1, 64);
            require(assign(fourPlanks, pool, 1).complete(), "4 needed 4 owned: complete");

            // Wildcard aux matches any kind, but one cell holds one kind only.
            std::vector<PoolEntry> woolPool;
            addToPool(woolPool, {"minecraft:wool", 3}, 1, 64);
            addToPool(woolPool, {"minecraft:wool", 14}, 2, 64);
            auto wool = assign(shapeless({any("minecraft:wool")}), woolPool, 2);
            require(wool.complete() && wool.chosen[0] == ItemKey{"minecraft:wool", 14},
                    "wildcard picks the kind with the most left");
            require(!assign(shapeless({any("minecraft:wool")}), woolPool, 3).complete(),
                    "3 total across kinds is not 3 of one kind");
            require(!assign(shapeless({exact("minecraft:wool", 5)}), woolPool, 1).complete(),
                    "exact aux not matched by other aux kinds");

            // Constrained inputs are matched first.
            RecipeView constrained = shapeless({
                {{ItemKey{"oak", 0}, ItemKey{"birch", 0}}, 1},
                exact("oak"),
            });
            std::vector<PoolEntry> woodPool;
            addToPool(woodPool, {"oak", 0}, 1, 64);
            addToPool(woodPool, {"birch", 0}, 1, 64);
            auto ca = assign(constrained, woodPool, 1);
            require(ca.complete() && ca.chosen[0] == ItemKey{"birch", 0} && ca.chosen[1] == ItemKey{"oak", 0},
                    "constrained-first: flexible input takes birch, exact takes oak");

            // maxSets bounded by item count and max stack size.
            auto oneLog = shapeless({any("log")});
            std::vector<PoolEntry> logPool;
            addToPool(logPool, {"log", 0}, 5, 64);
            require(maxSets(oneLog, logPool) == 5, "maxSets bounded by count");
            auto twoPlanks = shaped(1, 2, {any("plank"), any("plank")});
            std::vector<PoolEntry> plankPool;
            addToPool(plankPool, {"plank", 0}, 9, 64);
            require(maxSets(twoPlanks, plankPool) == 4, "maxSets 9/2 = 4");
            std::vector<PoolEntry> pearlPool;
            addToPool(pearlPool, {"pearl", 0}, 40, 16);
            require(maxSets(shapeless({any("pearl")}), pearlPool) == 16, "maxSets bounded by maxStack");
            require(maxSets(oneLog, {}) == 0, "empty pool: zero sets");

            // Station mapping.
            require(stationFor(category::CRAFTING) == Station::Crafting, "station crafting");
            require(stationFor(category::FURNACE) == Station::Furnace, "station furnace");
            require(stationFor(category::BLAST_FURNACE) == Station::BlastFurnace, "station blast furnace");
            require(stationFor(category::SMOKER) == Station::Smoker, "station smoker");
            require(stationFor(category::SMITHING) == Station::SmithingTable, "station smithing");
            require(stationFor(category::CAMPFIRE) == Station::None, "campfire not transferable");
            require(stationFor(category::BREWING) == Station::None, "brewing not transferable");
            require(stationFor(category::FUEL) == Station::None, "fuel not transferable");
            require(stationFor(category::ANVIL) == Station::None, "anvil not transferable");
            require(stationFor(category::COMPOSTING) == Station::None, "composting not transferable");
            require(stationFor("bei:tag/custom") == Station::None, "unknown category not transferable");

            // Furnace tag round trip.
            for (auto s : {Station::Furnace, Station::BlastFurnace, Station::Smoker}) {
                require(!furnaceTagOf(s).empty() && furnaceStationOf(furnaceTagOf(s)) == s,
                        "furnace tag round trip");
            }
            require(furnaceTagOf(Station::Crafting).empty() && furnaceTagOf(Station::SmithingTable).empty(),
                    "non-furnace stations have no tag");
            require(furnaceStationOf("campfire") == Station::None && furnaceStationOf("") == Station::None,
                    "unknown tags map to no station");

            // Fuel preference order; the smelted ingredient is never burned.
            std::vector<ItemKey> fuels{{"coal", 0}, {"charcoal", 0}, {"log", ItemKey::ANY_AUX}};
            std::vector<PoolEntry> fuelPool;
            addToPool(fuelPool, {"log", 2}, 10, 64);
            addToPool(fuelPool, {"charcoal", 0}, 3, 64);
            require(pickFuel(fuels, fuelPool, {"iron_ore", 0}) == ItemKey{"charcoal", 0},
                    "coal missing: charcoal before logs by preference");
            fuelPool.clear();
            addToPool(fuelPool, {"log", 2}, 10, 64);
            require(pickFuel(fuels, fuelPool, {"iron_ore", 0}) == ItemKey{"log", 2},
                    "wildcard fuel matches concrete aux");
            require(pickFuel(fuels, fuelPool, {"log", 2}).empty(), "ingredient itself never used as fuel");
            addToPool(fuelPool, {"log", 1}, 4, 64);
            require(pickFuel(fuels, fuelPool, {"log", 2}) == ItemKey{"log", 1},
                    "another log variant still burns while smelting this one");
            require(pickFuel({}, fuelPool, {}).empty(), "no fuels: empty pick");

            // Smelting and smithing sets.
            RecipeView smelt;
            smelt.category = category::FURNACE;
            smelt.inputs = {any("raw_iron")};
            std::vector<PoolEntry> orePool;
            addToPool(orePool, {"raw_iron", 0}, 100, 64);
            require(maxSets(smelt, orePool) == 64, "smelting caps at full stack");
            require(assign(smelt, orePool, 1).complete(), "smelting single set complete");

            RecipeView smith;
            smith.category = category::SMITHING;
            smith.inputs = {exact("upgrade"), any("diamond_sword"), exact("netherite_ingot")};
            std::vector<PoolEntry> smithPool;
            addToPool(smithPool, {"upgrade", 0}, 3, 64);
            addToPool(smithPool, {"diamond_sword", 0}, 2, 1);
            addToPool(smithPool, {"netherite_ingot", 0}, 3, 64);
            require(maxSets(smith, smithPool) == 1, "unstackable base limits smithing to one set");
            smithPool.clear();
            addToPool(smithPool, {"diamond_sword", 0}, 1, 1);
            addToPool(smithPool, {"netherite_ingot", 0}, 1, 64);
            require(assign(smith, smithPool, 1).missing == std::vector<int>{0},
                    "missing template reported as input 0");
        }

        // --- CatalogModel (item catalog assembly, from BEI game/items) ---
        {
            using namespace bei::game;

            auto catalogSpec = [](char const* id, std::int16_t aux, char const* name) {
                CatalogItemSpec spec;
                spec.key.id      = id;
                spec.key.aux     = aux;
                spec.displayName = name;
                spec.englishName = name;
                return spec;
            };

            require(isHiddenId("minecraft:air"), "hidden id: air");
            require(isHiddenId("minecraft:reserved6"), "hidden id: reserved6");
            require(isHiddenId("minecraft:client_request_placeholder_block"), "hidden id: placeholder");
            require(!isHiddenId("minecraft:stone"), "normal id not hidden");
            require(!isHiddenId("minecraft:light_block_0"), "flattened light_block stays seen");

            require(isBlockFormId("minecraft:water"), "block form: water");
            require(isBlockFormId("minecraft:end_gateway"), "block form: end gateway");
            require(isBlockFormId("minecraft:flowing_water"), "block form: flowing prefix");
            require(isBlockFormId("minecraft:deprecated_anvil"), "block form: deprecated prefix");
            require(isBlockFormId("minecraft:petrified_oak_slab"), "block form: petrified prefix");
            require(isBlockFormId("minecraft:oak_double_slab"), "block form: double slab");
            require(isBlockFormId("minecraft:waxed_double_cut_copper_slab"), "block form: waxed double slab");
            require(!isBlockFormId("minecraft:oak_slab"), "plain slab is a real item");
            require(isBlockFormId("minecraft:standing_sign"), "block form: standing sign path");
            require(isBlockFormId("minecraft:dark_oak_wall_sign"), "block form: wall sign suffix");
            require(!isBlockFormId("minecraft:oak_sign"), "crafted sign item stays seen");
            require(isBlockFormId("minecraft:candle_cake"), "block form: candle cake");
            require(isBlockFormId("minecraft:cave_vines"), "block form: cave vines");
            require(isBlockFormId("minecraft:cave_vines_body_with_berries"), "block form: cave vines body");
            require(isBlockFormId("minecraft:sweet_berry_bush"), "block form: berry bush");
            require(!isBlockFormId("torch"), "no-colon plain id is not a block form");

            require(stripFormatting("\xC2\xA7" "aGreen") == "Green", "format code stripped");
            require(stripFormatting("\xC2\xA7\xE3\x81\x82") == "", "multibyte format char skipped whole");
            require(stripFormatting("Caf\xC3\xA9") == "Caf\xC3\xA9", "plain utf-8 text kept");
            require(stripFormatting("a\xC2" "b") == "a\xC2" "b", "lone C2 byte not treated as section sign");
            require(lowerAscii("Oak Log") == "oak log", "ascii lower");
            require(lowerAscii("\xE3\x82\xAA\xE3\x83\xBC\xE3\x82\xAF") == "\xE3\x82\xAA\xE3\x83\xBC\xE3\x82\xAF",
                    "non-ascii untouched");

            // Creative: oak_planks (kept), stick (kept), oak_planks with different NBT
            // (duplicate), air (hidden, uncounted). Still a second aux variant is separate.
            std::vector<CatalogItemSpec> creative;
            creative.push_back(catalogSpec("minecraft:oak_planks", 0, "オークの板"));
            creative.push_back(catalogSpec("minecraft:stick", 0, "棒"));
            creative.push_back(catalogSpec("minecraft:oak_planks", 0, "オークの板")); // NBT duplicate
            creative.push_back(catalogSpec("minecraft:air", 0, "Air"));              // hidden

            std::vector<CatalogItemSpec> extras;
            extras.push_back(catalogSpec("minecraft:apple", 0, "りんご"));
            extras.push_back(catalogSpec("minecraft:wheat", 0, ""));           // untranslated
            extras.push_back(catalogSpec("minecraft:oak_log", 0, "オークの原木"));
            extras.push_back(catalogSpec("minecraft:legacy_log", 0, "オークの原木")); // same name as oak_log
            extras.push_back(catalogSpec("minecraft:legacy_stick", 0, "棒"));  // same name as creative stick
            extras.push_back(catalogSpec("minecraft:water", 0, "水"));         // block form
            extras.push_back(catalogSpec("minecraft:oak_planks", 0, "オークの板")); // id already listed
            extras.push_back(catalogSpec("minecraft:light_block_5", 0, "ライト"));  // distinct variant

            auto assembly = assembleCatalog(creative, extras);
            require(assembly.creativeCount == 2, "creative kept: planks + stick");
            require(assembly.extraCount == 3, "extras kept: apple + oak_log + light_block_5");
            require(assembly.duplicates == 1, "nbt duplicate counted");
            require(assembly.hidden == 1, "water counted hidden");
            require(assembly.untranslated == 1, "empty name counted untranslated");
            require(assembly.sameName == 2, "legacy aliases counted same name");
            require(assembly.entries.size() == 5, "five entries kept");

            require(assembly.entries[0].key == (ItemKey{"minecraft:oak_planks", 0}), "entry 0 creative order");
            require(assembly.entries[0].order == 0 && assembly.entries[1].order == 1, "stable order field");
            require(assembly.entries[2].key.id == "minecraft:apple", "extras sorted by id");
            require(assembly.entries[3].key.id == "minecraft:legacy_log", "extra kept before its alias");
            require(assembly.entries[4].key.id == "minecraft:light_block_5", "distinct variant stays");
            require(assembly.entries[4].order == 4, "extras continue the order");

            require(catalogFind(assembly, ItemKey{"minecraft:legacy_log", 0}) == &assembly.entries[3],
                    "find by exact key");
            require(catalogFind(assembly, ItemKey{"minecraft:light_block_5", 0}) == &assembly.entries[4],
                    "find by exact key (distinct variant)");
            require(catalogFind(assembly, ItemKey{"minecraft:apple", 2}) == nullptr, "unknown aux not found");
            require(!assembly.firstById.contains("minecraft:oak_planks")
                        || assembly.entries[assembly.firstById.at("minecraft:oak_planks")].key.aux == 0,
                    "firstById keeps the first creative listing");
            require(catalogFindByNameId(assembly, "minecraft:light_block_5") == &assembly.entries[4],
                    "findByNameId hits the kept variant");
            require(catalogFindByNameId(assembly, "minecraft:water") == nullptr, "hidden id not findable");
        }

        // --- BEI-04/06 GUI support fixtures: bounded page/scroll math and the
        // recipe screen navigation (recipes/uses, back stack, favorites, history).
        {
            auto boundedWindow = [](std::size_t total, std::size_t page, std::size_t pageSize) {
                if (pageSize == 0) return std::pair(std::size_t{0}, std::size_t{0});
                std::size_t const begin = std::min(page * pageSize, total);
                return std::pair(begin, std::min(begin + pageSize, total));
            };
            auto const empty = boundedWindow(0, 0, 12);
            require(empty.first == 0 && empty.second == 0, "empty search result: page 0 is empty");
            auto const single = boundedWindow(1, 0, 12);
            require(single.first == 0 && single.second == 1, "one result: page 0 holds it");
            auto const past = boundedWindow(1, 1, 12);
            require(past.first == 1 && past.second == 1, "one result: page 1 clamps to empty");
            auto windowed = boundedWindow(30, 2, 12);
            require(windowed.first == 24 && windowed.second == 30, "30 rows: page 2 is rows 24..30");
            std::size_t pages = (30 + 11) / 12;
            require(pages == 3, "30 rows at 12/page: 3 pages");
            pages = (0 + 11) / 12;
            require(pages == 0, "no rows: no pages");

            // Recipe screen over a small index: one crafting + one furnace recipe.
            CategoryInfo craftingCat;
            craftingCat.id            = category::CRAFTING;
            craftingCat.fallbackTitle = "作業台";
            craftingCat.layout        = LayoutKind::CraftingGrid;
            craftingCat.order         = 0;
            craftingCat.workstations  = {ItemKey{"minecraft:crafting_table", ItemKey::ANY_AUX}};
            CategoryInfo furnaceCat;
            furnaceCat.id            = category::FURNACE;
            furnaceCat.fallbackTitle = "かまど";
            furnaceCat.layout        = LayoutKind::Smelting;
            furnaceCat.order         = 1;
            furnaceCat.workstations  = {ItemKey{"minecraft:furnace", ItemKey::ANY_AUX}};

            RecipeView planksFromLogs = shapeless({any("minecraft:oak_log")});
            planksFromLogs.id         = "planks";
            planksFromLogs.outputs    = {exact("minecraft:oak_planks", 0)};
            RecipeView sticks         = shaped(1, 2, {any("minecraft:oak_planks")});
            sticks.id                 = "sticks";
            sticks.outputs            = {exact("minecraft:stick", 0)};
            RecipeView smeltLog       = shapeless({any("minecraft:oak_log")});
            smeltLog.id               = "charcoal";
            smeltLog.category         = category::FURNACE;
            smeltLog.outputs          = {exact("minecraft:charcoal", 0)};
            smeltLog.catalysts        = {any("minecraft:coal")};

            RecipeIndex index;
            index.build({craftingCat, furnaceCat}, {planksFromLogs, sticks, smeltLog});
            require(index.size() == 3, "screen fixture index: 3 recipes");

            RecipeScreen screen;
            screen.setIndex(&index, 7);
            require(!screen.open_(), "screen starts closed");
            require(!screen.back(), "back on a closed screen: refused");

            screen.open(ItemKey{"minecraft:oak_planks", 0}, LookupMode::Recipes);
            require(screen.open_() && screen.item() == (ItemKey{"minecraft:oak_planks", 0}),
                    "open: plank recipe view");
            require(screen.mode() == LookupMode::Recipes && screen.groups().size() == 1,
                    "plank recipes: one crafting group");
            require(screen.rowCount() == 2, "plank recipes: header + 1 recipe row");
            require(screen.row(0).isHeader && screen.row(1).recipe == std::size_t{0},
                    "rows: header then the planks-from-log recipe (index pos 0)");

            // Bounded page slicing over the flattened rows (BEI-04 page/scroll).
            auto page0 = screen.page(0, 1);
            require(page0.size() == 1 && page0[0].isHeader, "page size 1: page 0 is the header");
            auto page1 = screen.page(1, 1);
            require(page1.size() == 1 && !page1[0].isHeader, "page size 1: page 1 is the recipe");
            require(screen.page(2, 1).empty(), "page size 1: page 2 past the end is empty");
            auto fullPage = screen.page(0, 64);
            require(fullPage.size() == 2, "oversized page: clamped to row count");

            // Uses mode: planks are consumed by the stick recipe only.
            screen.setMode(LookupMode::Uses);
            require(screen.mode() == LookupMode::Uses && screen.rowCount() == 2,
                    "plank uses: header + stick recipe");
            require(screen.groups()[0].category == category::CRAFTING,
                    "plank uses: crafting group only (catalysts excluded)");

            // Furnace uses pick up the smelting recipes plus the workstation category.
            screen.show(ItemKey{"minecraft:furnace", ItemKey::ANY_AUX}, LookupMode::Uses);
            require(screen.groups().size() >= 1 && screen.groups()[0].category == category::FURNACE,
                    "furnace uses: workstation category first");
            require(screen.rowCount() >= 2, "furnace uses: at least header + charcoal recipe");

            // Back stack: open() pushes the previous view; show()/setMode() replace in place.
            RecipeScreen nav;
            nav.setIndex(&index, 7);
            nav.open(ItemKey{"minecraft:oak_planks", 0}, LookupMode::Recipes);           // current=planks
            nav.open(ItemKey{"minecraft:stick", 0}, LookupMode::Recipes);                // push planks
            nav.open(ItemKey{"minecraft:furnace", ItemKey::ANY_AUX}, LookupMode::Uses);  // push stick
            nav.setMode(LookupMode::Recipes);
            require(nav.item() == (ItemKey{"minecraft:furnace", ItemKey::ANY_AUX})
                        && nav.mode() == LookupMode::Recipes,
                    "setMode replaces the current view in place");
            require(nav.back() && nav.item() == (ItemKey{"minecraft:stick", 0}),
                    "back 1: stick view");
            require(nav.back() && nav.item() == (ItemKey{"minecraft:oak_planks", 0}),
                    "back 2: planks view");
            require(!nav.back(), "back stack drained");
            nav.show(ItemKey{"minecraft:stick", 0}, LookupMode::Uses);
            require(nav.item().id == "minecraft:stick" && nav.mode() == LookupMode::Uses,
                    "show replaces without pushing");
            nav.close();
            require(!nav.open_() && !nav.back(), "close clears the view and the stack");

            // Visit history: newest first, consecutive dedup, bounded.
            RecipeScreen historyScreen;
            historyScreen.setIndex(&index, 7);
            historyScreen.open(ItemKey{"minecraft:oak_log", 0}, LookupMode::Recipes);
            historyScreen.open(ItemKey{"minecraft:oak_log", 0}, LookupMode::Uses);
            require(historyScreen.history().size() == 1, "history: consecutive reopen deduped");
            historyScreen.open(ItemKey{"minecraft:stick", 0}, LookupMode::Recipes);
            require(historyScreen.history().size() == 2 && historyScreen.history()[0].id == "minecraft:stick",
                    "history: newest first");
            for (int i = 0; i < 64; ++i)
                historyScreen.open(ItemKey{"minecraft:stone:" + std::to_string(i % 7), 0}, LookupMode::Recipes);
            require(historyScreen.history().size() == RecipeScreen::MAX_HISTORY,
                    "history: bounded at MAX_HISTORY");

            // Favorites: toggle both ways, newest first, JSON round-trip.
            RecipeScreen favScreen;
            favScreen.setIndex(&index, 7);
            require(favScreen.toggleFavorite(ItemKey{"minecraft:stick", 0}), "favorite: stick starred");
            require(favScreen.isFavorite(ItemKey{"minecraft:stick", 0}), "favorite: stick is starred");
            require(!favScreen.toggleFavorite(ItemKey{"minecraft:stick", 0}), "favorite: stick unstarred");
            require(!favScreen.isFavorite(ItemKey{"minecraft:stick", 0}), "favorite: stick cleared");
            favScreen.toggleFavorite(ItemKey{"minecraft:stick", 0});
            favScreen.toggleFavorite(ItemKey{"minecraft:oak_planks", 0});
            require(favScreen.favorites().items().size() == 2
                        && favScreen.favorites().items()[0].id == "minecraft:oak_planks",
                    "favorites: newest first");
            RecipeScreen restored;
            restored.setIndex(&index, 7);
            require(restored.favorites().fromJsonText(favScreen.favorites().toJsonText()),
                    "favorites: JSON round-trip");
            require(restored.isFavorite(ItemKey{"minecraft:stick", 0})
                        && restored.isFavorite(ItemKey{"minecraft:oak_planks", 0}),
                    "favorites: restored both entries");
        }

        // --- BEI-07 station placement composition: fail-closed rejections and plans.
        {
            // Planks-from-logs (shapeless, 1 input) and a 2x2-shaped recipe.
            RecipeView planks = shapeless({any("minecraft:oak_log")});
            planks.id         = "planks";
            planks.outputs    = {exact("minecraft:oak_planks", 0)};
            RecipeView sticks = shaped(1, 2, {any("minecraft:oak_planks")});
            sticks.id         = "sticks";
            sticks.outputs    = {exact("minecraft:stick", 0)};

            std::vector<PoolEntry> pool;
            addToPool(pool, {"minecraft:oak_log", 0}, 7, 64);
            addToPool(pool, {"minecraft:oak_planks", 0}, 10, 64);

            // Rejections fail closed (empty steps, !ok, reason set).
            auto none = planStationPlacement(planks, Station::None, pool, 1);
            require(!none.ok && none.steps.empty() && !none.rejectReason.empty(),
                    "untransferable category: rejected");
            auto zero = planStationPlacement(planks, Station::Crafting, pool, 0);
            require(!zero.ok && zero.steps.empty(), "zero sets: rejected");
            std::vector<PoolEntry> emptyPool;
            auto broke = planStationPlacement(planks, Station::Crafting, emptyPool, 1);
            require(!broke.ok && broke.steps.empty() && !broke.rejectReason.empty(),
                    "unaffordable inputs: rejected");

            // Crafting prefers the 3x3 table; a 2x2 recipe maps into both.
            auto table = planStationPlacement(sticks, Station::Crafting, pool, 4);
            require(table.ok && table.gridSize == 3, "2x2 recipe: prefers the 3x3 table");
            require(table.sets == 4, "crafting sets: requested 4 accepted (5 planks vs 10 owned)");
            require(table.steps.size() == 1 && table.steps[0].slot == 0                        && table.steps[0].key.id == "minecraft:oak_planks"
                        && table.steps[0].count == 4,
                    "stick cells: one stack of 4 planks per craft");
            // A 3x3-only recipe can never enter the inventory 2x2 grid.
            RecipeView big = shaped(3, 3, std::vector<IngredientView>(9, any("minecraft:oak_log")));
            big.id         = "big";
            big.outputs    = {exact("minecraft:oak_planks", 0)};
            auto inv2x2 = planStationPlacement(big, Station::Crafting, pool, 1);
            require(!inv2x2.ok && inv2x2.steps.empty(), "3x3-only recipe into 2x2: rejected");
            std::vector<PoolEntry> tight;
            addToPool(tight, {"minecraft:oak_log", 0}, 3, 64);
            auto capped = planStationPlacement(planks, Station::Crafting, tight, 9);
            require(capped.ok && capped.sets == 3, "sets capped by the pool (3 logs -> 3 sets)");

            // Furnace: input + mandatory fuel; the ingredient is never its own fuel.
            RecipeView charcoal = shapeless({any("minecraft:oak_log")});
            charcoal.id         = "charcoal";
            charcoal.category   = category::FURNACE;
            charcoal.outputs    = {exact("minecraft:charcoal", 0)};
            std::vector<PoolEntry> ore;
            addToPool(ore, {"minecraft:oak_log", 0}, 20, 64);
            auto noFuel = planStationPlacement(charcoal, Station::Furnace, ore, 8,
                                               {ItemKey{"minecraft:lapis_lazuli", 0}}, {});
            require(!noFuel.ok && noFuel.steps.empty() && noFuel.rejectReason == "no usable fuel in the pool",
                    "smelting without fuel: rejected");
            std::vector<PoolEntry> fuelPool;
            addToPool(fuelPool, {"minecraft:coal", 0}, 10, 64);
            addToPool(fuelPool, {"minecraft:oak_log", 0}, 20, 64);
            auto smelt = planStationPlacement(charcoal, Station::Furnace, ore, 8, {}, fuelPool);
            require(smelt.ok && smelt.sets == 8, "smelting sets: full stack cap");
            require(smelt.steps.size() == 1 && smelt.steps[0].slot == 0
                        && smelt.steps[0].count == 8,
                    "smelting input: 8 logs into slot 0");
            require(smelt.fuel == (ItemKey{"minecraft:coal", 0}),
                    "fuel: first preference wins, ingredient skipped");
        }

        // --- BEI-07 runtime step emission over StationPlan (fail-closed, offline). ---
        {
            // Inventory helpers: 36 slots, plus the station slot vector per screen kind.
            auto inv = [](std::map<int, StationStack> slots) {
                std::vector<StationStack> out(36);
                for (auto const& [slot, stack] : slots) out[static_cast<std::size_t>(slot)] = stack;
                return out;
            };
            auto stackOf = [](char const* id, int count, int maxStack = 64, bool locked = false) {
                return StationStack{ItemKey{id, 0}, count, maxStack, locked};
            };
            auto emptyStation = [](int slots) { return std::vector<StationStack>(static_cast<std::size_t>(slots)); };
            auto gridStation  = [](std::map<int, StationStack> slots, int total) {
                std::vector<StationStack> out(static_cast<std::size_t>(total));
                for (auto const& [slot, stack] : slots) out[static_cast<std::size_t>(slot)] = stack;
                return out;
            };

            // Bedrock descriptors encode "any aux" as -1; matching must see the wildcard.
            require(!ItemKey{"minecraft:oak_planks", -1}.matches(ItemKey{"minecraft:oak_planks", 0}),
                    "aux -1: not a wildcard for raw matches()");
            RecipeView tagRecipe = shapeless({any("minecraft:oak_log")});
            tagRecipe.inputs[0].alternatives = {ItemKey{"minecraft:oak_log", -1}};
            auto normalized = normalizedForMatching(tagRecipe);
            require(normalized.inputs[0].alternatives[0].aux == ItemKey::ANY_AUX
                        && normalized.inputs[0].alternatives[0].matches(ItemKey{"minecraft:oak_log", 0}),
                    "normalizedForMatching: aux -1 widened to ANY_AUX");

            RecipeView planks = shapeless({any("minecraft:oak_log")});
            planks.id         = "planks";
            planks.outputs    = {exact("minecraft:oak_planks", 0)};
            RecipeView sticks = shaped(1, 2, {IngredientView{{ItemKey{"minecraft:oak_planks", ItemKey::ANY_AUX}}, 2}});
            sticks.id         = "sticks";
            sticks.outputs    = {exact("minecraft:stick", 0)};

            // Plans are bound to the observed grid (fail closed against the wrong screen).
            std::vector<PoolEntry> pool;
            addToPool(pool, {"minecraft:oak_log", 0}, 20, 64);
            addToPool(pool, {"minecraft:oak_planks", 0}, 40, 64);
            auto table = planStationPlacement(sticks, Station::Crafting, pool, 4, {}, {}, 9);
            require(table.ok && table.gridSize == 3, "observed grid 9: 3x3 plan accepted");
            auto pocket = planStationPlacement(sticks, Station::Crafting, pool, 4, {}, {}, 4);
            require(pocket.ok && pocket.gridSize == 2 && pocket.sets == 4,
                    "observed grid 4: plan re-derived onto the 2x2");
            RecipeView big = shaped(3, 3, std::vector<IngredientView>(9, any("minecraft:oak_log")));
            big.id         = "big";
            big.outputs    = {exact("minecraft:oak_planks", 0)};
            auto wrongGrid = planStationPlacement(big, Station::Crafting, pool, 1, {}, {}, 4);
            require(!wrongGrid.ok && wrongGrid.rejectReason == "recipe does not fit the observed grid",
                    "3x3-only recipe on the 2x2 grid: rejected");

            // One stack feeds one cell; several stacks feed one cell only when needed.
            auto run = runStationPlacement(sticks, table, inv({{9, stackOf("minecraft:oak_planks", 10)}}),
                                           emptyStation(9));
            require(run.ok && run.steps.size() == 1 && run.steps[0].source == 9 && run.steps[0].target == 36
                        && run.steps[0].amount == 8,
                    "crafting: one inventory stack seats one cell (2 planks x 4 sets)");
            auto split = runStationPlacement(sticks, table,
                                             inv({{0, stackOf("minecraft:oak_planks", 4)},
                                                  {5, stackOf("minecraft:oak_planks", 6)}}),
                                             emptyStation(9));
            require(split.ok && split.steps.size() == 2 && split.steps[0].amount == 4 && split.steps[1].amount == 4,
                    "crafting: two stacks refill the same cell in slot order");
            auto shortInv = runStationPlacement(sticks, table, inv({{9, stackOf("minecraft:oak_planks", 6)}}),
                                                emptyStation(9));
            require(!shortInv.ok && shortInv.steps.empty(), "crafting: inventory shortfall rejects the run");
            auto lockedInv = runStationPlacement(
                sticks, table,
                inv({{9, stackOf("minecraft:oak_planks", 40, 64, true)}, {10, stackOf("minecraft:oak_planks", 7)}}),
                emptyStation(9));
            require(!lockedInv.ok && lockedInv.steps.empty(), "crafting: locked stacks are never consumed");
            // The 3x3-only recipe must bind to the observed 9-slot table, and BEI's evict-then-place
            // order seats nothing until the grid's leftovers are back in the inventory.
            auto bigPlan3 = planStationPlacement(big, Station::Crafting, pool, 1, {}, {}, 9);
            require(bigPlan3.ok && bigPlan3.gridSize == 3, "3x3-only recipe plans onto the crafting table");
            std::vector<StationStack> leftoverGrid = emptyStation(9);
            leftoverGrid[0] = stackOf("minecraft:oak_log", 2);
            auto evictRun = runStationPlacement(big, bigPlan3, inv({{2, stackOf("minecraft:oak_log", 9)}}),
                                                leftoverGrid);
            require(evictRun.ok && evictRun.steps.size() == 10 && evictRun.steps[0].source == 36
                        && evictRun.steps[0].target == 2 && evictRun.steps[0].amount == 2
                        && evictRun.steps[1].source == 2 && evictRun.steps[1].target == 36
                        && evictRun.steps[1].amount == 1,
                    "crafting: grid leftovers evicted first (BEI plan-first, evict-then-place)");

            // Furnace: input first, fuel last; a stocked fuel slot is left alone (BEI addFuel).
            RecipeView charcoal = shapeless({any("minecraft:oak_log")});
            charcoal.id         = "charcoal";
            charcoal.category   = category::FURNACE;
            charcoal.outputs    = {exact("minecraft:charcoal", 0)};
            auto smeltPlan      = planStationPlacement(charcoal, Station::Furnace,
                                                       [] {
                                                           std::vector<PoolEntry> p;
                                                           addToPool(p, {"minecraft:oak_log", 0}, 20, 64);
                                                           addToPool(p, {"minecraft:coal", 0}, 10, 64);
                                                           return p;
                                                       }(),
                                                       8);
            require(smeltPlan.ok && smeltPlan.fuel == (ItemKey{"minecraft:coal", 0}),
                    (std::string("smelting plan: fuel fallback ok=") + (smeltPlan.ok ? "1" : "0")
                        + " fuel=" + smeltPlan.fuel.id + "/" + std::to_string(smeltPlan.fuel.aux)
                        + " r=" + smeltPlan.rejectReason)
                        .c_str());
            auto smeltRun = runStationPlacement(charcoal, smeltPlan,
                                                inv({{0, stackOf("minecraft:oak_log", 20)},
                                                     {3, stackOf("minecraft:coal", 10)}}),
                                                emptyStation(2));
            require(smeltRun.ok && smeltRun.steps.size() == 2 && smeltRun.steps[0].source == 0
                        && smeltRun.steps[0].target == 36 && smeltRun.steps[0].amount == 8
                        && smeltRun.steps[1].source == 3 && smeltRun.steps[1].target == 37
                        && smeltRun.steps[1].amount == 10,
                    "furnace: input then whole fuel stack");
            auto burning = runStationPlacement(charcoal, smeltPlan,
                                               inv({{0, stackOf("minecraft:oak_log", 20)}}),
                                               gridStation({{1, stackOf("minecraft:coal", 3)}}, 2));
            require(burning.ok && burning.steps.size() == 1 && burning.steps[0].target == 36,
                    "furnace: stocked fuel slot is kept, input still seated");
            auto fuelPlanLock = smeltPlan;
            auto noFuelLeft   = runStationPlacement(
                charcoal, fuelPlanLock,
                inv({{0, stackOf("minecraft:oak_log", 20)}, {3, stackOf("minecraft:coal", 10, 64, true)}}),
                emptyStation(2));
            require(!noFuelLeft.ok && noFuelLeft.steps.empty(), "furnace: fuel gone from inventory rejects");

            // Rollback write-back: every stocked station slot returns, same-key room first.
            auto rolledBack = planStationRollback(inv({{0, stackOf("minecraft:stick", 60)}}),
                                                  gridStation({{3, stackOf("minecraft:stick", 4)},
                                                               {7, stackOf("minecraft:oak_log", 2)}},
                                                              9),
                                                 128);
            require(rolledBack && rolledBack->size() == 2 && (*rolledBack)[0].source == 39 && (*rolledBack)[0].target == 0
                        && (*rolledBack)[0].amount == 4 && (*rolledBack)[1].source == 43 && (*rolledBack)[1].target == 1
                        && (*rolledBack)[1].amount == 2,
                    "rollback: same-key top-up first, then the empty slot");
            // Genuinely full inventory: all 36 slots stocked, no empty slot and no matching
            // key, so the write-back must strand (nullopt) instead of dropping the stacks.
            std::vector<StationStack> fullInv;
            for (int i = 0; i < 36; ++i) fullInv.push_back(stackOf("minecraft:stone", 64));
            auto stranded = planStationRollback(fullInv,
                                                gridStation({{3, stackOf("minecraft:stick", 4)}}, 9), 128);
            require(!stranded, "rollback: no room in the inventory leaves the run stranded (nullopt)");
            require(!planStationRollback(inv({{0, stackOf("minecraft:stone", 1)}}), emptyStation(1), 0),
                    "rollback: zero step cap is refused");
        }
    } catch (std::exception const& e) {
        std::cerr << "BEI core tests FAILED: " << e.what() << "\n";
        return 1;
    }
    std::cout << "BEI core tests PASS (" << checks << " checks)\n";
    return 0;
}
