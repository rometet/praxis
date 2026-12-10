#include "platform/InventorySnapshot.h"
#include "core/Settings.h"
#include "gui/GuiBridge.h"
#include "render/ShulkerPreview.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/actor/player/Inventory.h"
#include "mc/world/actor/player/PlayerInventory.h"
#include "mc/world/containers/managers/controllers/ContainerManagerController.h"
#include "mc/world/item/Item.h"
#include "mc/world/item/ItemStackBase.h"
#include "mc/world/item/ItemLockHelper.h"
#include "mc/world/item/ItemLockMode.h"
#include "mc/deps/nbt/CompoundTag.h"
#include "mc/legacy/ActorRuntimeID.h"
#include <Windows.h>
#include <stdexcept>
namespace praxis::companion::inventory {
// Vanilla stackability, observed pairwise on the live region. Only the verdict
// itself is recorded: one group per representative slot, in first-member order.
// Any failed observation (an isStackable call on an unreadable stack, a length
// mismatch, an oversized region) resets the whole region to unobserved instead
// of leaving half of it with a group: the planner's key-equality fallback stays
// exactly as conservative as before, never wider.
void assignVanillaMergeGroups(
    ContainerManagerController const& manager,
    std::vector<std::pair<std::string,int>> const& addresses,
    std::vector<praxis::companion::inventory::StackValue>& values) {
    auto const count=static_cast<int>(values.size());
    if(static_cast<int>(addresses.size())!=count||count>54)throw std::runtime_error("Unobservable merge region");
    for(auto& v:values)v.mergeGroup=-1;
    try {
        std::vector<int> representatives;
        for(int i=0;i<count;++i){
            auto const& value=values[static_cast<std::size_t>(i)];
            if(value.count<=0||value.maximum<=1)continue; // empty or unstackable: never merges
            auto const& raw=manager.getItemStack(addresses[static_cast<std::size_t>(i)].first,
                                                 addresses[static_cast<std::size_t>(i)].second);
            int group=-1;
            for(int r:representatives){
                auto const& rep=manager.getItemStack(addresses[static_cast<std::size_t>(r)].first,
                                                     addresses[static_cast<std::size_t>(r)].second);
                if(rep.isStackable(raw)){group=values[static_cast<std::size_t>(r)].mergeGroup;break;}
            }
            if(group<0){group=static_cast<int>(representatives.size());representatives.push_back(i);}
            values[static_cast<std::size_t>(i)].mergeGroup=group;
        }
    }catch(...){
        // A group read from a pair that later turned out unreadable is not
        // evidence; the snapshot carries no verdict at all in that case.
        for(auto& v:values)v.mergeGroup=-1;
        throw;
    }
}
} // ends the vanilla stackability block's namespace

namespace praxis::companion::inventory {
StackValue stackValue(ItemStack const& item) {
    if(item.isNull()||item.mCount==0)return {};
    if(!item.mItem||!previewItemWithinBudget(item))throw std::runtime_error("Unreadable inventory item");
    StackValue result;
    result.name=item.getTypeName();result.count=item.mCount;result.maximum=item.getMaxStackSize();
    result.id=item.getId();result.category=static_cast<int>(item.mItem->mCreativeCategory);
    result.rarity=static_cast<int>(item.mItem->getRarity(item));
    result.damageable=item.mItem->getMaxDamage()>0;
    result.locked=ItemLockHelper::getItemLockMode(item)!=ItemLockMode::None;
    result.key=std::to_string(item.getId())+":"+std::to_string(item.getAuxValue())+":"+result.name+":";
    if(item.mUserData)result.key+=item.mUserData->toSnbt();
    if(result.key.size()>524288)throw std::runtime_error("Oversized inventory identity");
    return result;
}
HandSnapshot handSnapshot(LocalPlayer& player) {
    HandSnapshot s;s.generation=worldGeneration.load();s.player=player.getRuntimeID().rawID;
    s.dimension=player.getDimensionId();s.selected=player.mInventory?static_cast<int>(player.mInventory->mSelected):-1;
    if(!player.mInventory||player.mInventory->mSelectedContainerId!=ContainerID::Inventory)throw std::runtime_error("No selected inventory");
    std::size_t bytes{};
    for(int slot=0;slot<36;++slot){s.slots[slot]=stackValue(player.getInventory().getItem(slot));bytes+=s.slots[slot].key.size();}
    s.slots[36]=stackValue(player.getOffhandSlot());bytes+=s.slots[36].key.size();
    if(bytes>1048576)throw std::runtime_error("Inventory snapshot budget");
    // Slots 0..35 back the sort/transfer regions, so observe the vanilla verdict
    // for exactly the same raw stacks. The offhand stack cannot be re-fetched by
    // a collection index, so it stays unobserved (-1) and keys fall back.
    try {
        std::vector<int> representatives;
        for(int slot=0;slot<36;++slot){
            auto const& value=s.slots[slot];
            if(value.count<=0||value.maximum<=1)continue;
            auto const& raw=player.getInventory().getItem(slot);
            int group=-1;
            for(int r:representatives)
                if(player.getInventory().getItem(r).isStackable(raw)){group=s.slots[r].mergeGroup;break;}
            if(group<0){group=static_cast<int>(representatives.size());representatives.push_back(slot);}
            s.slots[slot].mergeGroup=group;
        }
    }catch(...){
        for(auto& slot:s.slots)slot.mergeGroup=-1;
        throw;
    }
    return s;
}
bool inventoryFocus(bool gameplay) {
    if(!runtimeReady.load()||guiInputCaptured())return false;
    DWORD process{};auto window=GetForegroundWindow();
    if(!window||!GetWindowThreadProcessId(window,&process)||process!=GetCurrentProcessId())return false;
    auto client=ll::service::getClientInstance();auto player=client?client->getLocalPlayer():nullptr;
    if(!player||!player->isAlive()||player->isCreative()||player->isSpectator())return false;
    if(gameplay)return inputAllowed.load()&&client->isInGameInputEnabled();
    // Container callers must independently prove the current top view,
    // controller type, cursor and text focus on their UI callback.
    return true;
}
}
