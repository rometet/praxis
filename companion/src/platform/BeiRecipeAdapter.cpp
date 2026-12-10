// BEI recipe adapter implementation; see platform/BeiRecipeAdapter.h for the contract.
#include "platform/BeiRecipeAdapter.h"

#include "ll/api/event/EventBus.h"
#include "ll/api/event/client/ClientExitLevelEvent.h"
#include "ll/api/event/client/ClientJoinLevelEvent.h"
#include "ll/api/service/TargetedBedrock.h"
#include "ll/api/thread/ClientThreadExecutor.h"

#include "mc/world/item/Item.h"
#include "mc/world/item/ItemDescriptor.h"
#include "mc/world/item/ItemStackBase.h"
#include "mc/world/item/crafting/Recipe.h"
#include "mc/world/item/crafting/RecipeIngredient.h"
#include "mc/world/item/crafting/Recipes.h"
#include "mc/client/multiplayer/ClientLevel.h"
#include "mc/world/level/Level.h"

#include <map>
#include <shared_mutex>
#include <string>

namespace praxis::companion::bei {

namespace {

using ::bei::core::IngredientView;
using ::bei::core::RecipeView;

constexpr std::size_t kMaxAlternatives = 64; // per ingredient slot; far above real recipes
constexpr std::size_t kMaxInputs       = 9;  // 3x3 grid

/// Bedrock encodes "any aux" as -1 in descriptors; Bei core uses core::ItemKey::ANY_AUX.
::bei::core::ItemKey keyOfItemStackBase(::ItemStackBase const& stack) {
    if (stack.isNull()) return {};
    auto const& item = *stack.mItem;
    return ::bei::core::ItemKey{item.mFullName.get().getString(), stack.getAuxValue()};
}

/// Expands one recipe ingredient (ItemDescriptorCount) into a core::IngredientView.
IngredientView toIngredient(::RecipeIngredient const& ingredient) {
    IngredientView out;
    int            count = static_cast<int>(ingredient.mStackSize);
    out.count            = count > 0 ? count : 1;

    // Collect every concrete item the descriptor accepts via the same iteration the
    // crafting code uses; keeps only the first kMaxAlternatives entries.
    ::Item const*          fallback = nullptr;
    ingredient.forEachItemUntil([&](::Item const& item, short) {
        fallback = &item;
        out.alternatives.push_back(::bei::core::ItemKey{item.mFullName.get().getString(), -1});
        return out.alternatives.size() >= kMaxAlternatives; // true stops the iteration
    });
    if (!out.alternatives.empty()) return out;

    // Descriptor kinds that do not enumerate (molang etc.): fall back to the single item.
    if (fallback) {
        out.alternatives.push_back(
            ::bei::core::ItemKey{fallback->mFullName.get().getString(), ::bei::core::ItemKey::ANY_AUX}
        );
    }
    return out;
}

/// Converts one game recipe. Returns false when the recipe has no usable display.
bool convertRecipe(::Recipe const& recipe, RecipeView& out) {
    out.id = recipe.mRecipeId.get();

    auto const& ingredients = recipe.mMyIngredients;
    if (ingredients.get().empty()) return false;

    int width  = recipe.mWidth;
    int height = recipe.mHeight;
    if (width < 1 || width > 3 || height < 1 || height > 3) return false;
    out.width  = width;
    out.height = height;

    out.inputs.reserve(ingredients.get().size());
    for (auto const& ingredient : ingredients.get()) {
        IngredientView view = toIngredient(ingredient);
        if (view.alternatives.empty()) return false; // unresolvable ingredient: no display
        out.inputs.push_back(std::move(view));
    }

    auto const& results = recipe.mResults.get().mResults;
    out.outputs.reserve(results.get().size());
    for (auto const& stack : results.get()) {
        auto key = keyOfItemStackBase(stack);
        if (key.empty()) continue;
        IngredientView output;
        output.count         = stack.mCount > 0 ? stack.mCount : 1;
        output.alternatives.push_back(std::move(key));
        out.outputs.push_back(std::move(output));
    }
    return !out.outputs.empty();
}

} // namespace

RecipeStore& RecipeStore::get() {
    static RecipeStore instance;
    return instance;
}

namespace {

ll::event::ListenerPtr gJoin;
ll::event::ListenerPtr gExit;
std::atomic<bool>      gInstalled{false};

::Recipes const* currentRecipes() {
    auto client = ll::service::getClientInstance();
    auto level  = client ? client->getLevel() : nullptr;
    if (!level) return nullptr;
    auto& recipes = level->getRecipes(); // documented public virtual on Level
    return &recipes;
}

} // namespace

void RecipeStore::install() {
    auto& bus = ll::event::EventBus::getInstance();
    gJoin     = bus.emplaceListener<ll::event::ClientJoinLevelEvent>([this](auto&) { requestSnapshot(); });
    gExit     = bus.emplaceListener<ll::event::ClientExitLevelEvent>([this](auto&) { clear(); });
    gInstalled = true;
    requestSnapshot();
}

void RecipeStore::uninstall() {
    // Idempotent, like ItemCatalog::uninstall(): never remove a listener that is
    // not installed, and never clear while a rebuild is in flight without the
    // generation bump -- clear() owns both.
    bool expected = true;
    if (!gInstalled.compare_exchange_strong(expected, false)) {
        clear();
        return;
    }
    auto& bus = ll::event::EventBus::getInstance();
    if (gJoin) bus.removeListener(gJoin);
    if (gExit) bus.removeListener(gExit);
    gJoin.reset();
    gExit.reset();
    clear();
}

void RecipeStore::requestSnapshot() {
    if (!gInstalled.load()) return;
    bool expected = false;
    if (!mSnapshotQueued.compare_exchange_strong(expected, true)) return;
    ll::thread::ClientThreadExecutor::getDefault().execute([] {
        auto& store = RecipeStore::get();
        bool  queued = true;
        if (!store.mSnapshotQueued.compare_exchange_strong(queued, false) || !gInstalled.load()) return;
        // Recipes of the level that is current on the client thread; a level exit
        // drops both the level and its recipe store before this runs.
        auto* recipes = currentRecipes();
        store.snapshot(recipes);
    });
}

std::string RecipeStore::status() const {
    std::shared_lock lock(mMutex);
    return "recipes " + std::to_string(mViews.size()) + ", generation "
         + std::to_string(mGeneration.load(std::memory_order_relaxed));
}

std::uint64_t RecipeStore::snapshot(void const* level) {
    auto const* recipes = static_cast<::Recipes const*>(level);
    if (!recipes) {
        clear();
        return 0;
    }

    std::vector<RecipeView> views;
    // One snapshot pass over the game's recipe map, grouped by tag. The tag map is
    // std::map<HashedString, map<string, shared_ptr<Recipe>>>; iterating it is read-only.
    for (auto const& [tag, byId] : recipes->mRecipes.get()) {
        for (auto const& [id, recipePtr] : byId) {
            if (!recipePtr) continue;
            RecipeView view;
            if (!convertRecipe(*recipePtr, view)) continue;
            views.push_back(std::move(view));
        }
    }

    std::unique_lock lock(mMutex);
    mViews = std::move(views);
    ++mGeneration;
    return mGeneration.load(std::memory_order_relaxed);
}

void RecipeStore::clear() {
    std::unique_lock lock(mMutex);
    mViews.clear();
    ++mGeneration;
}

} // namespace praxis::companion::bei
