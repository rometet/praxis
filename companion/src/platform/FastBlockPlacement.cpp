#include "platform/FastBlockPlacement.h"
#include "platform/Native.h"
#include "platform/FlexiblePlacement.h"
#include "core/FastBlockPlacementPolicy.h"
#include "core/Settings.h"
#include "gui/GuiBridge.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/network/Packet.h"
#include "mc/network/LoopbackPacketSender.h"
#include "mc/network/packet/PlayerAuthInputPacket.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/world/actor/player/Inventory.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/gamemode/GameMode.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/item/Item.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/phys/HitResult.h"
#include <Windows.h>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <array>
#include <string>
#include <cstdint>
namespace praxis::companion {
namespace {
std::atomic_bool installed{};
std::atomic_uint accepted{};
std::atomic<std::uint64_t> remoteSuppressionLoggedForWorld{~std::uint64_t{0}};
// Remote trial is deliberately transient. Every world transition disables it.
std::atomic_bool remoteTrialEnabled{},remoteTrialStopped{};
std::atomic<std::uint64_t> observedWorld{},simulationTick{};
std::atomic<std::uint64_t> autoArmedWorld{};
std::atomic<std::uint64_t> remoteStoppedAtTick{};
std::atomic<LocalPlayer*> lastTickPlayer{};
std::mutex remoteMutex;
FastPlacementPendingFence remoteFence{};
std::atomic_uint remoteConsecutiveMisses{};
std::atomic<std::uint64_t> remoteLastMissTick{};
struct PendingTrial {
    BlockPos target{};
    std::string predictedType;
    std::uint64_t firstTick{};
};
std::array<PendingTrial,32> pending{};
std::size_t pendingCount{};
std::atomic_uint remoteNativeTrialCount{};
// Native GameMode clock changes are CLIENT-side evidence only, not BDS ACKs.
std::atomic_uint remoteNativeBuildClockMoved{};
std::atomic_uint remoteNativeDelayReset{};
std::atomic_uint remoteNativeLastBuiltMoves{};
std::atomic_uint remoteNativeAppliedCount{};
std::atomic_uint remoteConsecutiveNoEffect{};
std::atomic_bool remoteNoEffectStopLogged{};
// Exact outgoing sender boundary, NOT server acceptance. The old crashed
// branch hooked both directions at startup. This one is installed only
// from a live LocalPlayer tick after the user opts in while in BDS.
std::atomic_bool wireRequested{},wireHookInstalled{},wireHookFailed{};
std::atomic_uint wireAuthCount{},wireItemUseCount{},wireItemStackRequestCount{};
std::atomic_uint wireBlockActionCount{},wireOtherCount{},wireDuplicateTickCount{};
std::atomic<std::uint64_t> wireLatestClientTick{},wireLatestLocalSimTick{};
std::atomic<ULONGLONG> wireLastReportAt{};

// Same native continuation hook only: read-only, bounded 2s counters.
enum class NativeTrialStage:unsigned {
    Enter=0, Early, Settings, World, Player, Slot, Item, Hit,
    Delay, Target, TickFence, Accelerated, Count
};
constexpr unsigned kTrialStages=static_cast<unsigned>(NativeTrialStage::Count);
std::array<std::atomic_uint,kTrialStages> trialStageCounts{};
std::atomic<ULONGLONG> trialLastDumpAt{};
std::atomic_uint trialLastHitFlags{};
void sampleTrial(NativeTrialStage stage) noexcept {
    if(remoteTrialEnabled.load(std::memory_order_relaxed))
        trialStageCounts[static_cast<unsigned>(stage)].fetch_add(1,std::memory_order_relaxed);
}
void resetTrialCounters() noexcept {
    for(auto& v:trialStageCounts)v.store(0,std::memory_order_relaxed);
    trialLastDumpAt.store(0,std::memory_order_relaxed);
    trialLastHitFlags.store(0,std::memory_order_relaxed);
}
bool remoteNetwork(IClientInstance& client) noexcept {
    return client.isMultiPlayerClient() || client.isInMultiplayerGame();
}
BlockPos adjacentTarget(BlockPos const& support,uchar face) noexcept {
    switch(face) {
    case 0:return {support.x,support.y-1,support.z};
    case 1:return {support.x,support.y+1,support.z};
    case 2:return {support.x,support.y,support.z-1};
    case 3:return {support.x,support.y,support.z+1};
    case 4:return {support.x-1,support.y,support.z};
    case 5:return {support.x+1,support.y,support.z};
    default:return support;
    }
}
void clearTrialLocked() noexcept {
    remoteFence.reset();
    for(auto& item:pending){item.predictedType.clear();item.firstTick=0;}
    pendingCount=0;
}

bool held(int vk) noexcept {return (GetAsyncKeyState(vk)&0x8000)!=0;}
bool focused() noexcept {
    DWORD process{};
    HWND hwnd=GetForegroundWindow();
    return hwnd && GetWindowThreadProcessId(hwnd,&process) && process==GetCurrentProcessId();
}
bool activePlacementModifier() noexcept {
    return flexiblePlacementModifiersHeld() || lholoPlacementOperationBusy();
}
LL_TYPE_INSTANCE_HOOK(FastPlacementOutgoingWireProbe,ll::memory::HookPriority::Normal,
    LoopbackPacketSender,&LoopbackPacketSender::$sendToServer,void,Packet& packet) {
    // Do not execute user code or anything that can transmit packets here.
    // Never inspect handshake / join packets, and always forward exactly once.
    if(wireRequested.load(std::memory_order_acquire)
        && installed.load(std::memory_order_relaxed)
        && runtimeReady.load(std::memory_order_relaxed)
        && inputAllowed.load(std::memory_order_relaxed)) {
        try {
            if(packet.getId()==MinecraftPacketIds::PlayerAuthInputPacket) {
                auto const& auth=static_cast<PlayerAuthInputPacket const&>(packet);
                auto const clientTick=auth.mClientTick.get().mValue;
                if(wireAuthCount.fetch_add(1,std::memory_order_relaxed)>0
                    && clientTick==wireLatestClientTick.load(std::memory_order_relaxed))
                    wireDuplicateTickCount.fetch_add(1,std::memory_order_relaxed);
                wireLatestClientTick.store(clientTick,std::memory_order_relaxed);
                wireLatestLocalSimTick.store(
                    simulationTick.load(std::memory_order_relaxed),
                    std::memory_order_relaxed);
                if(auth.mItemUseTransaction.get())
                    wireItemUseCount.fetch_add(1,std::memory_order_relaxed);
                if(auth.mItemStackRequest.get())
                    wireItemStackRequestCount.fetch_add(1,std::memory_order_relaxed);
                // Inspect only the compact input flag, not a vector payload.
                // This avoids the old experimental receive/send probe's
                // vulnerable nested packet-container dereferences.
                if(auth.mInputData.get().contains(
                    PlayerAuthInputPacketPayload::InputData::PerformBlockActions))
                    wireBlockActionCount.fetch_add(1,std::memory_order_relaxed);
            } else wireOtherCount.fetch_add(1,std::memory_order_relaxed);
        } catch (...) {
            // Never interrupt Minecraft networking because a diagnostic failed.
            wireHookFailed.store(true,std::memory_order_release);
            wireRequested.store(false,std::memory_order_release);
        }
    }
    origin(packet);
}
void reportWireProbe() noexcept {
    if(!wireRequested.load(std::memory_order_acquire))return;
    auto const now=GetTickCount64();
    auto previous=wireLastReportAt.load(std::memory_order_relaxed);
    if(now-previous<2500 || !wireLastReportAt.compare_exchange_strong(previous,now))return;
    char line[335]{};
    std::snprintf(line,sizeof(line),
        "FAST_BLOCK_WIRE senderHook=%u authTicks=%u itemUseTransactions=%u stackRequests=%u blockActions=%u otherPackets=%u duplicateAuthTicks=%u latestAuthTick=%llu latestLocalTick=%llu nativeBuildClockUpdates=%u (NOT server ACK)",
        unsigned(wireHookInstalled.load(std::memory_order_relaxed)),
        wireAuthCount.exchange(0),wireItemUseCount.exchange(0),
        wireItemStackRequestCount.exchange(0),wireBlockActionCount.exchange(0),
        wireOtherCount.exchange(0),wireDuplicateTickCount.exchange(0),
        static_cast<unsigned long long>(wireLatestClientTick.load()),
        static_cast<unsigned long long>(wireLatestLocalSimTick.load()),
        remoteNativeBuildClockMoved.load(std::memory_order_relaxed));
    logGuiInfo(line);
}
void reportTrialGateState(LocalPlayer& player,std::uint64_t tick) noexcept {
    if(!remoteTrialEnabled.load(std::memory_order_relaxed))return;
    auto now=GetTickCount64();
    auto previous=trialLastDumpAt.load(std::memory_order_relaxed);
    if(now-previous<2000)return;
    // One initial baseline after arming; further log lines require physical
    // right click or an actual native hook call. No idle-period log flood.
    if(previous && !held(VK_RBUTTON)
        && !trialStageCounts[0].load(std::memory_order_relaxed))return;
    if(!trialLastDumpAt.compare_exchange_strong(previous,now))return;
    unsigned n[kTrialStages]{};
    for(unsigned i=0;i<kTrialStages;++i)
        n[i]=trialStageCounts[i].exchange(0,std::memory_order_relaxed);
    auto client=ll::service::getClientInstance();
    bool const active=client && remoteNetwork(*client);
    auto const& hit=client?client->getLatestHitResult():HitResult{};
    char line[475]{};
    std::snprintf(line,sizeof(line),
        "FAST_BLOCK_BDS_GATE tick=%llu remote=%u creative=%u RMB=%u hit=%d face=%u hitFlags=0x%02x hook=%u early=%u settings=%u world=%u player=%u slot=%u item=%u hitGate=%u delay=%u target=%u fence=%u accelerated=%u",
        static_cast<unsigned long long>(tick),unsigned(active),
        unsigned(player.isCreative()),unsigned(held(VK_RBUTTON)),
        int(hit.mType),unsigned(hit.mFacing),
        trialLastHitFlags.load(std::memory_order_relaxed),
        n[0],n[1],n[2],n[3],n[4],n[5],n[6],n[7],
        n[8],n[9],n[10],n[11]);
    logGuiInfo(line);
}


LL_TYPE_INSTANCE_HOOK(FastPlacementContinueHook,ll::memory::HookPriority::Normal,
    GameMode,&GameMode::$continueBuildBlock,void,
    BlockPos const& support,uchar face,HandSlot hand,float buildDelayScale) {
    NativeHookLifetime::Lease lease(nativeHookLifetime());
    sampleTrial(NativeTrialStage::Enter);
    auto vanilla=[&] {origin(support,face,hand,buildDelayScale);};
    auto vanillaWithScale=[&](float scale) {origin(support,face,hand,scale);};
    if(!lease.admitted()||!installed.load(std::memory_order_acquire)
        || !runtimeReady.load(std::memory_order_acquire)
        || !inputAllowed.load(std::memory_order_acquire)
        || !focused() || !held(VK_RBUTTON) || held(VK_LBUTTON)
        || guiInputCaptured() || face>=6 || hand!=HandSlot::Mainhand) {
        sampleTrial(NativeTrialStage::Early);
        vanilla();return;
    }
    auto s=settings();
    auto client=ll::service::getClientInstance();
    bool const remote=client && remoteNetwork(*client);
    if(!s || !s->fastBlockPlacement
        || !client || client->getClientInstanceState()!=ClientInstanceState::Playing
        || !client->isInGameInputEnabled()
        || (client->getTopScreenName()!="hud_screen"
            && client->getTopScreenName()!="in_game_play_screen")
        || fastPlacementCompetingBlockRepeat(
            remote,s->on(Feature::FastRightClick),s->fastRightClick.allowBlockPlacement)
        || activePlacementModifier()) {
        sampleTrial(NativeTrialStage::Settings);
        vanilla();return;
    }
    // The old 50ms BDS trial generated ghost blocks. Multiplayer remains
    // vanilla unless a session-local 150ms / 3-native-tick experiment is
    // explicitly armed *after joining this world*. No packet hooks at all.
    if(remote && (!remoteTrialEnabled.load(std::memory_order_acquire)
        || remoteTrialStopped.load(std::memory_order_acquire)
        || observedWorld.load(std::memory_order_acquire)
             !=worldGeneration.load(std::memory_order_acquire))) {
        auto const gen=worldGeneration.load(std::memory_order_acquire);
        auto prev=remoteSuppressionLoggedForWorld.load(std::memory_order_relaxed);
        if(prev!=gen && remoteSuppressionLoggedForWorld.compare_exchange_strong(prev,gen))
            logGuiInfo("FAST_BLOCK_PLACEMENT multiplayer trial not armed yet: ordinary vanilla timing; it auto-arms from the persisted master toggle shortly after join (or right after an OFF/ON toggle)");
        sampleTrial(NativeTrialStage::World);
        vanilla();return;
    }
    auto* player=client->getLocalPlayer();
    if(!player || &mPlayer!=static_cast<Player*>(player)
        || !player->isAlive() || player->isSpectator()
        || (remote && lastTickPlayer.load(std::memory_order_acquire)!=player)) {
        sampleTrial(NativeTrialStage::Player);
        vanilla();return;
    }
    auto slot=player->getSelectedItemSlot();
    if(slot<0||slot>=9){sampleTrial(NativeTrialStage::Slot);vanilla();return;}
    auto const& stack=player->getInventory().getItem(slot);
    bool const empty=stack.isNull()||stack.mCount<=0;
    bool const hasBlock=stack.mBlock!=nullptr;
    bool const planter=!empty && bool(stack.mItem)
        && stack.mItem->isBlockPlanterItem();
    std::string const itemName=empty?std::string{}:stack.getTypeName();
    std::string const blockName=hasBlock
        ?stack.mBlock->getTypeName():std::string{};
    if(!fastPlacementEligibleHeld(
        itemName,blockName,hasBlock,planter,empty)) {
        sampleTrial(NativeTrialStage::Item);
        if(remoteTrialEnabled.load(std::memory_order_relaxed)) {
            static std::atomic<ULONGLONG> lastItemNote{};
            auto const now=GetTickCount64();
            auto earlier=lastItemNote.load(std::memory_order_relaxed);
            if(now-earlier>=2000 && lastItemNote.compare_exchange_strong(earlier,now)) {
                char text[280]{};
                std::snprintf(text,sizeof(text),
                    "FAST_BLOCK_BDS_HELD_REJECT slot=%d count=%u empty=%u mBlock=%u planter=%u item=%.72s block=%.72s (no acceleration)",
                    int(slot),unsigned(stack.mCount),unsigned(empty),
                    unsigned(hasBlock),unsigned(planter),
                    itemName.c_str(),blockName.c_str());
                logGuiInfo(text);
            }
        }
        vanilla();return;
    }
    auto const& region=player->getDimensionBlockSource();
    auto const& block=region.getBlock(support);
    auto const& hit=client->getLatestHitResult();
    bool const supportInteractive=block.getBlockType().isInteractiveBlock();
    bool const modifier=activePlacementModifier();
    if(remoteTrialEnabled.load(std::memory_order_relaxed)) {
        // bit0 creative, bit1 support present, bit2 noninteractive,
        // bit3 tile, bit4 same support position, bit5 face, bit6 no modifier.
        auto bits=unsigned(player->isCreative())
            | (unsigned(!block.isAir())<<1)
            | (unsigned(!supportInteractive)<<2)
            | (unsigned(hit.mType==HitResultType::Tile)<<3)
            | (unsigned(hit.mBlock==support)<<4)
            | (unsigned(hit.mFacing==face)<<5)
            | (unsigned(!modifier)<<6);
        trialLastHitFlags.store(bits,std::memory_order_relaxed);
    }
    auto admitted=fastPlacementAdmitted(FastPlacementAdmission{
        true,true,true,true,player->isCreative(),true,
        !block.isAir(),supportInteractive,modifier,false});
    auto const adjacent=adjacentTarget(support,face);
    // The native GameMode callback's support+face is the authoritative anchor,
    // but 26.60's BuildContext advances mNextBuildPos while the player drags a
    // continuous line. Requiring the *adjacent* cell to be air stopped
    // acceleration after the first block of such a line. Prefer the native
    // next-build cell when it is a nearby loaded cell; otherwise fall back to
    // the adjacent cell. This is read-only native state, never synthetic input.
    auto& buildContext=mBuildContext.get();
    BlockPos target=adjacent;
    if(buildContext.mHasBuildDirection) {
        auto const next=buildContext.mNextBuildPos.get();
        int const distance=std::max({std::abs(next.x-adjacent.x),
            std::abs(next.y-adjacent.y),std::abs(next.z-adjacent.z)});
        if(distance<=2 && region.hasChunksAt(next,0,false)) target=next;
    }
    bool nativeTargetValid = !block.isAir() && !supportInteractive
        && region.hasChunksAt(support,0,false) && region.hasChunksAt(target,0,false)
        && region.getBlock(target).isAir();
    {
        auto const playerPos=player->getPosition();
        double const dx=target.x+0.5-playerPos.x;
        double const dy=target.y+0.5-playerPos.y;
        double const dz=target.z+0.5-playerPos.z;
        double const reachSq=8.0*8.0; // vanilla interaction reach + one cell margin
        if(!(dx*dx+dy*dy+dz*dz<=reachSq)) nativeTargetValid=false;
    }
    if(!admitted || !nativeTargetValid) {
        sampleTrial(NativeTrialStage::Hit);
        vanilla();return;
    }
    // Never transmit an extra packet or call the native placement twice.
    // For the unproven multiplayer trial, reserve a maximum of one shortened
    // continuation every three simulation ticks, for a unique target/face.
    auto& delay=buildingTickDelay.get();
    auto originalDelay=delay;
    auto const cadenceTicks=std::clamp(s->fastBlockPlacementRemoteTicks,3,40);
    auto const trialDelay=std::chrono::milliseconds(remote?cadenceTicks*50:50);
    if(originalDelay<=trialDelay) {sampleTrial(NativeTrialStage::Delay);vanilla();return;}
    std::uint64_t fenceGen{};
    if(remote) {
        auto const gen=worldGeneration.load(std::memory_order_acquire);
        auto const tick=simulationTick.load(std::memory_order_acquire);
        bool permit{};
        {
            std::lock_guard lock(remoteMutex);
            permit=remoteTrialEnabled.load(std::memory_order_relaxed)
                && !remoteTrialStopped.load(std::memory_order_relaxed)
                && observedWorld.load(std::memory_order_relaxed)==gen
                && pendingCount<pending.size()
                && remoteFence.admit(gen,tick,target.x,target.y,target.z,face,cadenceTicks);
        }
        // Never call a native GameMode operation while holding the state lock.
        if(!permit) {sampleTrial(NativeTrialStage::TickFence);vanilla();return;}
        fenceGen=gen;
    }
    sampleTrial(NativeTrialStage::Accelerated);
    // Read the native GameMode state around the ORIGINAL method exactly once.
    // The round-3 experiment only shortened buildingTickDelay and the
    // buildDelayScale argument; the real-device result was
    // nativeBuildClockUpdates=0, so the continuation gate was never entered.
    // Use the gate's own native clock: move mLastBuildTime back by the trial
    // delay so the next native continuation is due, then restore the original
    // clock if the call demonstrably placed nothing. This is the same native
    // field the GameMode itself maintains; no packet, no extra placement call,
    // no reach change and no second invocation.
    auto const beforeBuildClock=mLastBuildTime.get();
    bool const hadLastBuilt=buildContext.mHasLastBuiltPosition;
    auto const beforeLastBuilt=buildContext.mLastBuiltBlockPosition.get();
    float const trialScale=fastPlacementTrialScale(
        static_cast<float>(originalDelay.count()),static_cast<float>(trialDelay.count()));
    delay=trialDelay;
    auto const forcedBuildClock=std::chrono::steady_clock::now()-trialDelay;
    mLastBuildTime.get()=forcedBuildClock;
    try {vanillaWithScale(buildDelayScale*trialScale);}
    catch (...) {
        delay=originalDelay;
        auto const afterException=mLastBuildTime.get();
        if(!fastPlacementNativeClockMoved(beforeBuildClock,forcedBuildClock,afterException))
            mLastBuildTime.get()=beforeBuildClock;
        throw;
    }
    auto const nativeDelayAfter=delay;
    auto const afterBuildClock=mLastBuildTime.get();
    delay=originalDelay;
    bool const nativeClockMoved=fastPlacementNativeClockMoved(
        beforeBuildClock,forcedBuildClock,afterBuildClock);
    bool const lastBuiltMoved=buildContext.mHasLastBuiltPosition
        && (!hadLastBuilt || beforeLastBuilt!=buildContext.mLastBuiltBlockPosition.get());
    bool const destinationOccupied=!region.getBlock(target).isAir();
    bool const nativeEffect=fastPlacementNativeEffectDetailed(
        nativeClockMoved,destinationOccupied,lastBuiltMoved);
    // The callback may only update BuildContext and leave the clock alone. A
    // forced clock must never leak into vanilla ticks: if the native call did
    // not update it, restore the previous value on a no-op and set it to the
    // actual placement time on success (never leave a stale past timestamp).
    switch(fastPlacementClockRestore(nativeClockMoved,nativeEffect)) {
    case FastPlacementClockRestore::PreserveNative:
        break;
    case FastPlacementClockRestore::RestoreOriginal:
        mLastBuildTime.get()=beforeBuildClock;
        break;
    case FastPlacementClockRestore::SetNow:
        mLastBuildTime.get()=std::chrono::steady_clock::now();
        break;
    }
    if(remote) {
        ++remoteNativeTrialCount;
        if(nativeClockMoved)
            ++remoteNativeBuildClockMoved;
        if(lastBuiltMoved) ++remoteNativeLastBuiltMoves;
        if(nativeDelayAfter!=trialDelay)
            ++remoteNativeDelayReset;
        if(nativeEffect) ++remoteNativeAppliedCount;
        if(nativeEffect) {
            std::lock_guard lock(remoteMutex);
            // The observed local placement is *predicted*, not server-confirmed.
            // Store only exact, unsnapped full-cube targets and trip if they revert.
            BlockPos const placedCell=lastBuiltMoved
                ?buildContext.mLastBuiltBlockPosition.get():target;
            auto const& predicted=region.getBlock(placedCell);
            if(!predicted.isAir() && fastPlacementFullCube(predicted.getTypeName())
                && pendingCount<pending.size()) {
                pending[pendingCount++]={placedCell,predicted.getTypeName(),
                    simulationTick.load(std::memory_order_relaxed)};
            }
            remoteConsecutiveNoEffect.store(0,std::memory_order_relaxed);
        } else {
            // No build clock movement and an empty destination: this native
            // attempt was a no-op. Release the reservation so the same
            // support+face can be retried after the cadence floor instead of
            // being fence-rejected for the whole 64-tick pending window. This
            // was the dominant round-3 real-device symptom (fence=93 /
            // accelerated=1).
            auto const misses=remoteConsecutiveNoEffect.fetch_add(1,std::memory_order_acq_rel)+1;
            bool stopNow=misses>=fastPlacementNoEffectStopLimit;
            {
                std::lock_guard lock(remoteMutex);
                remoteFence.release(fenceGen,target.x,target.y,target.z,face);
                if(stopNow) {
                    remoteTrialStopped.store(true,std::memory_order_release);
                    remoteTrialEnabled.store(false,std::memory_order_release);
                    autoArmedWorld.store(fenceGen,std::memory_order_release);
                    remoteStoppedAtTick.store(simulationTick.load(std::memory_order_relaxed),
                        std::memory_order_release);
                    clearTrialLocked();
                }
            }
            if(stopNow && !remoteNoEffectStopLogged.exchange(true,std::memory_order_acq_rel)) {
                char text[430]{};
                std::snprintf(text,sizeof(text),
                    "FAST_BLOCK_NATIVE_NO_EFFECT: %u native continuation attempts changed neither the "
                    "GameMode build clock, the BuildContext last-built position, nor the destination block "
                    "(originalDelayMs=%lld trialDelayMs=%lld); vanilla timing restored for this world. "
                    "No packet was forged. Toggle the master OFF/ON to retry.",
                    misses,static_cast<long long>(originalDelay.count()),
                    static_cast<long long>(trialDelay.count()));
                logGuiInfo(text);
            }
        }
        if(remoteNativeTrialCount.load(std::memory_order_relaxed)%10==1) {
            char line[350]{};
            std::snprintf(line,sizeof(line),
                "FAST_BLOCK_BDS_TRIAL originalDelayMs=%lld trialDelayMs=%lld nativeAfterMs=%lld buildScale=%.3f uniqueNativeCalls=%u nativeApplied=%u nativeBuildClockUpdates=%u nativeLastBuiltMoves=%u nativeDelayOverwrites=%u pendingPredictions=%u (not server ACK)",
                static_cast<long long>(originalDelay.count()),
                static_cast<long long>(trialDelay.count()),
                static_cast<long long>(nativeDelayAfter.count()),trialScale,
                remoteNativeTrialCount.load(std::memory_order_relaxed),
                remoteNativeAppliedCount.load(std::memory_order_relaxed),
                remoteNativeBuildClockMoved.load(std::memory_order_relaxed),
                remoteNativeLastBuiltMoves.load(std::memory_order_relaxed),
                remoteNativeDelayReset.load(std::memory_order_relaxed),
                unsigned([&]{std::lock_guard lock(remoteMutex);return pendingCount;}()));
            logGuiInfo(line);
        }
    } else if(nativeEffect && ++accepted%100==1)
        logGuiInfo("FAST_BLOCK_PLACEMENT offline native build observed (not server ACK)");
}
} // namespace
void installFastBlockPlacement() noexcept {
    if(installed.load(std::memory_order_acquire))return;
    remoteSuppressionLoggedForWorld.store(~std::uint64_t{0},std::memory_order_release);
    if(FastPlacementContinueHook::hook()!=0){
        logGuiInfo("FastBlockPlacement native continuation hook unavailable");
        return;
    }
    installed.store(true,std::memory_order_release);
    remoteTrialEnabled.store(false);
    remoteTrialStopped.store(false);
    remoteConsecutiveNoEffect.store(0);
    remoteNoEffectStopLogged.store(false);
    observedWorld.store(0);
    simulationTick.store(0);
    autoArmedWorld.store(0);
    remoteStoppedAtTick.store(0);
    lastTickPlayer.store(nullptr);
    wireRequested.store(false,std::memory_order_release);
}
void setFastBlockPlacementRemoteTrial(bool enabled) noexcept {
    std::lock_guard lock(remoteMutex);
    clearTrialLocked();
    if(!enabled) {
        remoteTrialEnabled.store(false,std::memory_order_release);
        return;
    }
    // A stored rollback latch does not permanently lock the world; the master
    // OFF/ON path clears it before calling this diagnostic helper.
    if(remoteTrialStopped.load(std::memory_order_relaxed))return;
    resetTrialCounters();
    remoteNativeTrialCount.store(0,std::memory_order_relaxed);
    remoteNativeBuildClockMoved.store(0,std::memory_order_relaxed);
    remoteNativeLastBuiltMoves.store(0,std::memory_order_relaxed);
    remoteNativeDelayReset.store(0,std::memory_order_relaxed);
    remoteNativeAppliedCount.store(0,std::memory_order_relaxed);
    remoteConsecutiveNoEffect.store(0,std::memory_order_relaxed);
    remoteNoEffectStopLogged.store(false,std::memory_order_relaxed);
    remoteStoppedAtTick.store(0,std::memory_order_relaxed);
    remoteTrialEnabled.store(true,std::memory_order_release);
    logGuiInfo("FAST_BLOCK_BDS_TRIAL 150ms / 3 sim tick experiment armed (no server ACK); disable immediately on ghosts");
}
bool fastBlockPlacementRemoteTrial() noexcept {
    return remoteTrialEnabled.load(std::memory_order_acquire);
}
bool fastBlockPlacementRemoteTrialTripped() noexcept {
    return remoteTrialStopped.load(std::memory_order_acquire);
}
bool fastBlockPlacementNativeTimingRejected() noexcept {
    return remoteNoEffectStopLogged.load(std::memory_order_acquire);
}
void resetFastBlockPlacementRemoteSafety() noexcept {
    std::lock_guard lock(remoteMutex);
    remoteTrialEnabled.store(false,std::memory_order_release);
    remoteTrialStopped.store(false,std::memory_order_release);
    autoArmedWorld.store(0,std::memory_order_release);
    remoteStoppedAtTick.store(0,std::memory_order_release);
    remoteConsecutiveMisses.store(0,std::memory_order_relaxed);
    remoteLastMissTick.store(0,std::memory_order_relaxed);
    remoteConsecutiveNoEffect.store(0,std::memory_order_relaxed);
    remoteNoEffectStopLogged.store(false,std::memory_order_relaxed);
    clearTrialLocked();
    logGuiInfo("FAST_BLOCK_PLACEMENT multiplayer session safety reset; acceleration stays off until armed");
}
void setFastBlockPlacementWireProbe(bool enabled) noexcept {
    if(wireHookFailed.load(std::memory_order_acquire))return;
    // The GUI may only request it. Hook installation happens later on the
    // native world tick; never while handling GUI input or joining BDS.
    wireRequested.store(enabled,std::memory_order_release);
    wireLastReportAt.store(0,std::memory_order_relaxed);
    if(enabled) {
        wireAuthCount.store(0);wireItemUseCount.store(0);
        wireItemStackRequestCount.store(0);wireBlockActionCount.store(0);
        wireOtherCount.store(0);wireDuplicateTickCount.store(0);
        logGuiInfo("FAST_BLOCK_WIRE requested read-only outgoing probe after BDS join; no packet modification");
    }
}
bool fastBlockPlacementWireProbe() noexcept {
    return wireRequested.load(std::memory_order_acquire);
}
bool fastBlockPlacementWireProbeInstalled() noexcept {
    return wireHookInstalled.load(std::memory_order_acquire);
}
bool fastBlockPlacementWireProbeFailed() noexcept {
    return wireHookFailed.load(std::memory_order_acquire);
}
void tickFastBlockPlacement(LocalPlayer& player) noexcept {
    if(!installed.load(std::memory_order_acquire))return;
    auto const gen=worldGeneration.load(std::memory_order_acquire);
    auto* prevPlayer=lastTickPlayer.exchange(&player,std::memory_order_acq_rel);
    auto const prev=observedWorld.exchange(gen,std::memory_order_acq_rel);
    if(prev!=gen || prevPlayer!=&player) {
        std::lock_guard lock(remoteMutex);
        remoteTrialEnabled.store(false,std::memory_order_release);
        remoteTrialStopped.store(false,std::memory_order_release);
        wireRequested.store(false,std::memory_order_release);
        simulationTick.store(0,std::memory_order_release);
        autoArmedWorld.store(0,std::memory_order_release);
        remoteStoppedAtTick.store(0,std::memory_order_release);
        remoteConsecutiveNoEffect.store(0,std::memory_order_relaxed);
        remoteNoEffectStopLogged.store(false,std::memory_order_relaxed);
        clearTrialLocked();
        return;
    }
    auto const tick=simulationTick.fetch_add(1,std::memory_order_acq_rel)+1;
    // The ONE outgoing hook is installed only after the player has
    // actually entered BDS and manually opted in to the wire observer.
    if(wireRequested.load(std::memory_order_acquire)) {
        auto client=ll::service::getClientInstance();
        if(!client || client->getLocalPlayer()!=&player
            || client->getClientInstanceState()!=ClientInstanceState::Playing
            || !remoteNetwork(*client) || !inputAllowed.load()) {
            wireRequested.store(false,std::memory_order_release);
        } else {
            // Wait until the GUI has been closed and ordinary HUD gameplay
            // resumes; never patch the sender during menu interaction.
            if(tick>=3 && !guiInputCaptured() && client->isInGameInputEnabled()
                && !wireHookInstalled.load(std::memory_order_acquire)
                && !wireHookFailed.load(std::memory_order_acquire)) {
                if(FastPlacementOutgoingWireProbe::hook()==0) {
                    wireHookInstalled.store(true,std::memory_order_release);
                    logGuiInfo("FAST_BLOCK_WIRE outgoing-only hook installed AFTER BDS join");
                } else {
                    wireHookFailed.store(true,std::memory_order_release);
                    wireRequested.store(false,std::memory_order_release);
                    logGuiInfo("FAST_BLOCK_WIRE hook not available; observer disabled");
                }
            }
            reportWireProbe();
        }
    }
    // The persisted master toggle is the only user-facing enable control.
    // Turning it OFF disarms immediately and clears this world's latch, so a
    // later OFF/ON retry can re-arm without a second hidden opt-in.
    auto s=settings();
    if(!s || !s->fastBlockPlacement) {
        if(remoteTrialEnabled.exchange(false,std::memory_order_acq_rel)) {
            std::lock_guard lock(remoteMutex);
            clearTrialLocked();
        }
        autoArmedWorld.store(0,std::memory_order_release);
        remoteTrialStopped.store(false,std::memory_order_release);
        remoteStoppedAtTick.store(0,std::memory_order_release);
        remoteConsecutiveMisses.store(0,std::memory_order_relaxed);
        return;
    }
    // Master ON: after joining a multiplayer world, arm the same per-target /
    // 3-tick safety fence automatically. An observed rollback still restores
    // vanilla timing immediately, then retries only after a bounded cooldown
    // (or immediately after the user toggles OFF/ON).
    if(tick>=5) {
        auto client=ll::service::getClientInstance();
        bool const remote=client && remoteNetwork(*client);
        auto const stopped=remoteTrialStopped.load(std::memory_order_acquire);
        auto const stoppedAt=remoteStoppedAtTick.load(std::memory_order_acquire);
        if(fastPlacementAutoArmAllowed(true,remote,
                remoteTrialEnabled.load(std::memory_order_acquire),stopped,stoppedAt,
                tick,autoArmedWorld.load(std::memory_order_acquire),gen)) {
            if(client && client->getLocalPlayer()==&player
                && client->getClientInstanceState()==ClientInstanceState::Playing
                && remoteNetwork(*client) && inputAllowed.load()
                && !guiInputCaptured()) {
                auto prevArmed=autoArmedWorld.exchange(gen,std::memory_order_acq_rel);
                if(prevArmed!=gen) {
                    resetTrialCounters();
                    remoteNativeTrialCount.store(0,std::memory_order_relaxed);
                    remoteNativeBuildClockMoved.store(0,std::memory_order_relaxed);
                    remoteNativeDelayReset.store(0,std::memory_order_relaxed);
                    remoteNativeAppliedCount.store(0,std::memory_order_relaxed);
                    remoteConsecutiveNoEffect.store(0,std::memory_order_relaxed);
                    remoteNoEffectStopLogged.store(false,std::memory_order_relaxed);
                    remoteConsecutiveMisses.store(0,std::memory_order_relaxed);
                    remoteTrialStopped.store(false,std::memory_order_release);
                    remoteStoppedAtTick.store(0,std::memory_order_release);
                    remoteTrialEnabled.store(true,std::memory_order_release);
                    logGuiInfo("FAST_BLOCK_BDS_TRIAL armed from the persisted master toggle after world join (3 tick floor, no server ACK)");
                }
            }
        }
    }
    if(!remoteTrialEnabled.load(std::memory_order_acquire))return;
    reportTrialGateState(player,tick);
    try {
        std::lock_guard lock(remoteMutex);
        auto& region=player.getDimensionBlockSource();
        bool tripped=false;
        for(std::size_t i=0;i<pendingCount;) {
            auto& check=pending[i];
            auto const currentType=region.getBlock(check.target).getTypeName();
            auto const elapsed=tick>check.firstTick?tick-check.firstTick:0;
            auto const disposition=fastPlacementPredictionDisposition(
                elapsed,currentType==check.predictedType,region.getBlock(check.target).isAir());
            if(disposition==FastPlacementPredictionDisposition::Pending
                || disposition==FastPlacementPredictionDisposition::Matching) {
                // Matching is only the client prediction, not a server ACK.
                // Keep it for the full bounded window so a later correction
                // cannot be hidden by deleting the pending entry immediately.
                ++i;
                continue;
            }
            if(disposition==FastPlacementPredictionDisposition::Rejected) {
                // Still air after the client prediction window counts once.
                auto const misses=remoteConsecutiveMisses.fetch_add(1,std::memory_order_acq_rel)+1;
                remoteLastMissTick.store(tick,std::memory_order_release);
                if(misses>=3) tripped=true;
            }
            // Rejected, Replaced and Expired all retire this observation.
            // A different non-air block is not blamed on the server.
            pending[i]=std::move(pending[--pendingCount]);
        }
        auto const lastMiss=remoteLastMissTick.load(std::memory_order_acquire);
        if(tripped && !(lastMiss && tick>lastMiss && tick-lastMiss>120)) {
            remoteTrialStopped.store(true,std::memory_order_release);
            remoteTrialEnabled.store(false,std::memory_order_release);
            remoteStoppedAtTick.store(tick,std::memory_order_release);
            // Re-arm may be attempted after the bounded cooldown, or immediately
            // after the user turns the master toggle OFF and ON.
            autoArmedWorld.store(0,std::memory_order_release);
            clearTrialLocked();
            logGuiInfo("FAST_BLOCK_BDS_TRIAL AUTO-STOP: three consecutive placements were not confirmed "
                "(server rejection or prediction miss); vanilla timing restored and a bounded retry is allowed");
            return;
        }
        if(lastMiss && tick>lastMiss && tick-lastMiss>120)
            remoteConsecutiveMisses.store(0,std::memory_order_relaxed);
    } catch(...) {
        std::lock_guard lock(remoteMutex);
        remoteTrialStopped.store(true,std::memory_order_release);
        remoteTrialEnabled.store(false,std::memory_order_release);
        clearTrialLocked();
    }
}
void removeFastBlockPlacement() noexcept {
    installed.store(false,std::memory_order_release);
    remoteTrialEnabled.store(false,std::memory_order_release);
    remoteTrialStopped.store(false,std::memory_order_release);
    autoArmedWorld.store(0,std::memory_order_release);
    remoteStoppedAtTick.store(0,std::memory_order_release);
    wireRequested.store(false,std::memory_order_release);
    lastTickPlayer.store(nullptr,std::memory_order_release);
    {
        std::lock_guard lock(remoteMutex);
        clearTrialLocked();
    }
    remoteSuppressionLoggedForWorld.store(~std::uint64_t{0},std::memory_order_release);

    FastPlacementContinueHook::unhook();
}
} // namespace praxis::companion
