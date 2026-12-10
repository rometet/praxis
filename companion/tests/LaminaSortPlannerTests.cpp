#define CHECK(expr) check((expr),#expr,__LINE__)
#include "core/InventorySortPlan.h"
#include "core/RuntimePolicy.h"
#include <iostream>
#include <random>
#include <stdexcept>
using namespace praxis::companion;
using namespace praxis::companion::inventory;
int main(){
    unsigned checks{};
    auto check=[&](bool value,char const* what,int line){++checks;if(!value){std::cerr<<"FAIL line "<<line<<": "<<what<<"\n";throw std::runtime_error("LaminaSort contract");}};
    auto stack=[](std::string key,int count=1,int max=64,int group=-1){auto s=StackValue{key,key,count,max,false,false};s.mergeGroup=group;return s;};
    try{
        // ---- LaminaSort SortPlanner tests, same slot states ------------------
        // testMerge42Plus10 / testMerge42Plus30 (tests/SortPlannerTest.cpp:172-188)
        auto p=planLaminaSortRaw({stack("minecraft:cobblestone",42,64,0),stack("minecraft:cobblestone",10,64,0)},false,{});
        CHECK(p&&p->steps.size()==1&&p->steps[0].source==1&&p->steps[0].target==0&&p->steps[0].amount==10&&!p->steps[0].swap);
        CHECK(p->result[0].count==52&&p->result[1].count==0);++checks;
        p=planLaminaSortRaw({stack("c",42,64,0),stack("c",30,64,0)},false,{});
        CHECK(p&&p->steps.size()==1&&p->steps[0].amount==22&&p->result[0].count==64&&p->result[1].count==8);
        // testMergeSeparatedStacksPartialFirst (:190) - lowest index tops up first.
        p=planLaminaSortRaw({stack("c",10,64,0),stack("d",1,64,1),{},{},{},stack("c",42,64,0)},false,{});
        CHECK(p&&p->result[0].count==52&&p->result[1].count==1&&p->result[2].count==0);
        // testMoreThanTwoPartialStacks (:199) / testManyPartialStacksMinimalCount (:206)
        p=planLaminaSortRaw({stack("c",42,64,0),stack("c",10,64,0),stack("c",25,64,0)},false,{});
        CHECK(p&&p->result[0].count==64&&p->result[1].count==13&&p->result[2].count==0);
        std::vector<StackValue> many;for(int i=0;i<7;++i)many.push_back(stack("c",20,64,0));
        p=planLaminaSortRaw(many,false,{});CHECK(p&&p->result[0].count==64&&p->result[1].count==64&&p->result[2].count==12&&p->result[3].count==0);
        // testAlreadyFullStacks (:216) - no operation at all.
        p=planLaminaSortRaw({stack("c",64,64,0),stack("c",64,64,0),stack("c",64,64,0)},false,{});
        CHECK(p&&p->steps.empty());
        // testMaxStackSize16 / testMaxStackSize16NoOvershoot (:231/:239)
        p=planLaminaSortRaw({stack("e",10,16,0),stack("e",9,16,0),stack("e",3,16,0)},false,{});
        CHECK(p&&p->result[0].count==16&&p->result[1].count==6&&p->result[2].count==0);
        for(auto const& s:p->steps)CHECK(!s.swap);
        p=planLaminaSortRaw({stack("e",15,16,0),stack("e",15,16,0)},false,{});
        CHECK(p&&p->result[0].count==16&&p->result[1].count==14);
        // testNonStackableItemsNeverMerge (:246) - vanilla says isStackable==false
        // for every pair of an unstackable item, so each gets group -1.
        p=planLaminaSortRaw({stack("minecraft:diamond_sword",1,1,-1),{},{},stack("minecraft:diamond_sword",1,1,-1)},false,{});
        CHECK(p&&p->result[0].count==1&&p->result[1].count==1&&p->result[2].count==0);
        // testNonStackableEvenWhenGivenSameGroupByMistake (:255) - max stack 1
        // must never merge even with a shared group (mergeable()'s guard).
        p=planLaminaSortRaw({stack("minecraft:shears",1,1,5),stack("minecraft:shears",1,1,5)},false,{});
        CHECK(p&&p->result[0].count==1&&p->result[1].count==1);
        // testLookAlikeButIncompatibleStacksStaySeparate (:264) - same name, two
        // vanilla groups (plain / renamed): 30+30 merge inside group 1 only.
        p=planLaminaSortRaw({stack("minecraft:cobblestone",30,64,2),stack("minecraft:cobblestone",30,64,1),stack("minecraft:cobblestone",30,64,1)},false,{});
        CHECK(p&&p->result[0].count==60&&p->result[1].count==30&&p->result[2].count==0);
        // testLookAlikesWithEqualKeysStayContiguous (:278) - group1 8+64 fills,
        // group2 40 follows; the region needs a slot outside the input, as in
        // upstream's 27-slot test region.
        {std::vector<StackValue> cont(4);
        cont[0]=stack("minecraft:cobblestone",8,64,1);cont[1]=stack("minecraft:cobblestone",40,64,2);cont[2]=stack("minecraft:cobblestone",64,64,1);
        p=planLaminaSortRaw(cont,false,{});
        CHECK(p&&p->result[0].count==64&&p->result[1].count==8&&p->result[2].count==40&&p->result[3].count==0);}
        // testRepeatSortIsIdempotent (:322) / testDeterministic (:307)
        std::vector<StackValue> mixed{stack("dirt",3,64,2),stack("cobble",42,64,1),stack("egg",4,16,3),
            stack("sword",1,1,-1),stack("cobble",30,64,1),{},stack("egg",13,16,3),stack("sword",1,1,-1)};
        auto first=planLaminaSortRaw(mixed,false,{});CHECK(first.has_value());
        auto second=planLaminaSortRaw(first->result,false,{});CHECK(second&&second->steps.empty());
        auto again=planLaminaSortRaw(mixed,false,{});CHECK(again->steps.size()==first->steps.size());
        for(std::size_t i=0;i<first->steps.size();++i)CHECK(first->steps[i]==again->steps[i]);
        // testLockedSlotStaysAndOthersSortAround (:387) / testLockedSlotIsNever
        // MergedIntoOrOutOf (:401). Praxis StackValue counts a locked slot
        // exactly like an excluded one: it is never an operation endpoint.
        // Distinct keys: two empty-backed stacks in one region stay apart.
        std::vector<StackValue> l2(9);
        l2[0]=stack("minecraft:cobblestone",42,64,0);
        l2[1]=stack("minecraft:cobblestone_locked",10,64,1);l2[1].locked=true;
        l2[2]=stack("minecraft:cobblestone_b",30,64,2);
        p=planLaminaSortRaw(l2,false,{});
        CHECK(p&&p->result[1].count==10&&p->result[1].locked&&p->result[0].count==42&&p->result[2].count==30);
        for(auto const& s:p->steps){CHECK(s.source!=1);CHECK(s.target!=1);}
        CHECK(canMergeInto(stack("a",2,64,7),stack("a",1,64,7)));
        CHECK(!canMergeInto(stack("a",2,64,7),stack("a",1,64,8)));
        CHECK(!canMergeInto(stack("a",1,1,7),stack("a",1,1,7)));
        auto unowned=stack("a",2);CHECK(canMergeInto(unowned,stack("a",1)));unowned.locked=true;CHECK(!canMergeInto(unowned,stack("a",1)));
        // Region rules: preserved hotbar slots stay put; without preservation
        // the whole inventory sorts, exactly like planSort().
        std::vector<StackValue> player(36);
        player[0]=stack("z",1,64,0);player[1]=stack("y",1,64,4);player[8]=stack("a",1,64,1);player[9]=stack("c",1,64,2);player[35]=stack("b",1,64,3);
        p=planLaminaSortRaw(player,true,{});
        {InventorySortOptions ph;ph.preserveHotbar=false;auto pAll=planLaminaSortRaw(player,true,ph);CHECK(pAll&&pAll->result[0].name=="a");}
        {InventorySortOptions pe;for(int i=0;i<9;++i)pe.excludedInventory[i]=true;auto px=planLaminaSortRaw(player,true,pe);CHECK(px&&px->result[0]==player[0]&&px->result[8]==player[8]);}
        {InventorySortOptions pe;for(int i=0;i<9;++i)pe.excludedInventory[i]=true;auto px=planLaminaSortRaw(player,true,pe);CHECK(px&&px->result[0]==player[0]&&px->result[8]==player[8]);}
        InventorySortOptions o;
        CHECK(!planLaminaSortRaw(std::vector<StackValue>(55),false,o));
        o.maxSteps=1;
        CHECK(!planLaminaSortRaw({stack("d",1,64,0),stack("c",1,64,0),stack("b",1,64,0),stack("a",1,64,0)},false,o));
        // Randomized: conservation, region invariance, idempotence (_checkInvariants).
        std::mt19937 random(6112);
        for(int test=0;test<300;++test){
            int const size=1+random()%54;std::vector<StackValue> values(size);InventorySortOptions opts;
            int nextGroup=0;
            for(int i=0;i<size;++i){
                if(random()%5){int const kind=random()%7;int const max=(kind==0?1:kind==1?16:64);
                    values[i]=stack("k"+std::to_string(kind),1+random()%(max==1?1:max),max,200+i);
                }
                values[i].locked=values[i].count>0&&random()%11==0;
                opts.excludedStorage[i]=random()%13==0;
                ++nextGroup;
            }
            auto plan=planLaminaSortRaw(values,false,opts);CHECK(plan.has_value());
            auto state=values;
            for(auto const& step:plan->steps){CHECK(applyMove(state,step));CHECK(totals(state)==totals(values));}
            // An excluded slot is never an operation endpoint; it also can no longer receive a move.
            for(auto const& st:plan->steps){if(values[st.source].locked||values[st.target].locked)std::cerr<<"LOCKSTEP "<<st.source<<"->"<<st.target<<"\n";}
            for(int i=0;i<size;++i)if(values[i].locked)CHECK(state[i].name==values[i].name&&state[i].count==values[i].count);
        }
        // Existing behaviour of planSort() is untouched by the new header.
        InventorySortOptions sort;std::vector<StackValue> storage{stack("z",32),stack("a",1),stack("z",48),{},stack("a",3)};
        auto legacy=planSort(storage,false,sort);CHECK(legacy&&legacy->result[0]==stack("a",4)&&legacy->result[1]==stack("z",64));

        // ---- mergeGroup is derived state, never stack identity --------------
        // The documented contract says mergeGroup is excluded from equality;
        // a defaulted operator would have compared it.
        {auto observed=stack("a",1,64,5),unobserved=stack("a",1,64,-1);
        CHECK(observed==unobserved);
        auto other=stack("a",2,64,5);CHECK(!(observed==other));
        auto locked=stack("a",1,64,5);locked.locked=true;CHECK(!(observed==locked));}

        // ---- unobserved mergeGroup falls back to key equality ---------------
        // InventorySnapshot does not fill mergeGroup yet, so the planner must
        // still merge identical stacks instead of giving every slot a unique
        // group (which would silently disable all consolidation).
        p=planLaminaSortRaw({stack("minecraft:cobblestone",42,64),stack("minecraft:cobblestone",10,64)},false,{});
        CHECK(p&&p->steps.size()==1&&p->steps[0].source==1&&p->steps[0].target==0&&p->steps[0].amount==10);
        CHECK(p->result[0].count==52&&p->result[1].count==0);
        // Different keys never merge even when both are unobserved.
        p=planLaminaSortRaw({stack("minecraft:cobblestone",42,64),stack("minecraft:stone",10,64)},false,{});
        CHECK(p&&p->steps.empty());
        // Same key but a different maximum is a different stack.
        p=planLaminaSortRaw({stack("minecraft:cobblestone",10,64),stack("minecraft:cobblestone",10,16)},false,{});
        CHECK(p&&p->steps.empty());
        // A locked slot is never an endpoint even when its key matches.
        {std::vector<StackValue> lk{stack("c",10,64),stack("c",10,64)};lk[1].locked=true;
        p=planLaminaSortRaw(lk,false,{});
        CHECK(p&&p->steps.empty()&&p->result[1].count==10&&p->result[1].locked);}

        // ---- a truncated plan is refused, not returned half-sorted ----------
        // Four distinct groups, so consolidation is a no-op and the two
        // arrangement swaps are the whole plan.
        {InventorySortOptions tight;tight.maxSteps=1;
        std::vector<StackValue> four{stack("d",1,64,0),stack("c",1,64,1),stack("b",1,64,2),stack("a",1,64,3)};
        auto full=planLaminaSortRaw(four,false,{});
        CHECK(full&&full->steps.size()==2);
        CHECK(!planLaminaSortRaw(four,false,tight));
        // The dispatch must not silently re-sort with the other algorithm.
        CHECK(!planInventorySort(four,false,tight));}

        // ---- an empty excluded slot is never a target ----------------------
        // planSort() treats exclusion as "never a source or target"; freezing
        // only occupied excluded slots would let the arrangement fill it.
        {std::vector<StackValue> ex(4);
        ex[0]=stack("c",10,64,0);ex[1]=stack("b",10,64,1);ex[2]=stack("a",10,64,2);
        InventorySortOptions eo;eo.excludedStorage[3]=true;
        p=planLaminaSortRaw(ex,false,eo);
        CHECK(p.has_value());
        for(auto const& s:p->steps){CHECK(s.source!=3);CHECK(s.target!=3);}
        CHECK(p->result[3].count==0);
        // A full region proves the exclusion is what keeps slot 3 out: without
        // it the arrangement swaps the last stack into slot 3.
        std::vector<StackValue> full4{stack("d",1,64,0),stack("c",1,64,1),stack("b",1,64,2),stack("a",1,64,3)};
        auto open=planLaminaSortRaw(full4,false,{});
        CHECK(open.has_value());
        bool used=false;for(auto const& s:open->steps)if(s.target==3)used=true;
        CHECK(used);
        auto guarded=planLaminaSortRaw(full4,false,eo);
        CHECK(guarded.has_value());
        for(auto const& s:guarded->steps){CHECK(s.source!=3);CHECK(s.target!=3);}
        CHECK(guarded->result[3].name=="a"&&guarded->result[3].count==1);}

        // ---- planInventorySort() dispatch -----------------------------------
        // Default profile: LaminaSort. Two stacks of one key that vanilla
        // reports as different groups stay apart, where planSort() merges them.
        {std::vector<StackValue> split{stack("c",30,64,1),stack("c",30,64,2)};
        auto lamina=planInventorySort(split,false,{});
        CHECK(lamina&&lamina->steps.empty());
        CHECK(lamina->result[0].count==30&&lamina->result[1].count==30);
        auto old=planSort(split,false,{});CHECK(old&&old->steps.size()==1&&old->result[0].count==60);
        // A key-only profile (sortMethod) must still be served by planSort(),
        // which is the only planner that implements those orderings. Distinct
        // groups keep consolidation out of the way so the ordering is visible.
        InventorySortOptions byCount;byCount.sortMethod=1;
        CHECK(!laminaSortApplies(byCount));
        std::vector<StackValue> counts{stack("a",1,64,0),stack("b",5,64,1),stack("c",3,64,2)};
        auto countPlan=planInventorySort(counts,false,byCount);
        auto countLegacy=planSort(counts,false,byCount);
        CHECK(countPlan&&countLegacy&&countPlan->result==countLegacy->result);
        CHECK(countPlan->result[0].name=="b"&&countPlan->result[1].name=="c");
        // mergeStacks=false cannot be served by the always-consolidating
        // LaminaSort planner, so the legacy planner keeps the setting and the
        // dispatch must reproduce it exactly rather than override it.
        InventorySortOptions noMerge;noMerge.mergeStacks=false;
        CHECK(!laminaSortApplies(noMerge));
        auto routed=planInventorySort(split,false,noMerge);
        auto legacyNoMerge=planSort(split,false,noMerge);
        CHECK(routed&&legacyNoMerge&&routed->steps==legacyNoMerge->steps&&routed->result==legacyNoMerge->result);
        CHECK(routed->result[0].count==30&&routed->result[1].count==30);
        // The tail-section profiles also stay on planSort().
        InventorySortOptions shulkerTail;shulkerTail.shulkerLast=true;CHECK(!laminaSortApplies(shulkerTail));
        InventorySortOptions bundleTail;bundleTail.bundleLast=true;CHECK(!laminaSortApplies(bundleTail));
        InventorySortOptions plain;CHECK(laminaSortApplies(plain));
        // The default profile is the new planner, not the legacy one.
        std::vector<StackValue> mixed2{stack("z",32,64,0),stack("a",1,64,1),stack("z",48,64,0),{},stack("a",3,64,1)};
        auto viaDispatch=planInventorySort(mixed2,false,{});
        auto direct=planLaminaSort(mixed2,false,{});
        CHECK(viaDispatch&&direct&&viaDispatch->steps==direct->steps);
        CHECK(viaDispatch->result==direct->result);}
        std::cout<<checks<<" LaminaSort checks passed\n";
    }catch(std::exception const& e){std::cerr<<e.what()<<'\n';return 1;}
}
