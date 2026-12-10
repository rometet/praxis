#include "platform/FastClick.h"
#include "core/FastClickPolicy.h"
#include "core/FastRightItemPolicy.h"
#include "core/Settings.h"
#include "gui/GuiBridge.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/world/actor/player/Inventory.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/gamemode/GameMode.h"
#include "mc/world/gamemode/InteractionResult.h"
#include "mc/world/phys/HitResult.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/item/Item.h"
#include <Windows.h>
#include <atomic>
#include <cstdio>

namespace praxis::companion {
namespace {
FastClickCadence rightCadence;
FastClickCadence leftCadence;
std::uint64_t tickSequence{};
std::atomic_bool fastClickInstalled{};
std::atomic<ULONGLONG> lastSendInputTickAt{};
ULONGLONG lastFastClickTrace{};
void traceAttempt(char const* kind,unsigned attempts) noexcept {
    auto const now=GetTickCount64();
    if(now-lastFastClickTrace<3000)return;
    lastFastClickTrace=now;
    char buf[112]{};
    std::snprintf(buf,sizeof(buf),"FAST_CLICK action=%s repeatBudget=%u (server cooldowns still apply)",
        kind,attempts);
    logGuiInfo(buf);
}
bool physicallyHeld(int vk) noexcept {
    return (GetAsyncKeyState(vk)&0x8000)!=0;
}
bool hasFocus() noexcept {
    DWORD pid{};
    auto hwnd=GetForegroundWindow();
    return hwnd && GetWindowThreadProcessId(hwnd,&pid) && pid==GetCurrentProcessId();
}
bool conflictChord(int key,unsigned modifiers) noexcept {
    if(key<=0 || key>=256 || !physicallyHeld(key))return false;
    const auto now=modifierBits(physicallyHeld(VK_CONTROL),physicallyHeld(VK_SHIFT),
        physicallyHeld(VK_MENU));
    return modifiersMatch(modifiers,now);
}
bool placementModifiersActive(Settings const& s) noexcept {
    if(s.on(Feature::FlexibleBlockPlacement)) {
        auto const& o=s.flexiblePlacement;
        if(conflictChord(o.rotationKey,o.rotationModifiers)
            || conflictChord(o.offsetKey,o.offsetModifiers)
            || conflictChord(o.adjacentKey,o.adjacentModifiers))return true;
    }
    if(s.on(Feature::AccurateBlockPlacement)) {
        auto const& o=s.accuratePlacement;
        if(conflictChord(o.intoKey,o.intoModifiers)
            || conflictChord(o.reverseKey,o.reverseModifiers))return true;
    }
    return false;
}
bool admitted(LocalPlayer const& player,ClientInstance const& client) noexcept {
    auto const screen=client.getTopScreenName();
    if(screen!="hud_screen" && screen!="in_game_play_screen")return false;
    if(!runtimeReady.load(std::memory_order_acquire)
        || !inputAllowed.load(std::memory_order_acquire)
        || guiInputCaptured() || !hasFocus()
        || !client.isInGameInputEnabled() || !player.isAlive()
        || player.isSpectator()) return false;
    return true;
}
}
void resetFastClicks() noexcept {
    rightCadence.reset();leftCadence.reset();
}
void installFastClicks() noexcept {
    tickSequence=0;
    resetFastClicks();
    fastClickInstalled.store(true,std::memory_order_release);
    availableFeatures.fetch_or(
        featureRegistryBit(unsigned(Feature::FastRightClick))
        |featureRegistryBit(unsigned(Feature::FastLeftClick)),std::memory_order_release);
}
void removeFastClicks() noexcept {
    fastClickInstalled.store(false,std::memory_order_release);
    lastSendInputTickAt.store(0,std::memory_order_relaxed);
    availableFeatures.fetch_and(~(featureRegistryBit(unsigned(Feature::FastRightClick))
        |featureRegistryBit(unsigned(Feature::FastLeftClick))),std::memory_order_release);
    resetFastClicks();
}
void tickFastClicks(LocalPlayer& player) noexcept {
    ++tickSequence;
    auto const current=settings();
    auto const generation=worldGeneration.load(std::memory_order_acquire);
    if(!fastClickInstalled.load(std::memory_order_acquire) || !current) {
        resetFastClicks();return;
    }
    auto client=ll::service::getClientInstance();
    if(!client || client->getLocalPlayer()!=&player || !admitted(player,*client)
        || placementModifiersActive(*current)) {
        resetFastClicks();return;
    }
    // Only real physical mouse holds. Do not forge OS events, synthetic button
    // states, or send raw network packets. Vanilla input owns the first click.
    bool const rightHeld=current->on(Feature::FastRightClick)&&physicallyHeld(VK_RBUTTON);
    bool const leftHeld=current->on(Feature::FastLeftClick)&&physicallyHeld(VK_LBUTTON);
    if(!rightHeld){rightCadence.reset();return;}
    auto* mode=player.mGameMode.get();
    if(!mode){resetFastClicks();return;}
    auto const& hit=client->getLatestHitResult();
    bool const blockHit=hit.mType==HitResultType::Tile && hit.mFacing<6;
    auto& region=player.getDimensionBlockSource();
    bool const interactive=blockHit
        && region.getBlock(hit.mBlock).getBlockType().isInteractiveBlock();
    auto const selected=player.getSelectedItemSlot();
    if(selected<0 || selected>=9){resetFastClicks();return;}
    auto& held=const_cast<ItemStack&>(player.getInventory().getItem(selected));
    bool const usable=!held.isNull() && held.mCount>0 && held.mItem;
    bool const blockItem=usable && (bool(held.mBlock)
        || held.mItem->isBlockPlanterItem());
    // Long-press consumption/charge states cannot safely be replayed as clicks.
    // Exclude them rather than cancelling food, bows or other held-use actions.
    bool const longUse=usable && (held.mItem->isFood()
        || held.mItem->getMaxUseDuration(&held)>0);
    bool const creative=player.isCreative();
    // Never alter another placement mode's action. Left mining in survival
    // normally keeps the vanilla hold-to-break stream uninterrupted.
    auto gateCommon=FastClickGate{true,true,true,true,blockHit,blockItem,
        interactive,current->fastRightClick.allowInteractiveBlocks,creative,
        current->fastLeftClick.allowSurvivalBreaking,false,
        current->on(Feature::ToolProtection) && !creative};
    gateCommon.itemUsable=usable;
    gateCommon.airUseAllowed=current->fastRightClick.allowAirUse;
    gateCommon.allowBlockPlacement=current->fastRightClick.allowBlockPlacement;
    gateCommon.longUseAction=longUse;
    auto rightGate=gateCommon;
    // FastBlockPlacement remains the placement owner for block items. This
    // prevents one physical hold from producing two independent build actions;
    // non-block items (experience bottles, bone meal, buckets, ...) are not
    // affected and use their own native item-use path.
    rightGate.placementOwnerBusy=blockItem && current->fastBlockPlacement;
    // Experience bottles are eligible again (the old hardcoded exclusion was
    // the reason a real-device test could never use them). Block items are
    // eligible in multiplayer only through the native GameMode::buildBlock
    // path below; the server still validates reach/items and the client never
    // forges a placement packet.
    rightGate.featureEnabled=rightHeld
        && (!usable || fastRightExtraUseSupported(held.getTypeName()));
    // ToolProtection concerns mining/durability: it must not globally disable
    // ordinary non-block item use such as bone meal or throwable items.
    rightGate.protectedTool=false;
    auto const rightCount=rightCadence.due(generation,tickSequence,
        fastClickAdmitted(FastClickDecision::RepeatRight,rightGate),
        current->fastRightClick.tickInterval,current->fastRightClick.clicksPerTick);
    // Left repeat stays on the post-tick path (tickFastClicksLeft): restarting
    // destroy actions before normalTick would interfere with vanilla's own
    // hold-to-break progress and degrade ordinary mining.
    unsigned const rightUses=fastRightAirUseBurst(blockHit,rightCount);
    if(rightCount && !leftHeld) {
        traceAttempt("right",rightUses);
        auto const firstItemId=held.getId();
        auto const firstItemAux=held.getIdAux();
        // This function now runs immediately BEFORE LocalPlayer::normalTick
        // (see the hook in Native.cpp), so the transaction created here is part
        // of the current tick's PlayerAuthInput packet. Running after
        // normalTick was the round-3/4 root cause: the action component was
        // already serialized, so every extra native use/placement was a
        // client-only no-op.
        for(unsigned i=0;i<rightUses;++i) {
            // Stop immediately when a bucket changes, a stack is depleted,
            // or inventory restock/selected slot changes beneath this action.
            if(player.getSelectedItemSlot()!=selected || held.isNull()
                || held.mCount<=0 || held.getId()!=firstItemId
                || held.getIdAux()!=firstItemAux)break;
            try {
                if(blockHit) {
                    auto const position=hit.mBlock;
                    auto const face=hit.mFacing;
                    auto const& cell=region.getBlock(position);
                    if(cell.isAir() || (cell.getBlockType().isInteractiveBlock()
                        && !current->fastRightClick.allowInteractiveBlocks))break;
                    if(blockItem) {
                        // Native 26.60 placement entry point. GameMode::useItemOn
                        // only predicts locally; buildBlock owns the selected item,
                        // inventory authority and wire serialization, and the BDS
                        // still validates every action independently.
                        if(!mode->buildBlock(position,face,HandSlot::Mainhand,false))break;
                    } else {
                        auto const beforeId=held.getId();
                        auto const beforeAux=held.getIdAux();
                        auto const beforeCount=held.mCount;
                        auto const beforeDamage=held.getDamageValue();
                        auto const relative=Vec3{
                            hit.mPos.x-static_cast<float>(position.x),
                            hit.mPos.y-static_cast<float>(position.y),
                            hit.mPos.z-static_cast<float>(position.z)};
                        auto const result=mode->useItemOn(held,position,face,
                            relative,HandSlot::Mainhand,&cell,true);
                        bool const changed=held.getId()!=beforeId
                            || held.getIdAux()!=beforeAux
                            || held.mCount!=beforeCount
                            || held.getDamageValue()!=beforeDamage;
                        // Throwables such as experience bottles do not use the
                        // clicked block. useItemOn can report success while
                        // changing nothing; in that case use the native air-use
                        // handler once, still inside this tick's transaction.
                        if((!result.mSuccess || !changed)
                            && current->fastRightClick.allowAirUse
                            && held.getId()==firstItemId && held.getIdAux()==firstItemAux
                            && held.mCount>0)
                            (void)mode->useItem(held,HandSlot::Mainhand);
                    }
                } else if(current->fastRightClick.allowAirUse) {
                    (void)mode->useItem(held,HandSlot::Mainhand);
                }
            } catch (...) {break;}
            // One item-use/block-action transaction per packet. This path runs
            // before normalTick, so the action below belongs to the current
            // tick's PlayerAuthInput; further iterations would overwrite it.
            break;
        }
    }
}
void tickFastClicksLeft(LocalPlayer& player) noexcept {
    auto const current=settings();
    auto const generation=worldGeneration.load(std::memory_order_acquire);
    if(!fastClickInstalled.load(std::memory_order_acquire) || !current
        || !current->on(Feature::FastLeftClick)) {
        leftCadence.reset();return;
    }
    auto client=ll::service::getClientInstance();
    if(!client || client->getLocalPlayer()!=&player || !admitted(player,*client)
        || placementModifiersActive(*current)) {
        leftCadence.reset();return;
    }
    if(!physicallyHeld(VK_LBUTTON) || physicallyHeld(VK_RBUTTON)) {
        leftCadence.reset();return;
    }
    auto* mode=player.mGameMode.get();
    if(!mode){leftCadence.reset();return;}
    auto const& hit=client->getLatestHitResult();
    bool const blockHit=hit.mType==HitResultType::Tile && hit.mFacing<6;
    auto& region=player.getDimensionBlockSource();
    bool const creative=player.isCreative();
    // Left mining keeps vanilla's hold-to-break stream: this path only adds
    // the user's explicit extra attempts after the tick, never before it.
    FastClickGate gate{};
    gate.featureEnabled=true;gate.gameplay=true;gate.focused=true;gate.held=true;
    gate.blockHit=blockHit;gate.creative=creative;
    gate.allowSurvival=current->fastLeftClick.allowSurvivalBreaking;
    gate.protectedTool=current->on(Feature::ToolProtection) && !creative;
    auto const count=leftCadence.due(generation,tickSequence,
        fastClickAdmitted(FastClickDecision::RepeatLeft,gate),
        current->fastLeftClick.tickInterval,current->fastLeftClick.clicksPerTick);
    if(!count)return;
    traceAttempt("left",count);
    auto const position=hit.mBlock;
    auto const face=hit.mFacing;
    for(unsigned i=0;i<count;++i) {
        if(region.getBlock(position).isAir())break;
        bool destroyed{};
        try {
            if(creative) {
                (void)mode->startDestroyBlock(position,face,destroyed);
            } else {
                // Experimental opt-in only. For survival default behavior is
                // normal uninterrupted mining, never forced restarts.
                (void)mode->continueDestroyBlock(position,face,player.getPosition(),destroyed);
            }
        } catch (...) {break;}
        if(destroyed)break;
    }
}
void tickFastClicksBeforeSendInput(LocalPlayer& player) noexcept {
    // sendInput is normally once per client tick. Guard against a second call
    // in the same tick (resend/teleport paths) so one transaction is not
    // replayed twice from the same physical hold.
    auto const now=GetTickCount64();
    auto previous=lastSendInputTickAt.load(std::memory_order_relaxed);
    if(previous && now>=previous && now-previous<10)return;
    if(!lastSendInputTickAt.compare_exchange_strong(previous,now,std::memory_order_acq_rel))
        return;
    tickFastClicks(player);
}
} // namespace praxis::companion
