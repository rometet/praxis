// Item catalog adapter; see platform/BeiItemCatalog.h for the ported provenance and
// the threading/lifetime contract. rebuild()/clear()/displayStack()/displayName()
// run on the client thread; the rebuild is scheduled there by install()'s hooks.
#include "platform/BeiItemCatalog.h"

#include "game/CatalogModel.h"
#include "core/Settings.h"

#include "ll/api/event/EventBus.h"
#include "ll/api/event/client/ClientExitLevelEvent.h"
#include "ll/api/event/client/ClientJoinLevelEvent.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "ll/api/thread/ClientThreadExecutor.h"

#include "mc/client/game/MinecraftGame.h"
#include "mc/client/multiplayer/ClientLevel.h"
#include "mc/client/network/LegacyClientNetworkHandler.h"
#include "mc/locale/I18n.h"
#include "mc/locale/Localization.h"
#include "mc/world/item/Item.h"
#include "mc/world/item/ItemCommandVisibility.h"
#include "mc/world/item/ItemInstance.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/item/ItemTag.h"
#include "mc/world/item/registry/CreativeGroupInfo.h"
#include "mc/world/item/registry/CreativeItemEntry.h"
#include "mc/world/item/registry/CreativeItemRegistry.h"
#include "mc/world/item/registry/ItemRegistryRef.h"
#include "mc/world/level/block/BlockType.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <unordered_set>
#include <utility>

namespace praxis::companion::bei {

namespace {

ll::event::ListenerPtr gJoin;
ll::event::ListenerPtr gExit;
std::atomic<bool>      gInstalled{false};

ClientLevel* currentLevel() {
    auto client = ll::service::getClientInstance();
    return client ? client->getLevel() : nullptr;
}

/// Hidden from commands, either on the item or (for block items that defer) on its block type.
bool isHiddenInCommands(::Item const& item) {
    switch (item.mIsHiddenInCommands) {
    case ItemCommandVisibility::Hidden:
        return true;
    case ItemCommandVisibility::DeferToBlockType: {
        BlockType const* block = item.mBlockType;
        return block && block->mIsHiddenInCommands;
    }
    default:
        return false;
    }
}

std::vector<std::string> tagsOf(::Item const& item) {
    std::vector<std::string> tags;
    auto const&              itemTags = item.mTags.get();
    tags.reserve(itemTags.size());
    for (auto const& tag : itemTags) {
        std::string_view s = tag.getString();
        if (s.starts_with('#')) s.remove_prefix(1);
        if (s.empty() || std::find(tags.begin(), tags.end(), s) != tags.end()) continue;
        tags.emplace_back(s);
    }
    return tags;
}

/// Translation lookups against one game locale.
class Translator {
public:
    explicit Translator(std::shared_ptr<Localization const> locale) : mLocale(std::move(locale)) {}

    /// Exact lookup; nullopt if the key has no translation.
    [[nodiscard]] std::optional<std::string> lookup(std::string const& key) const {
        if (!mLocale || key.empty()) return std::nullopt;
        std::string out;
        if (!mLocale->get(key, out, kNoParams) || out.empty() || out == key) return std::nullopt;
        return out;
    }

    /// Name for an item description id: tries "<id>.name" (the item/block convention) and "<id>".
    [[nodiscard]] std::optional<std::string> itemName(std::string const& descriptionId) const {
        if (descriptionId.empty()) return std::nullopt;
        if (!descriptionId.ends_with(".name")) {
            if (auto s = lookup(descriptionId + ".name")) return s;
        }
        return lookup(descriptionId);
    }

private:
    static inline std::vector<std::string> const kNoParams{};
    std::shared_ptr<Localization const>          mLocale;
};

/// Fill the English name of a spec from its description id (localized fallback).
void resolveEnglishName(::bei::game::CatalogItemSpec& spec,
                        std::string const&          descriptionId,
                        bool                        isEnglish,
                        Translator const&           english) {
    if (isEnglish) {
        spec.englishName = spec.displayName;
        return;
    }
    if (auto en = english.itemName(descriptionId)) spec.englishName = ::bei::game::stripFormatting(*en);
    else spec.englishName = spec.displayName;
}

} // namespace

// Creative content arrives (or changes) from the server: rebuild once it has been applied.
LL_TYPE_INSTANCE_HOOK(
    BeiCreativeContentHook,
    ll::memory::HookPriority::Normal,
    LegacyClientNetworkHandler,
    &LegacyClientNetworkHandler::$handle,
    void,
    NetworkIdentifier const&     source,
    CreativeContentPacket const& packet
) {
    origin(source, packet);
    ItemCatalog::get().requestRebuild();
}

// The player switched the game language: names must be rebuilt.
LL_TYPE_INSTANCE_HOOK(
    BeiLanguageChangedHook,
    ll::memory::HookPriority::Normal,
    MinecraftGame,
    &MinecraftGame::$onLanguageChanged,
    void,
    std::string const& code,
    bool               languageSystemInitializing
) {
    origin(code, languageSystemInitializing);
    if (!languageSystemInitializing) ItemCatalog::get().requestRebuild();
}

ItemCatalog& ItemCatalog::get() {
    static ItemCatalog instance;
    return instance;
}

ItemCatalog::~ItemCatalog() {
    // Static destruction happens after the game may have torn down its item registry; never
    // run game destructors from here (uninstall()/level exit already cleared the cache).
    for (auto& [key, stack] : mStacks) (void)stack.release();
}

void ItemCatalog::install() {
    auto& bus  = ll::event::EventBus::getInstance();
    gJoin      = bus.emplaceListener<ll::event::ClientJoinLevelEvent>([this](auto&) { requestRebuild(); });
    gExit      = bus.emplaceListener<ll::event::ClientExitLevelEvent>([this](auto&) { requestRebuild(); });
    BeiCreativeContentHook::hook();
    BeiLanguageChangedHook::hook();
    gInstalled = true;
}

void ItemCatalog::uninstall() {
    // Idempotent: when install() never ran (or already uninstalled), only drop
    // the cached stacks; never unhook a hook that is not installed.
    bool expected = true;
    if (!gInstalled.compare_exchange_strong(expected, false)) {
        clear();
        return;
    }
    BeiCreativeContentHook::unhook();
    BeiLanguageChangedHook::unhook();
    auto& bus = ll::event::EventBus::getInstance();
    if (gJoin) bus.removeListener(gJoin);
    if (gExit) bus.removeListener(gExit);
    gJoin.reset();
    gExit.reset();
    clear();
}

void ItemCatalog::requestRebuild() {
    if (!gInstalled.load()) return;
    bool expected = false;
    if (!mRebuildQueued.compare_exchange_strong(expected, true)) return;
    ll::thread::ClientThreadExecutor::getDefault().execute([] {
        auto& catalog = ItemCatalog::get();
        bool  queued  = true;
        if (!catalog.mRebuildQueued.compare_exchange_strong(queued, false) || !gInstalled.load()) return;
        catalog.rebuild();
    });
}

void ItemCatalog::clear() {
    mAssembly = {};
    mStacks.clear();
    mLanguage.clear();
    ++mGeneration;
}

::bei::core::ItemEntry const* ItemCatalog::find(::bei::core::ItemKey const& key) const {
    return ::bei::game::catalogFind(mAssembly, key);
}

::bei::core::ItemEntry const* ItemCatalog::findByNameId(std::string_view id) const {
    return ::bei::game::catalogFindByNameId(mAssembly, id);
}

::bei::core::ItemKey ItemCatalog::keyOf(ItemStackBase const& stack) {
    if (stack.isNull() || !stack.mItem) return {};
    return ::bei::core::ItemKey{stack.getTypeName(), stack.getAuxValue()};
}

std::string ItemCatalog::displayName(::bei::core::ItemKey const& key) {
    // Exact variant first, then the first listed variant of the id, then the raw id.
    if (auto const* entry = ::bei::game::catalogFind(mAssembly, key)) {
        if (!entry->displayName.empty()) return entry->displayName;
        if (!entry->englishName.empty()) return entry->englishName;
    }
    if (auto const* listed = ::bei::game::catalogFindByNameId(mAssembly, key.id)) {
        if (!listed->displayName.empty()) return listed->displayName;
        if (!listed->englishName.empty()) return listed->englishName;
    }
    return key.id;
}

std::unique_ptr<ItemStack> ItemCatalog::makeStack(::bei::core::ItemKey const& key, int count) {
    if (key.empty()) return nullptr;
    count      = std::clamp(count, 1, 255);
    int  aux   = key.isWildcard() || key.aux < 0 ? 0 : key.aux;
    auto stack = std::make_unique<ItemStack>();
    stack->reinit(key.id, count, aux);
    if (aux != 0 && (stack->isNull() || !stack->mItem || !stack->mItem->isValidAuxValue(aux))) {
        // Unknown variant: show the base item rather than nothing.
        stack->reinit(key.id, count, 0);
    }
    if (stack->isNull() || !stack->mItem) return nullptr;
    return stack;
}

void ItemCatalog::rebuild() {
    using Clock    = std::chrono::steady_clock;
    auto start     = Clock::now();

    mRebuildQueued = false;
    clear();
    if (!settings()->beiItemCatalog) return; // Default OFF: keep the catalog empty.
    // Default OFF: keep the catalog empty until the config enables it.
    if (auto const owned = settings(); !owned || !owned->beiItemCatalog) return;
    auto* level = currentLevel();
    if (!level) return;

    ItemRegistryRef       items    = level->getItemRegistry();
    CreativeItemRegistry* registry = items.getCreativeItemRegistry();
    if (!registry) return;

    auto& i18n    = getI18n();
    auto  current = i18n.getCurrentLanguage();
    mLanguage     = current->getFullLanguageCode();
    Translator local{current.get()};
    bool       isEnglish = mLanguage == "en_US";
    Translator english{isEnglish ? std::shared_ptr<Localization const>{current.get()} : i18n.getLocaleFor("en_US")};

    // Creative group names, indexed like CreativeItemRegistry::mCreativeGroups.
    auto const&              groups = registry->mCreativeGroups.get();
    std::vector<std::string> groupNames(groups.size());
    for (std::size_t i = 0; i < groups.size(); ++i) {
        auto const& raw = groups[i].mName.get().getString();
        if (raw.empty()) continue;
        if (auto s = local.lookup(raw)) groupNames[i] = ::bei::game::stripFormatting(*s);
        else if (auto e = english.lookup(raw)) groupNames[i] = ::bei::game::stripFormatting(*e);
    }

    std::vector<::bei::game::CatalogItemSpec> creative;
    std::unordered_set<Item const*>         seenItems;

    // 1. Creative inventory, in order. The first stack per id/aux keeps the creative
    // NBT/block state; duplicate (id, aux) entries are dropped by the assembler.
    for (auto const& entry : registry->mCreativeItems.get()) {
        ItemInstance const& inst = entry.mItemInstance;
        Item const*         item = inst.mItem.get();
        if (inst.isNull() || !item) continue;
        ::bei::core::ItemKey key{inst.getTypeName(), inst.getAuxValue()};
        if (key.empty() || ::bei::game::isHiddenId(key.id)) continue;
        seenItems.insert(item);

        ::bei::game::CatalogItemSpec spec;
        spec.key         = std::move(key);
        spec.displayName = ::bei::game::stripFormatting(inst.getHoverName());
        resolveEnglishName(spec, inst.getDescriptionId(), isEnglish, english);
        std::uint32_t groupIndex = entry.mGroupIndex;
        spec.groupName           = groupIndex < groupNames.size() ? groupNames[groupIndex] : std::string{};
        spec.tags                = tagsOf(*item);

        // Keep the creative variant (with its NBT/block state) as the display stack.
        auto stack                          = std::make_unique<ItemStack>();
        static_cast<ItemStackBase&>(*stack) = inst;
        stack->set(1);
        mStacks.emplace(spec.key, std::move(stack));

        creative.push_back(std::move(spec));
    }

    // 2. Registry items missing from the creative inventory. Aliases map several names to one
    // item; command-hidden items are counted natively, id-based filters live in the assembler.
    std::size_t commandHiddenExtra = 0;
    std::vector<std::pair<std::string, Item const*>> candidates;
    for (auto const& [name, weak] : items.getNameToItemMap()) {
        Item const* item = weak.get();
        if (!item || seenItems.contains(item)) {
            if (item) seenItems.insert(item);
            continue;
        }
        seenItems.insert(item);
        std::string const& id = item->mFullName.get().getString();
        if (id.empty() || ::bei::game::isHiddenId(id)) continue;
        if (isHiddenInCommands(*item)) {
            ++commandHiddenExtra;
            continue;
        }
        candidates.emplace_back(id, item);
    }
    std::sort(candidates.begin(), candidates.end(),
              [](auto const& a, auto const& b) { return a.first < b.first; });

    std::vector<::bei::game::CatalogItemSpec>        extras;
    std::vector<std::pair<::bei::core::ItemKey, std::unique_ptr<ItemStack>>> extraStacks;
    std::size_t                                    untranslatedExtra = 0;
    for (auto const& [id, item] : candidates) {
        auto stack = std::make_unique<ItemStack>();
        stack->reinit(*item, 1, 0);
        if (stack->isNull() || !stack->mItem) {
            ++untranslatedExtra;
            continue;
        }
        // Items without a translation are technical (education-only, placeholders, ...).
        std::string descriptionId = stack->getDescriptionId();
        ::bei::game::CatalogItemSpec spec;
        spec.key.id       = id;
        spec.key.aux      = 0;
        spec.displayName  = ::bei::game::stripFormatting(stack->getHoverName());
        resolveEnglishName(spec, descriptionId, isEnglish, english);
        if (!local.itemName(descriptionId) && !english.itemName(descriptionId)) {
            ++untranslatedExtra;
            continue;
        }
        spec.tags = tagsOf(*item);
        extras.push_back(std::move(spec));
        extraStacks.emplace_back(extras.back().key, std::move(stack));
    }

    auto assembly = ::bei::game::assembleCatalog(creative, extras);
    assembly.hidden += commandHiddenExtra;
    assembly.untranslated += untranslatedExtra;

    // Keep display stacks only for the kept entries.
    for (auto& [key, stack] : extraStacks) {
        if (assembly.index.contains(key)) mStacks.emplace(std::move(key), std::move(stack));
    }

    mAssembly = std::move(assembly);
}

std::string ItemCatalog::status() const {
    return "BeiItemCatalog: " + std::to_string(mAssembly.entries.size()) + " items, language "
         + (mLanguage.empty() ? "(not built)" : mLanguage) + ", generation " + std::to_string(mGeneration);
}

} // namespace praxis::companion::bei
