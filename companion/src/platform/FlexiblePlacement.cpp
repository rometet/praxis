#include "platform/FlexiblePlacement.h"
#include "platform/Native.h"
#include "core/FlexiblePlacementPolicy.h"
#include "core/StandalonePlacementDeliveryPolicy.h"
#include "core/FlexibleOverlayCameraGeometry.h"
#include "core/AccuratePlacementPolicy.h"
#include "core/FlexibleStairPlacementPolicy.h"
#include "core/FlexiblePlacementClickFence.h"
#include "core/HotkeyPolicy.h"
#include "core/Settings.h"
#include "gui/GuiBridge.h"
#include "platform/LholoFlexiblePlacementAbi.h"
#include "platform/HandRestock.h"
#include "platform/InventoryRequest.h"

#include "ll/api/memory/Hook.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/SupplementaryFieldAutoGenerationMode.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/client/renderer/game/LevelRenderer.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/core_graphics/TextureSetLayerType.h"
#include "mc/deps/minecraft_renderer/framebuilder/dragon/RenderMetadata.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/Mesh.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/deps/minecraft_renderer/resources/ServerTexture.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/actor/player/Inventory.h"
#include "mc/world/gamemode/GameMode.h"
#include "mc/entity/components/PackedItemUseLegacyInventoryTransaction.h"
#include "mc/network/LoopbackPacketSender.h"
#include "mc/network/packet/InventoryTransactionPacketPayload.h"
#include "mc/network/packet/LegacySetSlot.h"
#include "mc/network/packet/PlayerAuthInputPacket.h"
#include "mc/world/inventory/transaction/ComplexInventoryTransaction.h"
#include "mc/world/inventory/transaction/InventoryAction.h"
#include "mc/world/inventory/transaction/InventoryTransactionItemGroup.h"
#include "mc/world/inventory/transaction/ItemUseInventoryTransaction.h"
#include "mc/world/gamemode/InteractionResult.h"
#include "mc/world/item/HandSlot.h"
#include "mc/world/item/ItemStack.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/block/BlockProperty.h"
#include "mc/world/level/block/states/BuiltInBlockStates.h"
#include "mc/world/Direction.h"
#include "mc/world/phys/HitResult.h"
#include "mc/deps/nbt/CompoundTag.h"
#include "mc/deps/nbt/ByteTag.h"
#include "mc/deps/nbt/IntTag.h"
#include "mc/deps/nbt/StringTag.h"
#include "mc/deps/nbt/Tag.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <mutex>
#include <memory>
#include <optional>
#include <utility>
#include <variant>
#include <vector>
#include <thread>
#include <type_traits>

namespace praxis::companion {
namespace {

struct LiveOverlay {
    FlexiblePlacementPlan plan{};
    FlexibleUV uv{};
    FlexibleHorizontal playerFacing{FlexibleHorizontal::South};
    unsigned long long generation{};
    FlexibleAdmissionReason admissionReason{FlexibleAdmissionReason::Accepted};
    bool valid{};
};

std::mutex placementMutex;
FlexibleInputLatch placementLatch;
FlexiblePlacementClickFence flexibleClickFence;
LiveOverlay liveOverlay;
std::atomic_bool hookInstalled{};
std::atomic_bool lholoNoticeShown{};
std::atomic_bool lholoAbiNoticeShown{};
std::atomic<ULONGLONG> lastAdmissionNotice{};
std::atomic<std::uint64_t> flexibleExternalEpoch{1};
std::atomic_bool flexibleExternalPending{};
constexpr std::uint64_t flexibleExternalOwnerToken = 0x505241584953464Cull;

bool gameHasFocus() noexcept {
    DWORD process{};
    auto window = GetForegroundWindow();
    return window && GetWindowThreadProcessId(window, &process) && process == GetCurrentProcessId();
}

bool keyDown(int key) noexcept {
    return key > 0 && key < 256 && (GetAsyncKeyState(key) & 0x8000) != 0;
}

unsigned currentModifiers() noexcept {
    return modifierBits(keyDown(VK_CONTROL), keyDown(VK_SHIFT), keyDown(VK_MENU));
}

bool chordDown(int key, unsigned modifiers) noexcept {
    return keyDown(key) && modifiersMatch(modifiers, currentModifiers());
}

unsigned heldAccurateActions(Settings const& s) noexcept {
    if (!s.on(Feature::AccurateBlockPlacement)) return 0;
    auto const& o=s.accuratePlacement;
    return (chordDown(o.intoKey,o.intoModifiers)?1u:0u)
        |(chordDown(o.reverseKey,o.reverseModifiers)?2u:0u);
}

unsigned heldModes(Settings const& settings) noexcept {
    auto const& options = settings.flexiblePlacement;
    unsigned modes{};
    if (chordDown(options.rotationKey, options.rotationModifiers)) modes |= FlexibleRotation;
    if (chordDown(options.offsetKey, options.offsetModifiers)) modes |= FlexibleOffset;
    if (chordDown(options.adjacentKey, options.adjacentModifiers)) modes |= FlexibleAdjacent;
    return modes;
}

struct LholoModuleLease {
    HMODULE module{};
    LholoModuleLease() noexcept {
        if (!GetModuleHandleExW(0, L"LHolo.dll", &module))
            GetModuleHandleExW(0, L"lholo.dll", &module);
    }
    ~LholoModuleLease() { if (module) FreeLibrary(module); }
    LholoModuleLease(LholoModuleLease const&) = delete;
    LholoModuleLease& operator=(LholoModuleLease const&) = delete;
};

using LholoStatusV2Fn = lholo_abi::FlexiblePlacementStatusV2(__cdecl*)();
using LholoQueueV2Fn = std::uint32_t(__cdecl*)(lholo_abi::FlexiblePlacementRequestV2);
using LholoCancelV2Fn = std::uint32_t(__cdecl*)(std::uint64_t, std::uint64_t);

enum class LholoPlacementState : std::uint8_t { Absent, Idle, Owned, ExternalPending, AbiUnavailable };

LholoStatusV2Fn lholoStatusFn(HMODULE module) noexcept {
    return module ? reinterpret_cast<LholoStatusV2Fn>(GetProcAddress(
        module, "lholo_flexible_placement_v2_get_status")) : nullptr;
}

LholoQueueV2Fn lholoQueueFn(HMODULE module) noexcept {
    return module ? reinterpret_cast<LholoQueueV2Fn>(GetProcAddress(
        module, "lholo_flexible_placement_v2_queue")) : nullptr;
}

LholoPlacementState lholoPlacementState() noexcept {
    LholoModuleLease lease;
    if (!lease.module) return LholoPlacementState::Absent;
    auto const status = lholoStatusFn(lease.module);
    if (!status) return LholoPlacementState::AbiUnavailable;
    auto const state = status();
    if (lholo_abi::statusRequiresFailClosed(state)) return LholoPlacementState::AbiUnavailable;
    if (lholo_abi::statusReportsOwnership(state)) return LholoPlacementState::Owned;
    if (state.ownerToken != 0) {
        return state.ownerToken == flexibleExternalOwnerToken
            && state.ownerEpoch == flexibleExternalEpoch.load(std::memory_order_acquire)
            ? LholoPlacementState::ExternalPending : LholoPlacementState::Owned;
    }
    return LholoPlacementState::Idle;
}

void lholoAbiNotice() noexcept {
    if (!lholoAbiNoticeShown.exchange(true))
        logGuiInfo("FlexiblePlacement: LHolo placement ABI is unavailable; update LHolo for safe coexistence");
}

bool useAllowed() noexcept {
    return runtimeReady.load(std::memory_order_acquire)
        && inputAllowed.load(std::memory_order_acquire) && gameHasFocus() && !guiInputCaptured();
}

std::optional<FlexibleUV> absoluteHitUV(BlockPos const& pos, Vec3 const& hit,
    FlexibleFace face, FlexibleHorizontal playerFacing) noexcept {
    return flexibleUVFromAbsoluteHitForFacing(
        {pos.x, pos.y, pos.z}, {hit.x, hit.y, hit.z}, face, playerFacing);
}

std::optional<FlexibleUV> physicalAbsoluteHitUV(BlockPos const& pos, Vec3 const& hit,
    FlexibleFace face) noexcept {
    return flexibleUVFromAbsoluteHit(
        {pos.x, pos.y, pos.z}, {hit.x, hit.y, hit.z}, face);
}

std::optional<FlexibleUV> relativeHitUV(Vec3 const& hit, FlexibleFace face) noexcept {
    return flexibleUVFromRelativeHit({hit.x, hit.y, hit.z}, face);
}

std::optional<FlexibleUV> selectionHitUV(Vec3 const& hit, FlexibleFace face,
    FlexibleHorizontal playerFacing) noexcept {
    return flexibleUVFromRelativeHitForFacing({hit.x, hit.y, hit.z}, face, playerFacing);
}

FlexibleCell cellOf(BlockPos const& pos) noexcept { return {pos.x, pos.y, pos.z}; }
BlockPos blockPosOf(FlexibleCell cell) noexcept { return BlockPos{cell.x, cell.y, cell.z}; }

bool blockItem(ItemStack const& item) noexcept {
    return !item.isNull() && item.mCount != 0 && item.mBlock != nullptr;
}

void admissionNotice(FlexibleAdmissionReason reason) noexcept {
    char const* message = nullptr;
    switch (reason) {
    case FlexibleAdmissionReason::DestinationOccupied: message = "FlexiblePlacement: destination occupied"; break;
    case FlexibleAdmissionReason::MissingSupport: message = "FlexiblePlacement: no supporting block"; break;
    case FlexibleAdmissionReason::OutOfReach: message = "FlexiblePlacement: destination out of reach"; break;
    case FlexibleAdmissionReason::NotBlockItem: message = "FlexiblePlacement: held item is not a block"; break;
    case FlexibleAdmissionReason::InteractiveTarget: message = "FlexiblePlacement: interactive target left unchanged"; break;
    case FlexibleAdmissionReason::CompetingPlacement: message = "FlexiblePlacement: another placement owner is active"; break;
    case FlexibleAdmissionReason::PlacementAbiUnavailable: message = "FlexiblePlacement: compatible LHolo placement ABI is unavailable"; break;
    case FlexibleAdmissionReason::NativeUnsupported: message = "FlexiblePlacement: rotation delivery is unsupported for this action"; break;
    case FlexibleAdmissionReason::RepeatSuppressed: message = "FlexiblePlacement: repeated transformed input suppressed"; break;
    default: break;
    }
    if (!message) return;
    auto const now = GetTickCount64();
    auto previous = lastAdmissionNotice.load(std::memory_order_relaxed);
    while (now >= previous && now - previous >= 750
        && !lastAdmissionNotice.compare_exchange_weak(previous, now, std::memory_order_relaxed)) {}
    if (now >= previous && now - previous >= 750) logGuiInfo(message);
}

bool withinReach(LocalPlayer const& player, Vec3 const& hit) noexcept {
    auto eye = player.getEyePos();
    auto const dx = hit.x - eye.x, dy = hit.y - eye.y, dz = hit.z - eye.z;
    auto const pickRange = player.getPickRange();
    return std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz)
        && std::isfinite(pickRange) && pickRange > 0.0f
        && dx * dx + dy * dy + dz * dz <= pickRange * pickRange;
}

bool stairBlockItem(ItemStack const& item) noexcept {
    return blockItem(item)
        && (static_cast<std::uint64_t>(item.mBlock->getBlockType().mProperties)
            & static_cast<std::uint64_t>(BlockProperty::Stair)) != 0;
}

bool supportlessBlockAllowed(ItemStack const& item) noexcept {
    return item.mBlock && item.mBlock->getBlockType().mIsOpaqueFullBlock
        && !item.mBlock->getBlockType().isSlabBlock();
}

struct FlexibleDispatchGeometry {
    FlexibleCell requestSupport{};
    bool airTarget{};
    FlexibleHitPoint worldHit{};
};

FlexibleDispatchGeometry dispatchGeometry(
    FlexiblePlacementPlan const& plan, FlexibleUV rawUv, Block const& supportBlock) noexcept {
    auto const airTarget = supportBlock.isAir();
    auto const requestSupport = airTarget ? plan.destination : plan.useSupport;
    return {requestSupport, airTarget,
        flexibleWorldHit(requestSupport, plan.placementFace, rawUv)};
}

std::optional<FlexiblePlacementPlan> livePlan(LocalPlayer& player, unsigned modes) {
    if (!modes || !useAllowed()) return std::nullopt;
    auto client = ll::service::getClientInstance();
    if (!client || client->getLocalPlayer() != &player) return std::nullopt;
    auto const& hit = client->getLatestHitResult();
    if (hit.mType != HitResultType::Tile || hit.mFacing >= 6) return std::nullopt;
    auto const face = static_cast<FlexibleFace>(hit.mFacing);
    auto const facing = horizontalFacingFromYaw(player.getRotation().y);
    auto uv = absoluteHitUV(hit.mBlock, hit.mPos, face, facing);
    if (!uv) return std::nullopt;
    auto const slot = player.getSelectedItemSlot();
    if (slot < 0 || slot >= 9) return std::nullopt;
    auto const& held = player.getInventory().getItem(slot);
    auto plan = planFlexiblePlacementForItem(
        cellOf(hit.mBlock), face, *uv, modes, facing, stairBlockItem(held));
    return plan.valid ? std::optional<FlexiblePlacementPlan>{plan} : std::nullopt;
}

void clearOverlayLocked() noexcept { liveOverlay = {}; }

InteractionResult safeFlexibleFailure() noexcept { return InteractionResult{false, false}; }


// Standalone fallback, adapted from LHolo e226d71
// src/place/PlacementRotationDelivery.cpp (GPL-3.0). Use the same SDK
// transaction representation and existing native AuthInput delivery protocol.
// LHolo, when installed, keeps its previously established ownership path.
// A forwarded request is NOT evidence that a server accepted placement.
struct StandalonePending {
    LocalPlayer* player{};
    std::thread::id thread{};
    std::uint64_t epoch{},expires{};
    lholo_abi::FlexiblePlacementRequestV2 request{};
    FlexibleCell destination{};
    ItemStack item;
    unsigned modes{},accurateActions{};
    bool accurate{};
    std::unique_ptr<InventoryTransactionPacketPayload> payload;
    StandaloneRotationWarmup warmup{};
};
std::mutex standaloneMutex;
std::optional<StandalonePending> standalonePending;
std::atomic<std::uint64_t> standaloneEpoch{1};
std::atomic_bool standaloneInFlight{};
std::atomic_bool standaloneHookReady{};

void cancelStandalone() noexcept {
    standaloneEpoch.fetch_add(1,std::memory_order_acq_rel);
    std::lock_guard lock(standaloneMutex);
    standalonePending.reset();
}
bool standaloneBusy() noexcept {
    std::lock_guard lock(standaloneMutex);
    if(standalonePending && GetTickCount64()>=standalonePending->expires)standalonePending.reset();
    return standalonePending.has_value()||standaloneInFlight.load(std::memory_order_acquire);
}
bool standaloneLive(StandalonePending const& p,IClientInstance& client) {
    auto const& r=p.request;
    auto const holoState=lholoPlacementState();
    // Accurate placement owns its delivery even when LHolo is loaded and idle:
    // LHolo only blocks when it already has an operation in flight. Flexible
    // R/G/H keeps the established LHolo ownership route.
    bool const holoBlocks=holoState!=LholoPlacementState::Absent
        && !(p.accurate&&(holoState==LholoPlacementState::Idle
            ||holoState==LholoPlacementState::AbiUnavailable));
    if(GetTickCount64()>=p.expires||p.epoch!=standaloneEpoch.load(std::memory_order_acquire)
        ||r.worldGeneration!=worldGeneration.load(std::memory_order_acquire)
        ||client.getLocalPlayer()!=p.player||!client.isInGameInputEnabled()||!useAllowed()
        ||holoBlocks
        ||handRestockPlacementBusy()||inventory::requestPathBusy())return false;
    auto current=settings();
    if(!current)return false;
    auto const modes=current->on(Feature::FlexibleBlockPlacement)?heldModes(*current):0u;
    auto const actions=heldAccurateActions(*current);
    // Completion is intentionally independent of the modifier still being
    // held: a short tap of I/O must not lose the queued placement. The world,
    // player, slot, stack and target checks below still cancel stale work.
    (void)modes; (void)actions;
    auto& player=*p.player;
    if(player.getSelectedItemSlot()!=r.selectedSlot||static_cast<int>(player.getDimensionId())!=r.dimension)return false;
    auto const& item=player.getInventory().getItem(r.selectedSlot);
    if(!blockItem(item)||item.getId()!=r.itemId||item.getIdAux()!=r.itemAux
        ||static_cast<unsigned>(item.mCount)!=r.itemCount
        ||!(item.mNetIdVariant.get()==p.item.mNetIdVariant.get()))return false;
    auto& region=player.getDimensionBlockSource();
    auto const& dest=region.getBlock(blockPosOf(p.destination));
    if(!dest.isAir())return false;
    auto const support=BlockPos{r.supportX,r.supportY,r.supportZ};
    auto const& target=region.getBlock(support);
    auto const air=bool(r.flags&lholo_abi::RequestAirTarget);
    auto const expected=checkedFlexibleOffset(cellOf(support),flexibleNormal(static_cast<FlexibleFace>(r.face)));
    if(!air&&(!expected||*expected!=p.destination))return false;
    auto const pickRange=player.getPickRange();
    if(!std::isfinite(r.maxPickRange)||!std::isfinite(pickRange)
        ||r.maxPickRange<=0.f||r.maxPickRange>pickRange+0.001f)return false;
    if(target.mNetworkId!=r.targetBlockId
        ||(air?(!target.isAir()||cellOf(support)!=p.destination||!supportlessBlockAllowed(item))
               :(target.isAir()||target.getBlockType().isInteractiveBlock())))return false;
    return withinReach(player,{float(r.supportX)+r.relativeHitX,float(r.supportY)+r.relativeHitY,float(r.supportZ)+r.relativeHitZ});
}
bool queueStandalonePlacement(ItemStack const& item,FlexiblePlacementPlan const& plan,
    lholo_abi::FlexiblePlacementRequestV2 const& r,LocalPlayer const& local,bool accurate) {
    if(!standaloneHookReady.load(std::memory_order_acquire)||standaloneBusy()
        ||r.face>=6||r.selectedSlot<0||r.selectedSlot>=9
        ||!validFlexibleCell({r.supportX,r.supportY,r.supportZ})||!validFlexibleCell(plan.destination)
        ||!std::isfinite(r.pitch)||std::fabs(r.pitch)>90.f||!std::isfinite(r.yaw))return false;
    auto client=ll::service::getClientInstance();
    auto* player=client?client->getLocalPlayer():nullptr;
    auto current=settings();
    if(!player||player!=&local||!current)return false;
    auto tx=ComplexInventoryTransaction::fromType(
        ComplexInventoryTransaction::Type::ItemUseTransaction,InventoryTransaction{});
    if(!tx)return false;
    auto& transaction=static_cast<ItemUseInventoryTransaction&>(*tx);
    transaction.mType=ComplexInventoryTransaction::Type::ItemUseTransaction;
    transaction.mActionType=ItemUseInventoryTransaction::ActionType::Place;
    transaction.mTriggerType=ItemUseInventoryTransaction::TriggerType::PlayerInput;
    transaction.mPos=BlockPos{r.supportX,r.supportY,r.supportZ};
    transaction.mFace=static_cast<uchar>(r.face);
    transaction.mSlot=r.selectedSlot;
    transaction.mHand=HandSlot::Mainhand;
    transaction.mFromPos=player->getPosition();
    transaction.mClickPos=Vec3{r.relativeHitX,r.relativeHitY,r.relativeHitZ};
    transaction.mClientPredictedResult=ItemUseInventoryTransaction::PredictedResult::Success;
    transaction.mClientCooldownState=ItemUseInventoryTransaction::ClientCooldownState::Off;
    transaction.mTargetBlockId=r.targetBlockId;
    transaction.setSelectedItem(item);
    transaction.mItem.get().mIncludeNetIds=true;
    StandalonePending p{player,std::this_thread::get_id(),standaloneEpoch.load(std::memory_order_acquire),
        GetTickCount64()+500,r,plan.destination,item,
        current->on(Feature::FlexibleBlockPlacement)?heldModes(*current):0u,heldAccurateActions(*current),
        accurate,
        std::make_unique<InventoryTransactionPacketPayload>(std::move(tx),true)};
    if(!standaloneLive(p,*client))return false;
    std::lock_guard lock(standaloneMutex);
    if(standalonePending||standaloneInFlight.load(std::memory_order_acquire)
        ||p.epoch!=standaloneEpoch.load(std::memory_order_acquire))return false;
    standalonePending.emplace(std::move(p));
    return true;
}
struct ScopedStandaloneRotation {
    PlayerAuthInputPacket& input;
    Vec2 rot,interact,move,analog,raw;
    Vec3 camera;
    float head;
    ScopedStandaloneRotation(PlayerAuthInputPacket& p,float pitch,float yaw)
        :input(p),rot(p.mRot.get()),interact(p.mInteractRotation.get()),move(p.mMove.get()),
        analog(p.mAnalogMoveVector.get()),raw(p.mRawMoveVector.get()),
        camera(p.mCameraOrientation.get()),head(p.mYHeadRot) {
        auto remap=[&](Vec2 v){auto r=preserveStandaloneWorldMove(v.x,v.y,rot.y,yaw);return Vec2{r.x,r.y};};
        p.mMove.get()=remap(move);p.mAnalogMoveVector.get()=remap(analog);p.mRawMoveVector.get()=remap(raw);
        p.mRot.get()={pitch,yaw};p.mInteractRotation.get()={pitch,yaw};p.mYHeadRot=yaw;
        float pr=pitch*0.01745329251994329577f,yr=yaw*0.01745329251994329577f;
        p.mCameraOrientation.get()={-std::sin(yr)*std::cos(pr),-std::sin(pr),std::cos(yr)*std::cos(pr)};
    }
    ~ScopedStandaloneRotation() noexcept {
        input.mRot.get()=rot;input.mInteractRotation.get()=interact;input.mYHeadRot=head;
        input.mCameraOrientation.get()=camera;input.mMove.get()=move;
        input.mAnalogMoveVector.get()=analog;input.mRawMoveVector.get()=raw;
    }
    ScopedStandaloneRotation(ScopedStandaloneRotation const&)=delete;
};
struct ScopedStandaloneUse {
    PlayerAuthInputPacket& input;
    decltype(std::declval<PlayerAuthInputPacket&>().mInputData.get()) flagsRef;
    // get() is a reference; copy the flags explicitly.
    std::remove_cvref_t<decltype(flagsRef)> flags;
    Vec2 interact;
    explicit ScopedStandaloneUse(PlayerAuthInputPacket& p):input(p),flagsRef(p.mInputData.get()),flags(flagsRef),interact(p.mInteractRotation.get()){}
    ~ScopedStandaloneUse() noexcept {input.mItemUseTransaction.reset();flagsRef=flags;input.mInteractRotation.get()=interact;}
};
LL_TYPE_INSTANCE_HOOK(StandalonePlacementAuthInput,ll::memory::HookPriority::Normal,
    LoopbackPacketSender,&LoopbackPacketSender::$sendToServer,void,Packet& packet) {
    NativeHookLifetime::Lease lease(nativeHookLifetime());
    if(!lease.admitted()||!standaloneHookReady.load(std::memory_order_acquire)
        ||packet.getId()!=MinecraftPacketIds::PlayerAuthInputPacket||!standaloneBusy()){origin(packet);return;}
    auto client=ll::service::getClientInstance();
    if(!client||&client->getPacketSender()!=static_cast<PacketSender*>(this)){origin(packet);return;}
    auto& input=static_cast<PlayerAuthInputPacket&>(packet);
    using Input=PlayerAuthInputPacketPayload::InputData;
    bool const nativeBusy=input.mItemUseTransaction.get()||input.mItemStackRequest.get()
        ||input.mInputData.get().contains(Input::PerformItemInteraction)
        ||input.mInputData.get().contains(Input::PerformItemStackRequest)
        ||input.mInputData.get().contains(Input::PerformBlockActions);
    std::optional<StandalonePending> p;
    {
        std::lock_guard lock(standaloneMutex);
        if(standalonePending&&GetTickCount64()>=standalonePending->expires)standalonePending.reset();
        if(standalonePending&&nativeBusy)standalonePending->warmup.reset();
        if(!nativeBusy&&standalonePending&&standalonePending->thread==std::this_thread::get_id()){
            p=std::move(standalonePending);standalonePending.reset();
            standaloneInFlight.store(true,std::memory_order_release);
        }
    }
    if(!p){origin(packet);return;}
    struct FlightGuard{~FlightGuard(){standaloneInFlight.store(false,std::memory_order_release);}} flight;
    bool valid=false;
    try{valid=standaloneLive(*p,*client);}catch(...){}
    if(!valid){origin(packet);return;}
    auto const& r=p->request;
    auto const sync=bool(r.flags&lholo_abi::RequestRotationSync);
    auto tick=static_cast<std::uint64_t>(input.mClientTick.get().mValue);
    if(sync&&!p->warmup.fresh(tick)){
        {std::lock_guard lock(standaloneMutex);
        if(!standalonePending&&p->epoch==standaloneEpoch.load(std::memory_order_acquire))standalonePending=std::move(p);}
        origin(packet);return;
    }
    std::optional<ScopedStandaloneRotation> rotation;
    if(sync)rotation.emplace(input,r.pitch,r.yaw);
    if(sync&&!p->warmup.ready(tick)){
        // Restore fields on exit, even if forwarding throws. Never retry
        // a forwarding call whose outcome is ambiguous.
        origin(packet);
        p->warmup.forwardedPrime(tick);
        std::lock_guard lock(standaloneMutex);
        if(!standalonePending&&GetTickCount64()<p->expires
            &&p->epoch==standaloneEpoch.load(std::memory_order_acquire))standalonePending=std::move(p);
        return;
    }
    auto& payload=*p->payload;
    auto const* tx=std::get_if<ItemUseInventoryTransaction>(&payload.mVariantTransaction.get());
    if(!tx){rotation.reset();origin(packet);return;}
    std::unique_ptr<PackedItemUseLegacyInventoryTransaction> packed;
    try{
        packed=std::make_unique<PackedItemUseLegacyInventoryTransaction>(
            PackedItemUseLegacyInventoryTransaction{payload.mLegacyRequestId.get(),payload.mLegacySetItemSlots.get(),*tx});
    }catch(...){rotation.reset();origin(packet);return;}
    if(p->epoch!=standaloneEpoch.load(std::memory_order_acquire)){
        rotation.reset();origin(packet);return;
    }
    ScopedStandaloneUse restore(input);
    input.mItemUseTransaction=std::move(packed);
    input.mInteractRotation.get()={r.pitch,r.yaw};
    input.mInputData.get().insert(Input::PerformItemInteraction);
    origin(packet);
    logGuiInfo("FLEX_STANDALONE forwarded one native input (server acceptance unverified)");
}

bool queueLholoPlacement(
    ItemStack const& item, FlexiblePlacementPlan const& plan, FlexibleUV uv,
    Block const& support, bool airTarget, LocalPlayer const& player, unsigned modes, bool accurateDispatch=false) {
    LholoModuleLease lease;
    auto const queue = lholoQueueFn(lease.module);
    // Accurate placement never uses the LHolo queue, so an LHolo build without
    // the v2 ABI must not disable Praxis's own delivery.
    if (lease.module && !queue && !accurateDispatch) return false;
    auto const relative = flexibleRelativeHit(plan.placementFace, uv);
    lholo_abi::FlexiblePlacementRequestV2 request{};
    request.version = lholo_abi::kVersion2;
    request.flags = lholo_abi::RequestGameplay | lholo_abi::RequestFocused
        | lholo_abi::RequestGuiClear | lholo_abi::RequestModifiers;
    if (airTarget) request.flags |= lholo_abi::RequestAirTarget;
    if (hasFlexibleMode(modes, FlexibleRotation))
        request.flags |= lholo_abi::RequestRotationSync | lholo_abi::RequestRotationMode;
    if (hasFlexibleMode(modes, FlexibleOffset)) request.flags |= lholo_abi::RequestOffsetMode;
    if (hasFlexibleMode(modes, FlexibleAdjacent)) request.flags |= lholo_abi::RequestAdjacentMode;
    request.ownerToken = flexibleExternalOwnerToken;
    request.ownerEpoch = flexibleExternalEpoch.load(std::memory_order_acquire);
    request.worldGeneration = worldGeneration.load(std::memory_order_acquire);
    request.dimension = static_cast<int>(player.getDimensionId());
    auto const requestSupport = airTarget ? plan.destination : plan.useSupport;
    request.supportX = requestSupport.x;
    request.supportY = requestSupport.y;
    request.supportZ = requestSupport.z;
    auto const& region = player.getDimensionBlockSource();
    request.targetBlockId = airTarget
        ? region.getBlock(blockPosOf(plan.destination)).mNetworkId : support.mNetworkId;
    request.face = static_cast<std::uint32_t>(plan.placementFace);
    request.selectedSlot = player.getSelectedItemSlot();
    request.itemId = item.getId();
    request.itemAux = item.getIdAux();
    request.itemCount = item.mCount;
    request.relativeHitX = relative.x;
    request.relativeHitY = relative.y;
    request.relativeHitZ = relative.z;
    // Tweakeroo changes the network yaw for the flexible action but preserves
    // the player's actual pitch. LHolo mirrors that exact pair into one
    // genuine PlayerAuthInput packet; plan.desiredPitch is not a fake camera.
    // Flexible Rotation must send BOTH native look axes. Sending only yaw
    // makes vertical-facing pistons/hoppers use the player's real pitch,
    // so the server predicts a different state from the selected face.
    request.pitch = hasFlexibleMode(modes, FlexibleRotation)
        ? plan.desiredPitch : player.getRotation().x;
    request.yaw = hasFlexibleMode(modes, FlexibleRotation) ? plan.desiredYaw : player.getRotation().y;
    // If the requested look already matches the live player view, no rotation
    // priming packet is needed. This avoids the one-tick delivery delay for the
    // common case where the user is already facing the requested orientation.
    if (request.flags & lholo_abi::RequestRotationSync) {
        auto const& live = player.getRotation();
        float const yawDelta = std::fabs(std::remainder(request.yaw - live.y, 360.0f));
        float const pitchDelta = std::fabs(request.pitch - live.x);
        if (yawDelta <= 1.0f && pitchDelta <= 1.0f)
            request.flags &= ~lholo_abi::RequestRotationSync;
    }
    request.maxPickRange = player.getPickRange();
    bool const standalone=!lease.module||accurateDispatch;
    auto const queued = standalone ? (queueStandalonePlacement(item,plan,request,player,accurateDispatch)
        ? lholo_abi::QueueAccepted : lholo_abi::QueueRejected) : queue(request);
    auto const accepted = queued == lholo_abi::QueueAccepted;
    auto const message = std::format(
        "FLEX_LOCAL queue={} sector={} modes={} face={} target=({},{},{}) originalYaw={:.2f} requestedYaw={:.2f} pitch={:.2f}",
        queued, static_cast<unsigned>(plan.region), modes, request.face,
        plan.destination.x,plan.destination.y,plan.destination.z,
        player.getRotation().y,request.yaw,request.pitch);
    logGuiInfo(message.c_str());
    if (accepted) {
        if(!standalone) flexibleExternalPending.store(true, std::memory_order_release);
        std::lock_guard lock(placementMutex);
        flexibleClickFence.accepted(plan.destination, reinterpret_cast<std::uintptr_t>(&player),
            worldGeneration.load(std::memory_order_acquire), GetTickCount64());
    }
    return accepted;
}

void cancelLholoExternal() noexcept {
    if (!flexibleExternalPending.exchange(false, std::memory_order_acq_rel)) return;
    auto const epoch = flexibleExternalEpoch.load(std::memory_order_acquire);
    LholoModuleLease lease;
    if (lease.module) {
        auto const cancel = reinterpret_cast<LholoCancelV2Fn>(GetProcAddress(
            lease.module, "lholo_flexible_placement_v2_cancel"));
        if (cancel) (void)cancel(flexibleExternalOwnerToken, epoch);
    }
    flexibleExternalEpoch.fetch_add(1, std::memory_order_acq_rel);
}

// Verify Bedrock's *actual* block-state prediction for a modified look
// vector. Sending a plausible yaw/pitch is not enough for vertical pistons:
// vanilla getPlacementBlock also considers position and the clicked face.
std::optional<FlexibleFace> nativePlacementFacing(Block const& block) {
    // Prefer the typed SDK states. The serialization-id walk below is only a
    // fallback for blocks whose state is carried under an alternate key.
    if (auto facing=block.getState<uchar>(BuiltInBlockStates::FacingDirection())) {
        if (*facing<6) return static_cast<FlexibleFace>(*facing);
    }
    if (auto direction=block.getState<Direction::Type>(BuiltInBlockStates::CardinalDirection())) {
        switch (*direction) {
        case Direction::Type::North: return FlexibleFace::North;
        case Direction::Type::South: return FlexibleFace::South;
        case Direction::Type::West: return FlexibleFace::West;
        case Direction::Type::East: return FlexibleFace::East;
        default: break;
        }
    }
    for (auto const& [rootKey, rootValue] : block.mSerializationId.get()) {
        if (rootKey != "states" || !rootValue.hold<::CompoundTag>()) continue;
        for (auto const& [key, tag] : rootValue.get<::CompoundTag>()) {
            if (key != "facing_direction" && key != "minecraft:facing_direction"
                && key != "cardinal_direction" && key != "minecraft:cardinal_direction"
                && key != "direction" && key != "minecraft:direction") continue;
            int dir=-1;
            if (tag.getId() == ::Tag::Type::Byte) dir=static_cast<int>(tag.get<::ByteTag>().data);
            else if (tag.getId() == ::Tag::Type::Int) dir=tag.get<::IntTag>().data;
            else if (tag.getId() == ::Tag::Type::String) {
                auto const& text=static_cast<std::string const&>(tag.get<::StringTag>());
                if (text=="down") dir=0;
                else if (text=="up") dir=1;
                else if (text=="north") dir=2;
                else if (text=="south") dir=3;
                else if (text=="west") dir=4;
                else if (text=="east") dir=5;
            }
            if (dir>=0 && dir<6) return static_cast<FlexibleFace>(dir);
        }
    }
    return std::nullopt;
}
struct ScopedAccuratePredictionRotation {
    Vec2& rotation;
    Vec2 original;
    ScopedAccuratePredictionRotation(Vec2& slot,float pitch,float yaw)
        :rotation(slot),original(slot) { rotation.x=pitch;rotation.y=yaw; }
    ~ScopedAccuratePredictionRotation() noexcept {rotation=original;}
    ScopedAccuratePredictionRotation(ScopedAccuratePredictionRotation const&)=delete;
};
std::optional<AccurateRotation> validateAccurateNativeFacing(
    LocalPlayer& player, ItemStack const& item, FlexiblePlacementPlan const& plan,
    FlexibleUV uv, AccurateRotation desired,
    std::optional<FlexibleFace>& firstPredicted) {
    firstPredicted.reset();
    if (!desired.valid || !item.mBlock) return std::nullopt;
    Vec3 const click= [&] {
        auto const v=flexibleRelativeHit(plan.originalFace,uv);
        return Vec3{v.x,v.y,v.z};
    }();
    auto& playerRotation=const_cast<Vec2&>(player.getRotation());
    // Validate the policy's chosen view. A small local search covers engine
    // rounding at the poles; unlike the old 18-candidate table it never tries
    // a look direction opposite to the requested block facing (which made
    // several blocks fall through as "unverified" and dropped the click).
    constexpr std::array<float,5> pitchOffsets{0.F,-1.5F,1.5F,-5.F,5.F};
    constexpr std::array<float,5> yawOffsets{0.F,-2.F,2.F,-5.F,5.F};
    bool first{true};
    for (float pitchOffset:pitchOffsets) for (float yawOffset:yawOffsets) {
        auto const pitch=std::clamp(desired.pitch+pitchOffset,-89.5F,89.5F);
        auto const yaw=std::remainder(desired.yaw+yawOffset,360.F);
        ScopedAccuratePredictionRotation scoped(playerRotation,pitch,yaw);
        auto const& predicted=item.mBlock->getBlockType().getPlacementBlock(
            player,blockPosOf(plan.destination),
            static_cast<uchar>(plan.originalFace),click,item.getIdAux());
        auto const facing=nativePlacementFacing(predicted);
        if (first) {firstPredicted=facing;first=false;}
        if (!facing) {
            // This block does not expose a directional state through the typed
            // SDK or serialization id. The policy orientation is still the best
            // supported evidence; do not drop the user's input.
            return desired;
        }
        if (*facing==desired.targetFace) {
            desired.pitch=pitch;
            desired.yaw=yaw;
            return desired;
        }
    }
    return std::nullopt;
}

enum class FlexibleTransformDecision : std::uint8_t { NotApplicable, Handled, Blocked };

FlexibleTransformDecision tryFlexibleTransform(
    GameMode& gameMode, ItemStack const& item, BlockPos const& pos, uchar face, Vec3 const& hit,
    HandSlot hand, bool first, bool interactiveTarget, bool hitValid, bool& transforming) {
    auto client = ll::service::getClientInstance();
    auto* local = client ? client->getLocalPlayer() : nullptr;
    if (!local || &gameMode.mPlayer != static_cast<Player*>(local)) return {};
    auto& player = *local;
    auto current = settings();
    if (!current || !(current->on(Feature::FlexibleBlockPlacement)
        || current->on(Feature::AccurateBlockPlacement)) || !useAllowed()) return {};
    if (hand != HandSlot::Mainhand) return {};
    // Check before the ordinary interactive-block passthrough. A held use
    // callback can now hit the freshly placed trapdoor instead of its support.
    if (interactiveTarget) {
        bool fenced{};
        {
            std::lock_guard lock(placementMutex);
            fenced = flexibleClickFence.blocks(cellOf(pos),
                reinterpret_cast<std::uintptr_t>(&player),
                worldGeneration.load(std::memory_order_acquire), keyDown(VK_RBUTTON), GetTickCount64());
        }
        if (fenced) {
            transforming = true;
            static std::atomic_uint reported{};
            if (reported.fetch_add(1, std::memory_order_relaxed) < 128)
                logGuiInfo("FLEX_LOCAL blocked=post-placement-interaction same-held-click");
            return FlexibleTransformDecision::Blocked;
        }
    }
    auto const selectedSlot = player.getSelectedItemSlot();
    if (selectedSlot < 0 || selectedSlot >= 9) return {};
    auto const& selected = player.getInventory().getItem(selectedSlot);
    if (!blockItem(item) || !blockItem(selected) || item.getId() != selected.getId()
        || item.getIdAux() != selected.getIdAux() || item.mCount != selected.mCount
        || !(item.mNetIdVariant.get() == selected.mNetIdVariant.get()) || interactiveTarget) return {};
    auto const flexibleModes = current->on(Feature::FlexibleBlockPlacement)
        ? heldModes(*current) : 0u;
    // A specific flexible R/G/H action wins when both sets of keys are held.
    // Accurate alone is encoded as RotationMode for the existing LHolo v2
    // bridge, but it does not use Flexible's 5-way visual selector.
    auto const rawAccurateActions=heldAccurateActions(*current);
    // Tweakeroo permits Reverse together with Flexible Rotation. Do not
    // combine Into with Flexible's five-way orientation or G/H offsets.
    auto const actions=flexibleModes==FlexibleRotation
        ? (rawAccurateActions&2u)
        : flexibleModes ? 0u : rawAccurateActions;
    bool const accurate = flexibleModes==0 && actions!=0u;
    bool const reverseFlexible=flexibleModes==FlexibleRotation && actions!=0u;
    auto const modes = accurate ? unsigned(FlexibleRotation) : flexibleModes;
    if (!modes) return {};
    transforming = true;
    auto const lholoState = lholoPlacementState();
    bool const lholoOwned = lholoState == LholoPlacementState::Owned
        || lholoState == LholoPlacementState::ExternalPending;
    auto const route = accurateDeliveryRoute(accurate, lholoState != LholoPlacementState::Absent,
        lholoState == LholoPlacementState::Idle, lholoOwned,
        lholoState == LholoPlacementState::AbiUnavailable);
    if (route == AccurateDeliveryRoute::Blocked) {
        admissionNotice(lholoOwned ? FlexibleAdmissionReason::CompetingPlacement
                                   : FlexibleAdmissionReason::PlacementAbiUnavailable);
        if (lholoState == LholoPlacementState::AbiUnavailable && !accurate) lholoAbiNotice();
        static std::atomic<ULONGLONG> lastOwnerTrace{};
        auto const now = GetTickCount64();
        if (now - lastOwnerTrace.load(std::memory_order_relaxed) > 1000) {
            lastOwnerTrace.store(now,std::memory_order_relaxed);
            logGuiInfo(lholoState == LholoPlacementState::ExternalPending
                ? "FLEX_LOCAL blocked=own-pending-request"
                : "FLEX_LOCAL blocked=lholo-mode-or-other-owner");
        }
        return FlexibleTransformDecision::Blocked;
    }
    // On 26.60 a native use-on callback may carry first=false on the
    // physical first click. The previous gate discarded every such action
    // before it could reach LHolo's queue. Claim the actual RMB press once;
    // startBuildBlock/buildBlock/useItemOn may all observe that same press.
    (void)first;
    bool pressClaimed{};
    {
        std::lock_guard lock(placementMutex);
        pressClaimed=flexibleClickFence.claim(keyDown(VK_RBUTTON),
            worldGeneration.load(std::memory_order_acquire),GetTickCount64());
    }
    if (!pressClaimed) {
        admissionNotice(FlexibleAdmissionReason::RepeatSuppressed);
        return FlexibleTransformDecision::Blocked;
    }
    if (!hitValid || handRestockPlacementBusy() || inventory::requestPathBusy()
        || face >= 6) {
        admissionNotice(FlexibleAdmissionReason::InvalidPlan);
        transforming=false;
        return FlexibleTransformDecision::NotApplicable;
    }
    auto const typedFace = static_cast<FlexibleFace>(face);
    auto const rawUv = relativeHitUV(hit, typedFace);
    auto const selectionUv = selectionHitUV(hit, typedFace,
        horizontalFacingFromYaw(player.getRotation().y));
    if (!rawUv || !selectionUv) {
        admissionNotice(FlexibleAdmissionReason::InvalidPlan);
        transforming=false;
        return FlexibleTransformDecision::NotApplicable;
    }
    auto plan = planFlexiblePlacementForItem(cellOf(pos), typedFace, *selectionUv,
        accurate ? 0u : modes, horizontalFacingFromYaw(player.getRotation().y),
        !accurate && stairBlockItem(item));
    if (accurate) {
        auto const rotation=accurateRotation(accurateBlockKind(item.getTypeName()),typedFace,
            player.getRotation().y,player.getRotation().x,
            (actions&1u)!=0,(actions&2u)!=0);
        if (!rotation.valid) {
            // Unsupported directional material, or a horizontal-facing device
            // with vertical Into: allow ordinary vanilla placement, never
            // synthesize an unknown block state or consume its click.
            transforming=false;
            return FlexibleTransformDecision::NotApplicable;
        }
        auto verified=rotation;
        if ((actions&1u) && plan.valid
            && accurateBlockKind(item.getTypeName())!=AccurateBlockKind::HorizontalFacing) {
            std::optional<FlexibleFace> firstPredicted;
            auto const native=validateAccurateNativeFacing(
                player,item,plan,*rawUv,rotation,firstPredicted);
            if (!native) {
                logGuiInfo(std::format(
                    "ACCURATE_NATIVE fallback=vanilla block={} clickedFace={} requestedFacing={} firstFacing={} initialYaw={:.2f} initialPitch={:.2f}",
                    item.getTypeName(),static_cast<unsigned>(typedFace),
                    static_cast<unsigned>(rotation.targetFace),
                    firstPredicted ? static_cast<int>(*firstPredicted) : -1,
                    rotation.yaw,rotation.pitch).c_str());
                // The native predictor chose another orientation. Do not send a
                // known-wrong transaction; return the click to the ordinary
                // vanilla path instead of suppressing it. The durable accuracy
                // limitation is reported in the GUI/log rather than silently
                // dropping the user's placement.
                transforming=false;
                return FlexibleTransformDecision::NotApplicable;
            }
            verified=*native;
            logGuiInfo(std::format(
                "ACCURATE_NATIVE verified clickedFace={} blockFacing={} syncedYaw={:.2f} syncedPitch={:.2f}",
                static_cast<unsigned>(typedFace),static_cast<unsigned>(rotation.targetFace),
                verified.yaw,verified.pitch).c_str());
        }
        plan.desiredYaw=verified.yaw;
        plan.desiredPitch=verified.pitch;
    } else if(reverseFlexible && plan.valid) {
        plan.desiredYaw=std::remainder(plan.desiredYaw+180.0f,360.0f);
    }
    if (!plan.valid) {
        admissionNotice(FlexibleAdmissionReason::InvalidPlan);
        transforming=false;
        return FlexibleTransformDecision::NotApplicable;
    }
    auto& region = player.getDimensionBlockSource();
    if (!accurate) plan = resolveFlexiblePositionSupport(plan, [&](FlexibleCell cell) {
        return !region.getBlock(blockPosOf(cell)).isAir();
    });
    auto const& supportBlock = region.getBlock(blockPosOf(plan.useSupport));
    auto const& destinationBlock = region.getBlock(blockPosOf(plan.destination));
    bool const supportPresent = !supportBlock.isAir() || supportlessBlockAllowed(item);
    auto const geometry = dispatchGeometry(plan, *rawUv, supportBlock);
    FlexibleAdmission admission{
        destinationBlock.isAir(), supportPresent,
        withinReach(player, Vec3{geometry.worldHit.x, geometry.worldHit.y, geometry.worldHit.z}),
        blockItem(item), false, false
    };
    auto const reason = admitFlexiblePlacement(plan, admission);
    if (reason != FlexibleAdmissionReason::Accepted) {
        admissionNotice(reason);
        if (reason == FlexibleAdmissionReason::CompetingPlacement
            || reason == FlexibleAdmissionReason::RepeatSuppressed)
            return FlexibleTransformDecision::Blocked;
        // Occupied/out-of-reach/support errors are also vanilla failures. Let
        // the ordinary path decide and report its own result rather than
        // suppressing the input with no placement.
        transforming=false;
        return FlexibleTransformDecision::NotApplicable;
    }
    if (!queueLholoPlacement(item, plan, *rawUv, supportBlock, supportBlock.isAir(), player,
            modes, accurate)) {
        admissionNotice(FlexibleAdmissionReason::NativeUnsupported);
        transforming=false;
        return FlexibleTransformDecision::NotApplicable;
    }
    lholoNoticeShown.store(false, std::memory_order_relaxed);
    return FlexibleTransformDecision::Handled;
}

Vec3 latestHitFor(BlockPos const& pos, uchar face, bool& valid) {
    valid = false;
    auto client = ll::service::getClientInstance();
    if (!client) return {};
    auto const& latest = client->getLatestHitResult();
    if (latest.mType != HitResultType::Tile || latest.mFacing >= 6
        || latest.mBlock != pos || latest.mFacing != face) return {};
    valid = true;
    // HitResult is world-space; the shared use-on adapter consumes a point
    // relative to the clicked support. Keep this conversion at the boundary.
    return Vec3{latest.mPos.x - static_cast<float>(pos.x),
                latest.mPos.y - static_cast<float>(pos.y),
                latest.mPos.z - static_cast<float>(pos.z)};
}

bool localFlexibleBuildCandidate(GameMode const& gameMode, HandSlot hand) {
    if (hand != HandSlot::Mainhand) return false;
    auto const current = settings();
    if (!current || !useAllowed()) return false;
    auto const flexible=current->on(Feature::FlexibleBlockPlacement)
        && heldModes(*current)!=0;
    auto const accurate=heldAccurateActions(*current)!=0;
    if (!flexible && !accurate) return false;
    auto const client = ll::service::getClientInstance();
    auto const* local = client ? client->getLocalPlayer() : nullptr;
    return local && &gameMode.mPlayer == static_cast<Player const*>(local)
        && local->getSelectedItemSlot() >= 0 && local->getSelectedItemSlot() < 9;
}

LL_TYPE_INSTANCE_HOOK(FlexibleStartBuild, ll::memory::HookPriority::High, GameMode,
    &GameMode::$startBuildBlock, void, BlockPos const& pos, uchar face, HandSlot hand) {
    NativeHookLifetime::Lease lifetimeLease(nativeHookLifetime());
    if (!lifetimeLease.admitted()) { origin(pos, face, hand); return; }
    bool transforming{};
    try {
        if (localFlexibleBuildCandidate(*this, hand)) {
            bool hitValid{};
            auto const hit = latestHitFor(pos, face, hitValid);
            auto const interactive = mPlayer.getDimensionBlockSource().getBlock(pos)
                .getBlockType().isInteractiveBlock();
            ItemStack const& item = mPlayer.getInventory().getItem(mPlayer.getSelectedItemSlot());
            auto const decision = tryFlexibleTransform(
                *this, item, pos, face, hit, hand, true, interactive, hitValid, transforming);
            if (decision != FlexibleTransformDecision::NotApplicable) return;
        }
    } catch (...) {
        if (transforming) return;
    }
    origin(pos, face, hand);
}

LL_TYPE_INSTANCE_HOOK(FlexibleBuildBlock, ll::memory::HookPriority::High, GameMode,
    &GameMode::$buildBlock, bool, BlockPos const& pos, uchar face, HandSlot hand, bool isSimTick) {
    NativeHookLifetime::Lease lifetimeLease(nativeHookLifetime());
    if (!lifetimeLease.admitted()) return origin(pos, face, hand, isSimTick);
    bool transforming{};
    try {
        if (localFlexibleBuildCandidate(*this, hand)) {
            bool hitValid{};
            auto const hit = latestHitFor(pos, face, hitValid);
            auto const interactive = mPlayer.getDimensionBlockSource().getBlock(pos)
                .getBlockType().isInteractiveBlock();
            ItemStack const& item = mPlayer.getInventory().getItem(mPlayer.getSelectedItemSlot());
            auto const decision = tryFlexibleTransform(
                *this, item, pos, face, hit, hand, !isSimTick, interactive, hitValid, transforming);
            if (decision != FlexibleTransformDecision::NotApplicable) return false;
        }
    } catch (...) {
        if (transforming) return false;
    }
    return origin(pos, face, hand, isSimTick);
}

LL_TYPE_INSTANCE_HOOK(FlexibleUseOn, ll::memory::HookPriority::High, GameMode,
    &GameMode::$useItemOn, InteractionResult, ItemStack& item, BlockPos const& pos, uchar face,
    Vec3 const& hit, HandSlot hand, Block const* target, bool first) {
    NativeHookLifetime::Lease lifetimeLease(nativeHookLifetime());
    auto const original = [&] { return origin(item, pos, face, hit, hand, target, first); };
    if (!lifetimeLease.admitted()) return original();
    bool transforming{};
    try {
        auto const decision = tryFlexibleTransform(
            *this, item, pos, face, hit, hand, first,
            target && target->getBlockType().isInteractiveBlock(), true, transforming);
        if (decision == FlexibleTransformDecision::Handled) return InteractionResult{true, true};
        if (decision == FlexibleTransformDecision::Blocked) return safeFlexibleFailure();
    } catch (...) {
        if (transforming) return safeFlexibleFailure();
    }
    return original();
}

struct TextureVariant {
    std::variant<std::monostate, mce::TexturePtr, mce::ClientTexture, mce::ServerTexture> value;
};
std::unique_ptr<mce::MaterialPtr> placementMaterial;

TextureVariant whiteTexture(LevelRenderer& renderer) {
    auto const& group = renderer.mTextureGroup.get();
    if (!group) return {};
    auto texture = group->getTexture(ResourceLocation{Core::PathView{"textures/ui/white_background"}}, false,
        std::nullopt, cg::TextureSetLayerType::Color);
    if (!texture.mClientTexture || texture.mClientTexture->mIsMissingTexture == IsMissingTexture::Yes) return {};
    TextureVariant result;
    result.value = std::move(texture);
    return result;
}

OffscreenCaptureDescription const& emptyCapture() {
    using Storage = decltype(dragon::RenderMetadata::mOffscreenCaptureDescription);
    static Storage empty{};
    return empty.get();
}

void setColor(Tessellator& tessellator, std::uint32_t color) {
    tessellator.color(static_cast<float>(color & 0xff) / 255.0f,
        static_cast<float>((color >> 8) & 0xff) / 255.0f,
        static_cast<float>((color >> 16) & 0xff) / 255.0f,
        static_cast<float>((color >> 24) & 0xff) / 255.0f);
}

// Emit model-space points relative to a shared integer anchor. This preserves
// 0.004 block surface bias and the quarter-block grid at +/-30M world X/Z.
Vec3 facePoint(FlexibleCell cell, FlexibleCell anchor, FlexibleFace face, float u, float v) {
    auto const p=flexibleOverlayFacePoint(cell,anchor,face,u,v);
    return {p.x,p.y,p.z};
}

using Line = std::pair<Vec3, Vec3>;
void addFaceGrid(std::vector<Line>& lines, FlexibleCell cell, FlexibleCell anchor,
    FlexibleFace face, FlexibleHorizontal playerFacing) {
    auto add = [&](float u0, float v0, float u1, float v1) {
        auto const first = flexibleRawUVFromOriented({u0, v0}, face, playerFacing);
        auto const second = flexibleRawUVFromOriented({u1, v1}, face, playerFacing);
        lines.emplace_back(facePoint(cell, anchor, face, first.u, first.v),
            facePoint(cell, anchor, face, second.u, second.v));
    };
    add(0, 0, 1, 0); add(1, 0, 1, 1); add(1, 1, 0, 1); add(0, 1, 0, 0);
    for (float u : {0.25f, 0.75f}) add(u, 0.25f, u, 0.75f);
    for (float v : {0.25f, 0.75f}) add(0.25f, v, 0.75f, v);
    add(0.0f, 0.0f, 0.25f, 0.25f);
    add(0.0f, 1.0f, 0.25f, 0.75f);
    add(0.75f, 0.25f, 1.0f, 0.0f);
    add(0.75f, 0.75f, 1.0f, 1.0f);
}

void addSelectedRegion(std::vector<Line>& lines, FlexibleCell cell, FlexibleCell anchor,
    FlexibleFace face, FlexibleRegion region, FlexibleHorizontal playerFacing) {
    auto const polygon = flexibleRegionPolygon(region);
    for (std::size_t index = 0; index < polygon.size(); ++index) {
        auto const next = (index + 1) % polygon.size();
        auto const first = flexibleRawUVFromOriented(polygon[index], face, playerFacing);
        auto const second = flexibleRawUVFromOriented(polygon[next], face, playerFacing);
        lines.emplace_back(facePoint(cell, anchor, face, first.u, first.v),
            facePoint(cell, anchor, face, second.u, second.v));
    }
}

void addCube(std::vector<Line>& lines, FlexibleCell cell, FlexibleCell anchor) {
    auto const p=flexibleOverlayCubeCorners(cell,anchor);
    constexpr int edges[][2]{{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}};
    for (auto const& edge : edges) {
        auto const& a=p[edge[0]];auto const& b=p[edge[1]];
        lines.emplace_back(Vec3{a.x,a.y,a.z},Vec3{b.x,b.y,b.z});
    }
}

void renderLines(BaseActorRenderContext& context, std::vector<Line> const& lines,
    FlexibleCell anchor, std::uint32_t color,
    char const* meshName, std::unique_ptr<mce::MaterialPtr>& material) {
    if (lines.empty()) return;
    auto* renderer = context.mClientInstance.getLevelRenderer();
    auto const& impl = context.mImpl.get();
    if (!renderer || !impl) return;
    if (!material || !material->mRenderMaterialInfoPtr.get())
        material = std::make_unique<mce::MaterialPtr>(mce::RenderMaterialGroup::common(), HashedString{"selection_box"});
    auto texture = whiteTexture(*renderer);
    if (std::holds_alternative<std::monostate>(texture.value)) return;
    auto& tessellator = context.mScreenContext.tessellator;
    tessellator.begin(Tessellator::DebugContextCallback{}, mce::PrimitiveMode::LineList,
        static_cast<int>(lines.size() * 2), false);
    setColor(tessellator, color);
    for (auto const& line : lines) { tessellator.vertex(line.first.x,line.first.y,line.first.z); tessellator.vertex(line.second.x,line.second.y,line.second.z); }
    auto mesh = tessellator.end(Tessellator::UploadMode::Buffered, meshName, SupplementaryFieldAutoGenerationMode{0});
    if (!mesh.isValid()) return;
    auto const camera = impl->mCameraPosition.get();
    auto const relative=flexibleOverlayCameraTranslation(
        anchor,camera.x,camera.y,camera.z);
    if(!validFlexibleOverlayCameraTranslation(relative))return;
    auto matrix = context.mScreenContext.camera.worldMatrixStack.get().push(false);
    matrix.mat->translate(relative.x,relative.y,relative.z);
    mesh.renderMesh(context.mScreenContext, *material, texture.value, 0,
        mesh.mVertexCount.get().value_or(0u), emptyCapture(), nullptr);
}

} // namespace

extern "C" __declspec(dllexport)
lholo_abi::FlexiblePlacementOwnerStatusV2 praxis_flexible_placement_v2_get_owner_status(
    lholo_abi::FlexiblePlacementOwnerQueryV2 query) noexcept {
    using namespace lholo_abi;
    FlexiblePlacementOwnerStatusV2 status{};
    status.version = kVersion2;
    status.ownerToken = flexibleExternalOwnerToken;
    status.ownerEpoch = flexibleExternalEpoch.load(std::memory_order_acquire);
    status.worldGeneration = worldGeneration.load(std::memory_order_acquire);
    try {
        if (query.version != kVersion2 || query.reserved != 0) return status;
        auto const current = settings();
        auto const client = ll::service::getClientInstance();
        auto* player = client ? client->getLocalPlayer() : nullptr;
        bool const tokenMatch = query.ownerToken == flexibleExternalOwnerToken;
        bool const epochMatch = query.ownerEpoch == status.ownerEpoch;
        bool const worldMatch = query.worldGeneration == status.worldGeneration;
        bool const gameplay = runtimeReady.load(std::memory_order_acquire)
            && inputAllowed.load(std::memory_order_acquire)
            && client && player && client->isInGameInputEnabled();
        bool const focused = gameHasFocus();
        bool const guiClear = !guiInputCaptured();
        bool const featureEnabled = current
            && (current->on(Feature::FlexibleBlockPlacement)
                || current->on(Feature::AccurateBlockPlacement));
        unsigned modes{};
        if (current && player) {
            modes = current->on(Feature::FlexibleBlockPlacement) ? heldModes(*current) : 0u;
            if (!modes && heldAccurateActions(*current)) modes=FlexibleRotation;
        }
        status.modeFlags = modes;
        status.dimension = player ? static_cast<int>(player->getDimensionId()) : 0;
        status.selectedSlot = player ? player->getSelectedItemSlot() : -1;
        if (player && status.selectedSlot >= 0 && status.selectedSlot < 9) {
            auto const& item = player->getInventory().getItem(status.selectedSlot);
            status.itemId = item.getId();
            status.itemAux = item.getIdAux();
            status.itemCount = item.mCount;
        }
        bool const dimensionMatch = player
            && status.dimension == query.dimension;
        bool stackMatch = player && status.selectedSlot == query.selectedSlot
            && status.itemId == query.itemId && status.itemAux == query.itemAux
            && status.itemCount == query.itemCount;
        auto const modeMatches = [&] {
            unsigned requested{};
            if (query.flags & RequestRotationMode) requested |= FlexibleRotation;
            if (query.flags & RequestOffsetMode) requested |= FlexibleOffset;
            if (query.flags & RequestAdjacentMode) requested |= FlexibleAdjacent;
            return requested != 0 && modes == requested;
        };
        bool const live = tokenMatch && epochMatch && worldMatch && featureEnabled && gameplay
            && focused && guiClear && (modes != 0)
            && dimensionMatch && stackMatch && modeMatches();
        if (featureEnabled) status.flags |= OwnerFeatureEnabled;
        if (gameplay) status.flags |= OwnerGameplay;
        if (focused) status.flags |= OwnerFocused;
        if (guiClear) status.flags |= OwnerGuiClear;
        if (modes != 0) status.flags |= OwnerModifiers;
        if (worldMatch) status.flags |= OwnerWorldMatch;
        if (dimensionMatch) status.flags |= OwnerDimensionMatch;
        if (stackMatch) status.flags |= OwnerStackMatch;
        if (modeMatches()) status.flags |= OwnerModeMatch;
        if (tokenMatch) status.flags |= OwnerTokenMatch;
        if (epochMatch) status.flags |= OwnerEpochMatch;
        if (live) status.flags |= OwnerLive;
    } catch (...) {
        status.flags = 0;
    }
    return status;
}

void tickFlexiblePlacement(LocalPlayer& player) noexcept {
    try {
        auto current = settings();
        if (!current) { resetFlexiblePlacement(); return; }
        bool const enabled = current->on(Feature::FlexibleBlockPlacement);
        auto const lholoState = lholoPlacementState();
        bool const allowed = useAllowed();
        auto modes = allowed && enabled ? heldModes(*current) : 0u;
        bool const accurate = allowed && !modes && heldAccurateActions(*current) != 0;
        if (accurate) modes=FlexibleRotation;
        if (!allowed || !modes || lholoState == LholoPlacementState::Owned
            || lholoState == LholoPlacementState::AbiUnavailable
            || lholoState == LholoPlacementState::Absent) cancelLholoExternal();
        if(!allowed||(!enabled&&!current->on(Feature::AccurateBlockPlacement))
            ||(lholoState!=LholoPlacementState::Absent
            && !(current->on(Feature::AccurateBlockPlacement)
                &&(lholoState==LholoPlacementState::Idle
                ||lholoState==LholoPlacementState::AbiUnavailable))))cancelStandalone();
        std::lock_guard lock(placementMutex);
        flexibleClickFence.observe(keyDown(VK_RBUTTON),
            worldGeneration.load(std::memory_order_acquire), GetTickCount64());
        placementLatch.update(enabled, useAllowed(), gameHasFocus(), guiInputCaptured(),
            !accurate && (modes & FlexibleRotation) != 0,
            !accurate && (modes & FlexibleOffset) != 0,
            !accurate && (modes & FlexibleAdjacent) != 0);
        if (accurate || !allowed || !placementLatch.active) { clearOverlayLocked(); return; }
        auto plan = livePlan(player, modes);
        if (!plan) { cancelLholoExternal(); clearOverlayLocked(); return; }
        auto client = ll::service::getClientInstance();
        auto const& hit = client->getLatestHitResult();
        auto const facing = horizontalFacingFromYaw(player.getRotation().y);
        auto uv = physicalAbsoluteHitUV(hit.mBlock, hit.mPos,
            static_cast<FlexibleFace>(hit.mFacing));
        if (!uv) { cancelLholoExternal(); clearOverlayLocked(); return; }
        auto const& selected = player.getInventory().getItem(player.getSelectedItemSlot());
        auto& region = player.getDimensionBlockSource();
        *plan = resolveFlexiblePositionSupport(*plan, [&](FlexibleCell cell) {
            return !region.getBlock(blockPosOf(cell)).isAir();
        });
        auto const& supportBlock = region.getBlock(blockPosOf(plan->useSupport));
        auto const& destinationBlock = region.getBlock(blockPosOf(plan->destination));
        bool const supportPresent = !supportBlock.isAir() || supportlessBlockAllowed(selected);
        auto const geometry = dispatchGeometry(*plan, *uv, supportBlock);
        FlexibleAdmission admission{
            destinationBlock.isAir(), supportPresent,
            withinReach(player, Vec3{geometry.worldHit.x, geometry.worldHit.y, geometry.worldHit.z}),
            blockItem(selected), false,
            lholoState != LholoPlacementState::Idle && lholoState != LholoPlacementState::Absent
        };
        auto reason = admitFlexiblePlacement(*plan, admission);
        if (reason == FlexibleAdmissionReason::Accepted
            && lholoState != LholoPlacementState::Idle
            && lholoState != LholoPlacementState::Absent
            && lholoState != LholoPlacementState::ExternalPending)
            reason = lholoState == LholoPlacementState::Owned
                ? FlexibleAdmissionReason::CompetingPlacement
                : FlexibleAdmissionReason::PlacementAbiUnavailable;
        liveOverlay.plan = *plan;
        liveOverlay.uv = *uv;
        liveOverlay.playerFacing = facing;
        liveOverlay.generation = worldGeneration.load(std::memory_order_acquire);
        liveOverlay.admissionReason = reason;
        liveOverlay.valid = true;
    } catch (...) {
        resetFlexiblePlacement();
    }
}

void resetFlexiblePlacement() noexcept {
    cancelStandalone();
    cancelLholoExternal();
    std::lock_guard lock(placementMutex);
    placementLatch.clear();
    flexibleClickFence.clear();
    clearOverlayLocked();
}

bool lholoPlacementOperationBusy() noexcept {
    // FastBlockPlacement must not disturb a pending/owned LHolo EasyPlace
    // transaction. Ignore Idle and Absent so ordinary native placement works.
    auto state=lholoPlacementState();
    return standaloneBusy() || state==LholoPlacementState::Owned
        || state==LholoPlacementState::ExternalPending
        || state==LholoPlacementState::AbiUnavailable;
}
bool flexiblePlacementModifiersHeld() noexcept {
    std::lock_guard lock(placementMutex);
    return placementLatch.active;
}

void renderFlexiblePlacementOverlay(BaseActorRenderContext& context, bool alphaLayer) noexcept {
    if (alphaLayer) return;
    try {
        LiveOverlay snapshot;
        bool modifiersHeld{};
        { std::lock_guard lock(placementMutex); snapshot = liveOverlay; modifiersHeld = placementLatch.active; }
        auto current = settings();
        if (!snapshot.valid || !modifiersHeld || !current || !current->on(Feature::FlexibleBlockPlacement)
            || snapshot.generation != worldGeneration.load(std::memory_order_acquire)) return;
        // All three meshes share one integer origin. The GPU only ever sees
        // small +/- block offsets; subtract the camera in double in renderLines.
        auto const anchor=snapshot.plan.originalSupport;
        std::vector<Line> grid, selected, destination;
        addFaceGrid(grid, snapshot.plan.originalSupport, anchor,
            snapshot.plan.originalFace, snapshot.playerFacing);
        addSelectedRegion(selected, snapshot.plan.originalSupport, anchor,
            snapshot.plan.originalFace, snapshot.plan.region, snapshot.playerFacing);
        addCube(destination, snapshot.plan.destination, anchor);
        renderLines(context, grid, anchor, 0xB04DD7FFu, "PraxisFlexiblePlacementGrid", placementMaterial);
        renderLines(context, selected, anchor, 0xE0FFD34Du, "PraxisFlexiblePlacementSelected", placementMaterial);
        auto const color = snapshot.admissionReason == FlexibleAdmissionReason::Accepted
            ? 0xE04DFF7Au : 0xE02D2DFFu;
        renderLines(context, destination, anchor, color, "PraxisFlexiblePlacementDestination", placementMaterial);
    } catch (...) {}
}

bool installFlexiblePlacement() {
    if (hookInstalled.load(std::memory_order_acquire)) return true;
    if (FlexibleStartBuild::hook() != 0) return false;
    if (FlexibleBuildBlock::hook() != 0) {
        FlexibleStartBuild::unhook();
        return false;
    }
    if (FlexibleUseOn::hook() != 0) {
        FlexibleBuildBlock::unhook();
        FlexibleStartBuild::unhook();
        return false;
    }
    if (StandalonePlacementAuthInput::hook() != 0) {
        FlexibleUseOn::unhook();FlexibleBuildBlock::unhook();FlexibleStartBuild::unhook();return false;
    }
    standaloneHookReady.store(true,std::memory_order_release);
    hookInstalled.store(true, std::memory_order_release);
    availableFeatures.fetch_or(featureRegistryBit(static_cast<unsigned>(Feature::FlexibleBlockPlacement))
        |featureRegistryBit(static_cast<unsigned>(Feature::AccurateBlockPlacement)));
    return true;
}

bool removeFlexiblePlacement() noexcept {
    resetFlexiblePlacement();
    availableFeatures.fetch_and(~(featureRegistryBit(static_cast<unsigned>(Feature::FlexibleBlockPlacement))
        |featureRegistryBit(static_cast<unsigned>(Feature::AccurateBlockPlacement))));
    if (!hookInstalled.exchange(false, std::memory_order_acq_rel)) return true;
    standaloneHookReady.store(false,std::memory_order_release);
    bool const standalone = StandalonePlacementAuthInput::unhook() == 0;
    bool const use = FlexibleUseOn::unhook() == 0;
    bool const build = FlexibleBuildBlock::unhook() == 0;
    bool const start = FlexibleStartBuild::unhook() == 0;
    return standalone && use && build && start;
}

} // namespace praxis::companion
