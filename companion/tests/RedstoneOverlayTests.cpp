#include "core/RedstoneOverlayPolicy.h"
#include <iostream>
#include <stdexcept>

using namespace praxis::companion;
int main() {
    int checks{};
    auto require=[&](bool condition,char const* message){
        ++checks;if(!condition)throw std::runtime_error(message);
    };
    try {
        require(isRedstoneDust("minecraft:redstone_wire"),"namespaced wire classification");
        require(isRedstoneDust("redstone_wire"),"plain wire classification");
        require(!isRedstoneDust("minecraft:repeater"),"repeater not labelled as dust");
        require(!isRedstoneDust("minecraft:redstone_block"),"power block not labelled as dust");
        require(isRedstoneComparator("minecraft:powered_comparator"),"powered comparator classification");
        require(isRedstoneComparator("minecraft:unpowered_comparator"),"unpowered comparator classification");
        require(isRedstoneComparator("minecraft:comparator"),"modern comparator classification");
        require(!isRedstoneComparator("minecraft:repeater"),"repeater not labelled as comparator");
        require(isRedstoneRepeater("minecraft:powered_repeater"),"powered repeater classification");
        require(isRedstoneRepeater("minecraft:unpowered_repeater"),"unpowered repeater classification");
        require(isRedstoneRepeater("powered_repeater") && isRedstoneRepeater("unpowered_repeater"),
                "plain vanilla repeater variants");
        require(isRedstoneRepeater("minecraft:repeater"),"modern repeater classification");
        require(!isRedstoneRepeater("custom:powered_repeater")
                && !isRedstoneRepeater("minecraft:powered_comparator"),"unproven repeater types excluded");
        require(isRedstoneTorch("minecraft:redstone_torch"),"lit redstone torch classification");
        require(isRedstoneTorch("minecraft:unlit_redstone_torch"),"unlit redstone torch classification");
        require(isRedstoneTorch("redstone_torch") && isRedstoneTorch("unlit_redstone_torch"),
                "plain vanilla redstone torch variants");
        require(!isRedstoneTorch("minecraft:torch") && !isRedstoneTorch("minecraft:soul_torch")
                && !isRedstoneTorch("custom:redstone_torch")
                && !isRedstoneTorch("minecraft:redstone_torch_extra"),"nonvanilla and regular torches excluded");
        require(validRedstonePower(0),"wire power zero");
        require(validRedstonePower(15),"wire power fifteen");
        require(!validRedstonePower(-1)&&!validRedstonePower(16),"invalid power rejected");
        RedstoneOverlayOptions options;
        RedstoneSample before{-17,64,-1,0};
        RedstoneSample after=before;after.power=15;
        require(before!=after,"live power mutation changes cached sample");
        require(redstoneInRange(before,-17,64,-1,options),"current position kept");
        require(redstoneInRange(before,-1,68,15,options),"inclusive range kept");
        require(!redstoneInRange(before,0,64,-1,options),"horizontal prune");
        require(!redstoneInRange(before,-17,69,-1,options),"vertical prune");
        {
            RedstoneOverlayOptions filtered;
            require(validRedstoneOverlayOptions(filtered),"default redstone filter valid");
            require(displayRedstonePower(0,filtered)&&displayRedstonePower(15,filtered),
                    "default filter shows the full signal range");
            filtered.minPower=1;filtered.maxPower=14;
            require(!displayRedstonePower(0,filtered)&&!displayRedstonePower(15,filtered),
                    "configured bounds hide out-of-range signals");
            require(displayRedstonePower(7,filtered),"configured bounds keep in-range signals");
            filtered.maxPower=0;
            require(!validRedstoneOverlayOptions(filtered),"inverted power range rejected");
            require(!displayRedstonePower(7,filtered),"invalid redstone options fail closed");
        }
        {
            require(redstonePowerColor(0,true)!=redstonePowerColor(15,true),
                    "power colours distinguish zero and full signal");
            require(redstonePowerColor(7,false)==redstonePowerColor(1,false),
                    "white fallback keeps one glyph colour");
            require(redstoneDensityAccepts(4,5,6,1),"density step one keeps every device");
            int accepted{};
            for(int x=0;x<64;++x)accepted+=redstoneDensityAccepts(x,5,6,4)?1:0;
            require(accepted>0&&accepted<64,"density step thins the field spatially");
            RedstoneOverlayOptions markerOptions;
            markerOptions.densityStep=8;
            markerOptions.surfaceOffset=0.05f;
            require(validRedstoneOverlayOptions(markerOptions),"new presentation options are valid");
            markerOptions.surfaceOffset=2.f;
            require(!validRedstoneOverlayOptions(markerOptions),"out-of-range surface offset rejected");
        }
        std::cout<<"Redstone overlay checks: "<<checks<<" PASS\n";
        return 0;
    } catch(std::exception const& error){std::cerr<<error.what()<<'\n';return 1;}
}
