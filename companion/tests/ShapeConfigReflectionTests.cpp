#include "core/RuntimePolicy.h"
#include "runtime/ConfigCodec.h"
#include <iostream>
#include <stdexcept>
using namespace praxis::companion;
int main() {
    int checks{};
    auto require=[&](bool value,char const* message){++checks;if(!value)throw std::runtime_error(message);};
    try {
        RuntimeConfig config;
        config.shapeOverlay.enabled=true;
        config.shapeOverlay.selectedShape=1;
        config.shapeOverlay.legacySingleShape=false;
        config.shapeOverlay.shapes.clear();
        config.shapeOverlay.shapes.push_back(ShapeDefinition{});
        config.shapeOverlay.shapes.push_back(ShapeDefinition{});
        config.shapeOverlay.shapes[0].name="spawn ring";
        config.shapeOverlay.shapes[0].enabled=true;
        config.shapeOverlay.shapes[0].followPlayer=false;
        config.shapeOverlay.shapes[0].x=120.5f;
        config.shapeOverlay.shapes[0].y=64.f;
        config.shapeOverlay.shapes[0].z=-30.25f;
        config.shapeOverlay.shapes[0].kind=static_cast<int>(ShapeKind::Cylinder);
        config.shapeOverlay.shapes[0].mode=static_cast<int>(ShapeRenderMode::FullBlock);
        config.shapeOverlay.shapes[0].radius=24.f;
        config.shapeOverlay.shapes[0].height=8.f;
        config.shapeOverlay.shapes[0].segments=32;
        config.shapeOverlay.shapes[0].axis=static_cast<int>(ShapeAxis::East);
        config.shapeOverlay.shapes[0].snap=static_cast<int>(ShapeBlockSnap::Corner);
        config.shapeOverlay.shapes[0].color=0xAABBCCDDu;
        config.shapeOverlay.blockGridEnabled=true;
        config.shapeOverlay.blockGridRadius=9;
        config.shapeOverlay.blockGridMode=static_cast<int>(BlockGridMode::NonAir);
        config.shapeOverlay.blockGridVerticalRadius=7;
        config.shapeOverlay.slimeChunks.enabled=true;
        config.shapeOverlay.slimeChunks.radiusChunks=9;
        config.shapeOverlay.slimeChunks.minY=-32;
        config.shapeOverlay.slimeChunks.maxY=96;
        config.shapeOverlay.heightmap.enabled=true;
        config.shapeOverlay.heightmap.radius=31;
        config.shapeOverlay.heightmap.colorMode=1;
        config.shapeOverlay.simulation.enabled=true;
        config.shapeOverlay.simulation.useClientTickRange=false;
        config.shapeOverlay.simulation.manualSimulationChunks=7;
        config.shapeOverlay.structures.enabled=true;
        config.shapeOverlay.structures.manualEnabled=true;
        config.shapeOverlay.structures.manualMinX=-5;
        config.shapeOverlay.structures.manualMaxX=45;
        config.shapeOverlay.shapes[1].name="box";
        config.shapeOverlay.shapes[1].enabled=false;
        config.shapeOverlay.shapes[1].kind=static_cast<int>(ShapeKind::Box);
        config.lightOptions.numberMode=3;
        config.lightOptions.markerMode=2;
        config.informationOptions.blockInfoScale=1.5f;
        config.informationOptions.blockInfoOffsetY=12.f;
        config.lightOptions.markerMode=2;
        config.lightOptions.densityStep=3;
        config.lightOptions.depthTest=false;
        config.redstoneOptions.thresholdColors=false;
        auto json=ll::reflection::serialize<ConfigJson>(config);
        require(json.has_value(),"serialize RuntimeConfig with named shapes");
        auto parsed=*json;
        require(parsed.contains("shapeOverlay")&&parsed["shapeOverlay"].contains("shapes"),
            "named shape array is present in the document");
        require(parsed["shapeOverlay"]["shapes"].size()==config.shapeOverlay.shapes.size(),
            "dynamic shape list keeps its persisted extent");
        RuntimeConfig round;
        require(ll::reflection::deserialize(round,parsed).has_value(),"deserialize RuntimeConfig");
        require(round.shapeOverlay.shapes[0].name=="spawn ring"
            &&round.shapeOverlay.shapes[0].x==120.5f
            &&round.shapeOverlay.shapes[0].kind==static_cast<int>(ShapeKind::Cylinder)
            &&round.shapeOverlay.shapes[0].mode==static_cast<int>(ShapeRenderMode::FullBlock)
            &&round.shapeOverlay.shapes[0].axis==static_cast<int>(ShapeAxis::East)
            &&round.shapeOverlay.shapes[0].snap==static_cast<int>(ShapeBlockSnap::Corner)
            &&round.shapeOverlay.shapes[0].color==0xAABBCCDDu,"named shape fields round-trip");
        require(round.shapeOverlay.blockGridEnabled&&round.shapeOverlay.blockGridRadius==9,
            "block grid options round-trip");
        require(round.shapeOverlay.blockGridMode==static_cast<int>(BlockGridMode::NonAir)
            &&round.shapeOverlay.blockGridVerticalRadius==7,"3D block grid mode round-trips");
        require(round.shapeOverlay.slimeChunks.enabled&&round.shapeOverlay.slimeChunks.radiusChunks==9
            &&round.shapeOverlay.slimeChunks.minY==-32&&round.shapeOverlay.slimeChunks.maxY==96,
            "slime chunk options round-trip");
        require(round.shapeOverlay.heightmap.enabled&&round.shapeOverlay.heightmap.radius==31
            &&round.shapeOverlay.heightmap.colorMode==1,"heightmap options round-trip");
        require(round.shapeOverlay.simulation.enabled&&!round.shapeOverlay.simulation.useClientTickRange
            &&round.shapeOverlay.simulation.manualSimulationChunks==7,
            "simulation overlay options round-trip");
        require(round.shapeOverlay.structures.enabled&&round.shapeOverlay.structures.manualEnabled
            &&round.shapeOverlay.structures.manualMinX==-5
            &&round.shapeOverlay.structures.manualMaxX==45,"structure overlay options round-trip");
        require(round.shapeOverlay.shapes[1].name=="box"
            &&!round.shapeOverlay.shapes[1].enabled,"independent shape toggle round-trips");
        require(round.informationOptions.blockInfoScale==1.5f
            &&round.informationOptions.blockInfoOffsetY==12.f,"Jade panel options round-trip");
        require(round.lightOptions.markerMode==2&&round.lightOptions.numberMode==3
            &&round.lightOptions.densityStep==3
            &&!round.lightOptions.depthTest,"light presentation options round-trip");
        require(!round.redstoneOptions.thresholdColors,"redstone presentation options round-trip");
        require(validRuntimeConfig(round),"round-tripped config is valid");
        // Old config layout: one flat shape, no named array.
        auto legacy=parsed;
        legacy["shapeOverlay"]=ConfigJson::object();
        legacy["shapeOverlay"]["enabled"]=true;
        legacy["shapeOverlay"]["kind"]=3;
        legacy["shapeOverlay"]["radius"]=20.f;
        RuntimeConfig migrated;
        require(decodeRuntimeConfig(legacy,migrated),"legacy shape document decodes");
        require(migrated.shapeOverlay.legacySingleShape,
            "old single shape is preserved behind the legacy flag");
        // Previous Praxis builds persisted exactly eight named shapes and did
        // not have axis/snap. The decoder pads the array and fills the new
        // per-shape defaults instead of rejecting the profile.
        auto oldArray=parsed;
        auto compact=oldArray["shapeOverlay"]["shapes"];
        while(compact.size()>8)compact.erase(compact.size()-1);
        compact[0].erase("axis");
        compact[0].erase("snap");
        oldArray["shapeOverlay"]["shapes"]=compact;
        RuntimeConfig padded;
        require(decodeRuntimeConfig(oldArray,padded),"eight-shape document decodes");
        require(padded.shapeOverlay.shapes.size()==8,
            "dynamic shape list preserves the old eight entries");
        require(padded.shapeOverlay.shapes[0].axis==static_cast<int>(ShapeAxis::Up)
            &&padded.shapeOverlay.shapes[0].snap==static_cast<int>(ShapeBlockSnap::Center),
            "new shape defaults are filled for an old entry");
        std::cout<<"Config shape reflection checks: "<<checks<<" PASS\n";
        return 0;
    } catch(std::exception const& error) {
        std::cerr<<error.what()<<'\n';return 1;
    }
}
