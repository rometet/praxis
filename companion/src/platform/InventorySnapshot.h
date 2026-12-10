#pragma once
#include "core/HandRestockPolicy.h"
#include <string>
#include <utility>
#include <vector>
class ItemStack;
class LocalPlayer;
class ContainerManagerController;
namespace praxis::companion::inventory {
StackValue stackValue(ItemStack const& item);
HandSnapshot handSnapshot(LocalPlayer& player);
bool inventoryFocus(bool gameplay);
// Vanilla stackability observation: assigns StackValue::mergeGroup from the game's
// own ItemStackBase::isStackable verdict (LaminaSort's group id, StackClassifier.cpp).
// Each occupied, stackable slot joins the group of the first slot vanilla stacks it
// with (the representative; groups are assigned in first-member order and are
// meaningful only inside one snapshot). isStackable is directional, so the
// representative is read as the receiver, matching canMergeInto(candidate,
// representative). An unobservable pair leaves every slot at -1 -- the whole
// region stays unobserved rather than half-observed -- and the planner's
// documented key-equality fallback then applies (fail-closed, never wider).
// Unstackable slots (maximum <= 1) never join any group.
void assignVanillaMergeGroups(
    ContainerManagerController const& manager,
    std::vector<std::pair<std::string,int>> const& addresses,
    std::vector<StackValue>& values);
}
