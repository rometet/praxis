#include "core/FastClickPolicy.h"
#include "core/FastBlockPlacementPolicy.h"
#include "core/FastRightItemPolicy.h"
#include "core/RuntimePolicy.h"
#include <iostream>
using namespace praxis::companion;
int main() {
    unsigned n{};
    auto test=[&](bool v,char const* label){++n;if(!v){std::cerr<<"FAIL "<<label<<"\n";throw 1;}};
    try {
        test(fastRightExtraUseSupported("minecraft:experience_bottle"),
            "XP bottle is no longer hardcoded out of FastRightClick");
        test(fastRightExtraUseSupported("minecraft:bone_meal"),"bone meal remains eligible");
        test(fastRightExtraUseSupported("minecraft:egg"),"other item behavior preserved");
        test(fastRightExtraUseSupported(""),"unknown/empty item id is not specially suppressed");
        test(fastRightAirUseBurst(false,16)==1,"air use is capped at the native one-transaction-per-tick channel");
        test(fastRightAirUseBurst(false,0)==0,"zero configured air uses stays zero");
        test(fastRightAirUseBurst(true,16)==1,"block-targeted use also uses the single packet transaction");
        test(fastRightAirUseBurst(true,64)==1,"no configured burst can exceed one native action per packet");
        test(fastPlacementTargetAcceptable(false,false),
            "FBP offline movement rearm does not depend on a stale hit");
        test(!fastPlacementTargetAcceptable(true,false),
            "FBP multiplayer still rejects a stale unsnapped hit");
        test(fastPlacementTargetAcceptable(true,true),
            "FBP multiplayer accepts the current support and face");
        // No separate multiplayer enable gate exists: the persisted master
        // toggle auto-arms the bounded remote trial (see the auto-arm block).
        test(fastPlacementCompetingBlockRepeat(false,true,true),
            "offline FastRightClick advanced mode owns placement");
        test(!fastPlacementCompetingBlockRepeat(false,true,false),
            "offline no advanced mode does not conflict");
        test(!fastPlacementCompetingBlockRepeat(false,false,true),
            "offline disabled FastRightClick cannot conflict");
        test(!fastPlacementCompetingBlockRepeat(true,true,true),
            "BDS FastRightClick advanced checkbox cannot veto native FBP");
        test(!fastPlacementCompetingBlockRepeat(true,false,true),
            "BDS fast block trial independent from disabled FastRightClick");
        // The persisted master toggle is the only enable control: a remote join
        // auto-arms without any second gate, a rollback trip is a bounded
        // cooldown rather than a permanent world lockout, and OFF/ON resets the
        // per-world latch.
        test(fastPlacementAutoArmAllowed(true,true,false,false,0,10,0,7),
            "master ON auto-arms a joined multiplayer world");
        test(!fastPlacementAutoArmAllowed(false,true,false,false,0,10,0,7),
            "master OFF never arms");
        test(!fastPlacementAutoArmAllowed(true,false,false,false,0,10,0,7),
            "offline path does not need the remote trial");
        test(!fastPlacementAutoArmAllowed(true,true,true,false,0,10,0,7),
            "already armed is not re-armed");
        test(!fastPlacementAutoArmAllowed(true,true,false,false,0,10,7,7),
            "already armed world latch is not re-armed");
        test(!fastPlacementAutoArmAllowed(true,true,false,true,100,150,0,7),
            "trip keeps vanilla timing during the cooldown");
        test(fastPlacementAutoArmAllowed(true,true,false,true,100,300,0,7),
            "trip retries after the bounded cooldown");
        test(!fastPlacementAutoArmAllowed(true,true,false,true,0,999,0,7),
            "missing trip tick cannot bypass the cooldown");
        test(fastPlacementAutoArmAllowed(true,true,false,false,0,10,0,8)
            &&fastPlacementAutoArmAllowed(true,true,false,false,0,10,0,9),
            "each new world has its own one-shot arm latch");
        FastPlacementRemoteFence remoteFence{};
        test(!remoteFence.reserve(0,1,0,0,0,1),"remote no generation");
        test(!remoteFence.reserve(1,0,0,0,0,1),"remote no native tick");
        test(remoteFence.reserve(1,10,1,2,3,1),"remote first native placement");
        test(!remoteFence.reserve(1,10,2,2,3,1),"remote same tick blocked");
        test(!remoteFence.reserve(1,11,2,2,3,1),"remote 1 tick blocked");
        test(!remoteFence.reserve(1,12,2,2,3,1),"remote 2 ticks blocked");
        test(!remoteFence.reserve(1,13,1,2,3,1),"remote same support face blocked");
        test(remoteFence.reserve(1,13,2,2,3,1),"remote distinct support after 3 ticks");
        // Round-3 regression: a native attempt that demonstrably had no effect
        // must release its reservation so it can be retried after the cadence
        // floor instead of starving every later call for 64 ticks.
        FastPlacementPendingFence effectFence;
        test(effectFence.admit(1,10,4,5,6,2,3),"no-effect first attempt reserved");
        test(!effectFence.admit(1,13,4,5,6,2,3),"pending duplicate blocked before release");
        test(effectFence.release(1,4,5,6,2),"reservation released after no native effect");
        test(!effectFence.release(1,4,5,6,2),"second release is a no-op");
        test(effectFence.admit(1,13,4,5,6,2,3),"same target retried after the cadence floor");
        test(!effectFence.admit(1,14,9,9,9,2,3),"release does not erase the global cadence floor");
        test(!effectFence.release(2,4,5,6,2),"release from another world is rejected");
        test(!fastPlacementNativeEffect(false,false),
            "timing write alone without a build clock or block change is not acceleration");
        test(fastPlacementNativeEffect(true,false),"build clock movement proves a native build");
        test(fastPlacementNativeEffect(false,true),"occupied destination proves a native build");
        test(fastPlacementNativeEffectDetailed(false,false,true),
            "BuildContext last-built movement proves a native build without a clock update");
        test(!fastPlacementNativeEffectDetailed(false,false,false),
            "no clock, destination or BuildContext movement is a no-op");
        test(fastPlacementNativeEffectDetailed(true,false,false),
            "clock movement remains sufficient evidence");
        using Clock=FastPlacementClock;
        auto const before=Clock::time_point{std::chrono::milliseconds{1000}};
        auto const forced=Clock::time_point{std::chrono::milliseconds{900}};
        auto const native=Clock::time_point{std::chrono::milliseconds{1100}};
        test(!fastPlacementNativeClockMoved(before,before,before),
            "ambiguous unchanged clock is not native evidence");
        test(!fastPlacementNativeClockMoved(before,forced,forced),
            "trial own clock write is not native evidence");
        test(!fastPlacementNativeClockMoved(before,forced,before),
            "return to original clock is not distinct native evidence");
        test(fastPlacementNativeClockMoved(before,forced,native),
            "distinct post-native clock is evidence");
        test(fastPlacementClockRestore(false,false)==FastPlacementClockRestore::RestoreOriginal,
            "no-op restores original clock");
        test(fastPlacementClockRestore(true,true)==FastPlacementClockRestore::PreserveNative,
            "clock-only native success preserves native clock");
        test(fastPlacementClockRestore(false,true)==FastPlacementClockRestore::SetNow,
            "context-only or block-only success replaces forced clock with now");
        test(fastPlacementPredictionDisposition(0,false,true)==FastPlacementPredictionDisposition::Pending,
            "prediction tick zero stays pending");
        test(fastPlacementPredictionDisposition(1,false,true)==FastPlacementPredictionDisposition::Pending,
            "prediction tick one stays pending");
        test(fastPlacementPredictionDisposition(2,false,true)==FastPlacementPredictionDisposition::Pending,
            "prediction tick two stays pending");
        test(fastPlacementPredictionDisposition(3,true,false)==FastPlacementPredictionDisposition::Matching,
            "matching prediction is retained without ACK");
        test(fastPlacementPredictionDisposition(3,false,true)==FastPlacementPredictionDisposition::Rejected,
            "air at tick three is one rejection");
        test(fastPlacementPredictionDisposition(6,false,true)==FastPlacementPredictionDisposition::Rejected,
            "later still-air observation is rejected");
        test(fastPlacementPredictionDisposition(3,false,false)==FastPlacementPredictionDisposition::Replaced,
            "different block is replacement not server rejection");
        test(fastPlacementPredictionDisposition(10,true,false)==FastPlacementPredictionDisposition::Matching,
            "matching tick ten remains observed");
        test(fastPlacementPredictionDisposition(31,true,false)==FastPlacementPredictionDisposition::Matching,
            "matching tick 31 remains observed");
        test(fastPlacementPredictionDisposition(32,true,false)==FastPlacementPredictionDisposition::Expired,
            "matching tick 32 expires");
        test(fastPlacementPredictionDisposition(32,false,true)==FastPlacementPredictionDisposition::Rejected,
            "air at expiry is still one rejection");
        test(fastPlacementTrialScale(200.f,150.f)>0.74f
            && fastPlacementTrialScale(200.f,150.f)<0.76f,
            "remote trial scale is 150/200");
        test(fastPlacementTrialScale(200.f,50.f)==0.25f,"offline trial scale is 50/200");
        test(fastPlacementTrialScale(0.f,50.f)==1.f,"invalid original delay keeps vanilla scale");
        test(fastPlacementTrialScale(200.f,0.f)==1.f,"invalid trial delay keeps vanilla scale");
        test(fastPlacementTrialScale(100.f,200.f)==1.f,"longer trial delay is never applied");
        test(fastPlacementTrialScale(1000.f,20.f)==0.05f,"trial scale has a bounded floor");
        test(fastPlacementNoEffectStopLimit>=4,"no-effect stop is bounded but not immediate");
        FastPlacementRemoteFence cadenceFence;
        test(cadenceFence.reserve(1,10,1,2,3,1,6),"configurable cadence admits the first placement");
        test(!cadenceFence.reserve(1,15,2,2,3,1,6),"configurable cadence blocks before six ticks");
        test(cadenceFence.reserve(1,16,2,2,3,1,6),"configurable cadence admits at six ticks");
        test(!cadenceFence.reserve(1,17,3,2,3,1,0),"cadence below the safety floor is clamped to three ticks");
        test(!remoteFence.reserve(1,13,2,2,4,1),"remote repeated tick blocked");
        test(remoteFence.reserve(2,1,2,2,3,1),"remote new world resets");
        remoteFence.reset();
        test(remoteFence.reserve(3,1,2,2,3,1),"remote manual reset");
        test(fastPlacementEligibleHeld("minecraft:stone","",false,true,false),
            "remote native block item with null mBlock but block planter accepted");
        test(fastPlacementEligibleHeld("minecraft:unusual_item_name","minecraft:stone",true,false,false),
            "remote native mBlock name resolves valid cube");
        test(!fastPlacementEligibleHeld("minecraft:stone","",false,false,false),
            "nonblock item cannot masquerade as a block");
        test(!fastPlacementEligibleHeld("minecraft:stone","minecraft:stone",true,true,true),
            "empty stack excluded");
        test(fastPlacementFullCube("minecraft:gray_concrete"),"FBP gray concrete full cube");
        test(fastPlacementFullCube("minecraft:dark_oak_planks"),"FBP dark oak plank");
        test(fastPlacementFullCube("minecraft:black_wool"),"FBP wool full cube");
        test(!fastPlacementFullCube("minecraft:stone_brick_stairs"),"FBP stairs not accelerated");
        test(!fastPlacementFullCube("minecraft:stone_brick_wall"),"FBP walls not accelerated");
        test(!fastPlacementFullCube("minecraft:oak_log"),"FBP oriented logs excluded");
        test(!fastPlacementFullCube("minecraft:observer"),"FBP machine excluded");
        test(!fastPlacementFullCube("minecraft:white_glazed_terracotta"),"FBP oriented glazed terracotta excluded");
        test(!fastPlacementFullCube("minecraft:blue_concrete_powder"),"FBP gravity concrete powder excluded");
        test(!fastPlacementFullCube("minecraft:basalt"),"FBP oriented basalt excluded");
        test(fastPlacementFullCube("minecraft:iron_block"),"BDS tested held iron block admitted");
        test(fastPlacementEligibleHeld("minecraft:iron_block","minecraft:iron_block",true,false,false),
            "BDS item admission accepts the exact tested iron block");
        test(fastPlacementFullCube("minecraft:gold_block"),"BDS gold storage block admitted");
        test(fastPlacementFullCube("minecraft:diamond_block"),"BDS diamond storage block admitted");
        test(fastPlacementFullCube("minecraft:netherite_block"),"BDS netherite storage block admitted");
        test(fastPlacementFullCube("minecraft:raw_copper_block"),"BDS raw copper cube admitted");
        test(fastPlacementFullCube("minecraft:deepslate_iron_ore"),"BDS deep ore cube admitted");
        test(!fastPlacementFullCube("minecraft:command_block"),"remote command block not admitted");
        test(!fastPlacementFullCube("minecraft:structure_block"),"remote structure block not admitted");
        test(!fastPlacementFullCube("minecraft:hay_block"),"remote oriented hay excluded");
        test(!fastPlacementFullCube("minecraft:bone_block"),"remote oriented bone excluded");
        test(!fastPlacementFullCube("minecraft:honey_block"),"remote honey excluded");
        test(!fastPlacementFullCube("minecraft:piston"),"remote piston excluded");
        test(fastPlacementFullCube("minecraft:stone"), "FBP stone eligible");
        test(fastPlacementFullCube("minecraft:glass"), "FBP glass eligible");
        test(!fastPlacementFullCube("minecraft:piston"), "FBP piston excluded");
        test(!fastPlacementFullCube("minecraft:oak_stairs"), "FBP stairs excluded");
        test(!fastPlacementFullCube("minecraft:oak_slab"), "FBP slab excluded");
        test(!fastPlacementFullCube("minecraft:oak_trapdoor"), "FBP trapdoor excluded");
        FastPlacementAdmission fbp{true,true,true,true,true,true,true,false,false,false};
        test(fastPlacementAdmitted(fbp), "FBP fullcube native admitted");
        auto denied=fbp;denied.creative=false;
        test(!fastPlacementAdmitted(denied), "FBP survival not yet proven");
        denied=fbp;denied.modifierHeld=true;
        test(!fastPlacementAdmitted(denied), "FBP Flexible placement isolated");
        denied=fbp;denied.competing=true;
        test(!fastPlacementAdmitted(denied), "FBP conflicting owner isolated");
        denied=fbp;denied.interactive=true;
        test(!fastPlacementAdmitted(denied), "FBP interactive support isolated");
        denied=fbp;denied.held=false;
        test(!fastPlacementAdmitted(denied), "FBP physical mouse required");
        FastPlacementBudget fbpBudget{};
        test(fbpBudget.consume(1,2), "FBP first tick native attempt");
        test(fbpBudget.consume(1,2), "FBP second tick native attempt within cap");
        test(!fbpBudget.consume(1,2), "FBP max2 never exceeded");
        test(fbpBudget.consume(1,3), "FBP new native tick reopens budget");
        fbpBudget.reset();
        test(!fbpBudget.consume(1,0), "FBP no zero tick");
        FastClickOptions def{};
        test(validFastClickOptions(def),"default valid");
        test(def.clicksPerTick==1&&def.tickInterval==1,"left click conservative");
        test(validFastClickOptions(FastClickOptions{64,1},64),"right 64 is accepted");
        test(!validFastClickOptions(FastClickOptions{65,1},64),"right 65 is rejected");
        test(!validFastClickOptions(FastClickOptions{9,1},8),"left over eight is rejected");
        test(FastClickCadence{}.due(1,1,true,1,64)==0,"first click remains vanilla at max");
        for(int c=-1;c<=66;++c)for(int i=-1;i<=12;++i) {
            FastClickOptions cfg{c,i,false,false};
            test(validFastClickOptions(cfg,64)==(c>=1&&c<=64&&i>=1&&i<=10),
                "right range 1-64 and tick interval 1-10");
            test(validFastClickOptions(cfg,8)==(c>=1&&c<=8&&i>=1&&i<=10),
                "left range remains 1-8");
        }
        FastClickGate gate{true,true,true,true,true,false,false,false,true,false,false,false};
        gate.itemUsable=true;
        test(fastClickAdmitted(FastClickDecision::RepeatRight,gate),"nonblock item on target allowed");
        auto blockItem=gate;blockItem.blockItem=true;
        test(!fastClickAdmitted(FastClickDecision::RepeatRight,blockItem),"block placement excluded by default");
        blockItem.allowBlockPlacement=true;
        test(fastClickAdmitted(FastClickDecision::RepeatRight,blockItem),"block placement requires explicit opt-in");
        auto airItem=gate;airItem.blockHit=false;
        test(fastClickAdmitted(FastClickDecision::RepeatRight,airItem),"nonblock item air use");
        auto experienceBottle=airItem;
        experienceBottle.itemUsable=true;
        experienceBottle.blockItem=false;
        experienceBottle.longUseAction=false;
        test(fastClickAdmitted(FastClickDecision::RepeatRight,experienceBottle),
            "experience bottle is admitted to the ordinary air-use path");
        experienceBottle.longUseAction=true;
        test(!fastClickAdmitted(FastClickDecision::RepeatRight,experienceBottle),
            "a charge/food-style long use is still protected");
        airItem.airUseAllowed=false;
        test(!fastClickAdmitted(FastClickDecision::RepeatRight,airItem),"air use optional");
        auto holdUse=gate;holdUse.longUseAction=true;
        test(!fastClickAdmitted(FastClickDecision::RepeatRight,holdUse),"long-use charging / food protected");
        test(fastClickAdmitted(FastClickDecision::RepeatLeft,gate),"creative break allowed");
        for(int idx=0;idx<9;++idx){
            auto g=gate;
            switch(idx){
            case 0:g.featureEnabled=false;break;
            case 1:g.gameplay=false;break;
            case 2:g.focused=false;break;
            case 3:g.held=false;break;
            case 4:g.blockItem=true;break;
            case 5:g.itemUsable=false;break;
            case 6:g.interactive=true;break;
            case 7:g.placementOwnerBusy=true;break;
            case 8:g.protectedTool=true;break;
            }
            test(!fastClickAdmitted(FastClickDecision::RepeatRight,g),"right safe gate");
        }
        auto interactive=gate;interactive.interactive=true;interactive.allowInteractive=true;
        test(fastClickAdmitted(FastClickDecision::RepeatRight,interactive),"interactive opt-in");
        auto survival=gate;survival.creative=false;
        test(!fastClickAdmitted(FastClickDecision::RepeatLeft,survival),"survival vanilla");
        survival.allowSurvival=true;
        test(fastClickAdmitted(FastClickDecision::RepeatLeft,survival),"survival opt-in");
        test(!fastClickAdmitted(FastClickDecision::NoAction,gate),"no action");
        for(unsigned interval=1;interval<=10;++interval) {
            FastClickCadence c{};
            test(c.due(3,1,true,interval,8)==0,"first click vanilla");
            for(std::uint64_t tick=2;tick<42;++tick) {
                test(c.due(3,tick,true,interval,8)==((tick-1)%interval==0?8u:0u),"tick throttle");
                test(c.due(3,tick,true,interval,8)==0,"same tick dedup");
            }
            test(c.due(3,42,false,interval,8)==0,"released");
            test(c.due(3,43,true,interval,8)==0,"new press");
            test(c.due(4,44,true,interval,8)==0,"world change");
        }
        {
            FastClickCadence c;
            test(c.due(10,100,true,1,64)==0,"first 64 click tick is vanilla");
            test(c.due(10,101,true,1,64)==64,"64 extra native uses per tick");
            test(c.due(10,102,true,1,65)==64,"native burst clamp is 64");
            test(c.due(10,102,true,1,64)==0,"same tick stays deduplicated");
        }
        RuntimeConfig config{};
        test(featureCount==31,"31 persisted feature slots");
        test(!config.fastRightClick&&!config.fastLeftClick,"default off");
        test(config.fastRightClickOptions.clicksPerTick==8,"new right default eight");
        test(config.fastLeftClickOptions.clicksPerTick==1,"left default preserved");
        test(validRuntimeConfig(config),"default valid runtime config");
        config.fastLeftClickOptions.clicksPerTick=9;
        test(!validRuntimeConfig(config),"bad options rejected");
        config.fastLeftClickOptions.clicksPerTick=4;
        config.fastRightClickOptions.clicksPerTick=64;
        test(validRuntimeConfig(config),"high-throughput right config accepted");
        config.fastRightClickOptions.clicksPerTick=65;
        test(!validRuntimeConfig(config),"high-throughput right overflow rejected");
        config.fastRightClickOptions.clicksPerTick=16;
        config.fastRightClick=true;config.fastLeftClick=true;
        // Round 5 quarantines these modules behind the explicit opt-in; this
        // test keeps asserting their independent runtime gates once opted in.
        config.experimentalFeaturesEnabled=true;
        auto s=runtimeSettings(config,kAllRenderPasses,featureRegistryBit(29)|featureRegistryBit(30));
        test(s.on(Feature::FastRightClick)&&s.on(Feature::FastLeftClick),"separate module gates");
        test(!s.on(Feature::FlexibleBlockPlacement)&&!s.on(Feature::AccurateBlockPlacement),"other placement modes unchanged");
        std::cout<<"Fast clicks: "<<n<<" PASS\n";
        return 0;
    } catch(...) {return 1;}
}
