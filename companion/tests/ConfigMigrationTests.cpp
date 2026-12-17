#include "core/RuntimePolicy.h"
#include "core/LegacyPlayScreenPolicy.h"
#include "runtime/ConfigMigration.h"
#include "support/SdkCodecApi.h"
#include "runtime/ConfigCodec.h"
#include <iostream>
#include <stdexcept>
using namespace praxis::companion;
using Json=nlohmann::ordered_json;
int main(){
 unsigned checks{};auto check=[&](bool v,char const* m){++checks;if(!v)throw std::runtime_error(m);};
 try {
   check(featureCount==31 && static_cast<unsigned>(Feature::WeatherChanger)==8
   && static_cast<unsigned>(Feature::Hitbox)==9 && static_cast<unsigned>(Feature::ToolProtection)==10
   && static_cast<unsigned>(Feature::WeaponSwitch)==11 && static_cast<unsigned>(Feature::HandRestock)==12
   && static_cast<unsigned>(Feature::InventorySort)==13 && static_cast<unsigned>(Feature::InventoryTransfer)==14,"fixed slot contract");
  for(unsigned card=0;card<8;++card)check(favoriteSlotForCard(card,Feature::Zoom)==card,"legacy favorite card bits preserved");
  check(favoriteSlotForCard(8,Feature::ToolProtection)==10,"new favorite uses feature slot");
  RuntimeConfig expected;
  check(!expected.fastBlockPlacement,"FBP opt-in defaults OFF in legacy config");
  expected.toolProtection=true;expected.toolProtectionOptions={42,17,true,false};
  expected.weaponSwitch=true;expected.weaponSwitchOptions={2,true,false,false,false};
  expected.handRestock=true;expected.handRestockOptions={13,800,true,false};
  expected.inventorySort=true;expected.inventorySortOptions={false,false,82};
  expected.inventorySortOptions.excludedInventory[0]=expected.inventorySortOptions.excludedInventory[35]=true;
  expected.inventorySortOptions.excludedStorage[0]=expected.inventorySortOptions.excludedStorage[53]=true;
  expected.inventoryTransfer=true;expected.inventoryTransferOptions={false,true,false,true,false,false,true};
  expected.fullbright=true;expected.brightness=12;expected.guiStyle.fontFamily=2;expected.guiStyle.fontSize=22.f;expected.guiStyle.legacyPlayScreen=true;
  expected.informationOptions.hudLayouts.tabTps[1]={true,17,-25,1.4f,8};
  expected.informationOptions.bundlePreview=true;expected.zoomModifiers=1;expected.mapToggleModifiers=4;
  expected.hitboxOptions={true,true,false,120,128,0x12345678};
  expected.shapeOverlay.shapes[0].name="日本語の球";
  for(unsigned length:{7u,8u,9u,10u,15u,16u,24u,32u}){
   auto legacy=expected;legacy.keybinds.resize(length);legacy.keybindModifiers.resize(length,8);legacy.timeChanger=length>=8;legacy.weatherChanger=length>=9;
   legacy.favoriteModules=registryMask(length);
   for(unsigned i=0;i<length;++i){legacy.keybinds[i]='A'+i;legacy.keybindModifiers[i]=i%9;}
   auto document=ll::reflection::serialize<Json>(legacy).value();document.erase("featureSlotSchema");
   while(document["keybinds"].size()>length)document["keybinds"].erase(document["keybinds"].size()-1);
   while(document["keybindModifiers"].size()>length)document["keybindModifiers"].erase(document["keybindModifiers"].size()-1);
   check(normalizeFeatureKeybinds(document),"legacy/current layout accepted");
   check(document["keybinds"].size()==std::max(featureCount,length) && document["keybindModifiers"].size()==std::max(featureCount,length),"all arrays padded consistently");
   legacy.keybinds.resize(std::max(featureCount,length),0);legacy.keybindModifiers.resize(std::max(featureCount,length),8);
   if(length<=static_cast<unsigned>(Feature::FlexibleBlockPlacement))
    legacy.keybinds[static_cast<unsigned>(Feature::FlexibleBlockPlacement)]='P';
   RuntimeConfig loaded;auto merged=typedConfigDocument(document,ll::reflection::serialize<Json>(loaded).value());
   ll::reflection::deserialize(loaded,merged).value();
   check(validRuntimeConfig(loaded) && ll::reflection::serialize<Json>(loaded).value()==ll::reflection::serialize<Json>(legacy).value(),"full SDK roundtrip preserves all feature data, modifiers and favorites");
   auto settings=runtimeSettings(loaded,kAllRenderPasses,featureSlotMask);
   check(std::equal(settings.keys.begin(),settings.keys.end(),loaded.keybinds.begin()) && std::equal(settings.keyModifiers.begin(),settings.keyModifiers.end(),loaded.keybindModifiers.begin()),"published arrays preserve all slots");
   check(settings.on(Feature::WeatherChanger)==loaded.weatherChanger && settings.on(Feature::Hitbox)==loaded.hitboxOptions.enabled,"Weather dispatch enabled; Hitbox and Inventory retain distinct slots");
   check(!runtimeSettings(loaded,kAllRenderPasses,0).on(Feature::WeatherChanger),"Weather unavailable backend does not publish enable");
  }
  auto good=ll::reflection::serialize<Json>(expected).value();
  {auto old=good;old["guiStyle"].erase("legacyPlayScreen");RuntimeConfig loaded;
   check(decodeRuntimeConfig(old,loaded)&&!loaded.guiStyle.legacyPlayScreen,"old configs retain vanilla play screen");
   check(decodeRuntimeConfig(good,loaded)&&loaded.guiStyle.legacyPlayScreen,"legacy play screen setting roundtrip");
   check(runtimeSettings(loaded,kAllRenderPasses).legacyPlayScreen,"play screen setting published");
   std::string bundle="unrelated-prefix;";
   for(auto const& [original,patched]:legacyOreUiEdits){bundle+=original;bundle+=";";}
   auto vanilla=bundle;
   check(transformLegacyOreUi(bundle,true)&&bundle!=vanilla,"legacy Ore UI patch succeeds");
   auto patched=bundle;
   check(!transformLegacyOreUi(bundle,true)&&bundle==patched,"already patched input not rewritten");
   check(transformLegacyOreUi(bundle,false)&&bundle==vanilla,"legacy Ore UI patch exactly reversible");
   std::string unsupported="unknown bundle";
   check(!transformLegacyOreUi(unsupported,true)&&unsupported=="unknown bundle","unsupported bundles untouched");}
  {auto old=good;old["informationOptions"]["hudLayouts"].erase("tabTps");RuntimeConfig loaded;
   check(decodeRuntimeConfig(old,loaded)&&loaded.informationOptions.hudLayouts.tabTps==std::array<HudTransform,3>{},"old configs retain automatic TabTPS positions");
   check(decodeRuntimeConfig(good,loaded)&&loaded.informationOptions.hudLayouts.tabTps==expected.informationOptions.hudLayouts.tabTps,"TabTPS layouts roundtrip");
   loaded.informationOptions.hudLayouts.tabTps[1].anchor=9;check(!validRuntimeConfig(loaded),"invalid TabTPS anchor rejected");}
  {auto old=good;old["guiStyle"].erase("fontSize");RuntimeConfig loaded;
   check(decodeRuntimeConfig(old,loaded)&&loaded.guiStyle.fontSize==18.f,"legacy UI font size defaults to 18");
   check(decodeRuntimeConfig(good,loaded)&&loaded.guiStyle.fontSize==22.f,"UI font size roundtrip");
   loaded.guiStyle.fontSize=25.f;check(!validRuntimeConfig(loaded),"out of range font size rejected");}
  check(good["shapeOverlay"]["shapes"][0]["name"].get<std::string>()=="日本語の球",
   "MiniHUD Japanese shape names stay UTF-8 through the JSON codec");
  {RuntimeConfig utf8;auto merged=typedConfigDocument(good,ll::reflection::serialize<Json>(RuntimeConfig{}).value());
   check(ll::reflection::deserialize(utf8,merged).has_value()
    &&utf8.shapeOverlay.shapes[0].name=="日本語の球","Japanese MiniHUD shape name survives decode");}
  auto legacy27=good;legacy27["keybinds"]=std::vector<int>(27,0);legacy27["keybindModifiers"]=std::vector<unsigned>(27,8);
  legacy27["keybinds"][0]=71;legacy27["keybinds"][26]=72;
  check(normalizeFeatureKeybinds(legacy27)&&legacy27["keybinds"][0]==71&&legacy27["keybinds"][26]==72
   &&legacy27["keybinds"][static_cast<unsigned>(Feature::FlexibleBlockPlacement)]=='P',
   "27-slot legacy config receives P only in the newly absent FlexiblePlacement slot");
  auto noToggleKeys=good;noToggleKeys.erase("shapeOverlayToggleKey");
  noToggleKeys.erase("shapeOverlayToggleModifiers");noToggleKeys.erase("fastBlockPlacementToggleKey");
  noToggleKeys.erase("fastBlockPlacementToggleModifiers");
  {RuntimeConfig loaded;auto merged=typedConfigDocument(noToggleKeys,ll::reflection::serialize<Json>(RuntimeConfig{}).value());
   ll::reflection::deserialize(loaded,merged).value();
   check(validRuntimeConfig(loaded)&&loaded.shapeOverlayToggleKey==0&&loaded.fastBlockPlacementToggleKey==0
    &&loaded.shapeOverlayToggleModifiers==anyModifiers&&loaded.fastBlockPlacementToggleModifiers==anyModifiers,
    "profiles written before standalone toggle keys decode with unbound defaults");}
  // Round-2: the persisted toggle keys round-trip through an actual
  // serialize -> decodeRuntimeConfig cycle (not only the missing-default case).
  {RuntimeConfig toggled;
   toggled.shapeOverlayToggleKey=0xBA;toggled.shapeOverlayToggleModifiers=3;
   toggled.fastBlockPlacementToggleKey=0x70;toggled.fastBlockPlacementToggleModifiers=1;
   toggled.fastBlockPlacement=true;toggled.shapeOverlay.enabled=true;
   toggled.commandKeys.enableOnStart=true;
   auto document=ll::reflection::serialize<Json>(toggled).value();
   RuntimeConfig loaded;
   check(decodeRuntimeConfig(document,loaded),"a document carrying the standalone toggle keys decodes");
   check(loaded.shapeOverlayToggleKey==0xBA&&loaded.shapeOverlayToggleModifiers==3
    &&loaded.fastBlockPlacementToggleKey==0x70&&loaded.fastBlockPlacementToggleModifiers==1,
    "standalone toggle keys and modifiers survive the persisted round trip");
   check(loaded.fastBlockPlacement&&loaded.shapeOverlay.enabled&&loaded.commandKeys.enableOnStart,
    "the toggles the keys switch survive the persisted round trip");
   check(validRuntimeConfig(loaded),"the round-tripped profile stays valid");}
  // Round-3: AngleSnap separates step snapping from fixed targets. A profile
  // written before the target fields existed must keep its explicit booleans
  // (including lock-at-enable) and must not suddenly acquire a fixed angle.
  {auto legacyAngle=good;
   auto& angle=legacyAngle["angleSnapOptions"];
   angle["lockYaw"]=false;angle["lockPitch"]=true;
   angle["snapYaw"]=false;angle["snapPitch"]=false;
   angle["yawStep"]=45.f;angle["pitchStep"]=5.f;
   angle.erase("yawTargetSet");angle.erase("pitchTargetSet");
   angle.erase("yawTarget");angle.erase("pitchTarget");
   RuntimeConfig loaded;
   check(decodeRuntimeConfig(legacyAngle,loaded),"legacy AngleSnap profile decodes");
   check(!loaded.angleSnapOptions.snapYaw&&!loaded.angleSnapOptions.snapPitch
    &&loaded.angleSnapOptions.lockPitch&&!loaded.angleSnapOptions.lockYaw,
    "legacy explicit snap/lock booleans are preserved");
   check(!loaded.angleSnapOptions.yawTargetSet&&!loaded.angleSnapOptions.pitchTargetSet,
    "legacy lock keeps capture-at-enable instead of an unexpected fixed target");
   check(loaded.angleSnapOptions.yawStep==45.f&&loaded.angleSnapOptions.pitchStep==5.f,
    "legacy step increments are preserved");
   auto fresh=ll::reflection::serialize<Json>(RuntimeConfig{}).value();
   RuntimeConfig defaults;
   check(decodeRuntimeConfig(fresh,defaults),"fresh profile decodes");
   check(defaults.angleSnapOptions.snapYaw&&defaults.angleSnapOptions.snapPitch
    &&!defaults.angleSnapOptions.lockYaw&&!defaults.angleSnapOptions.lockPitch,
    "new profiles default to step snapping, not lock-current");
   check(defaults.shapeOverlay.autoFaceBudget,
    "new MiniHUD profiles default to the automatic face budget");}
  // Round-3 MiniHUD budget migration: a profile written before autoFaceBudget
  // existed must decode with the automatic budget enabled, while an explicit
  // manual choice still round-trips.
  {auto legacyShape=good;
   legacyShape["shapeOverlay"].erase("autoFaceBudget");
   RuntimeConfig loaded;
   check(decodeRuntimeConfig(legacyShape,loaded)&&loaded.shapeOverlay.autoFaceBudget,
    "profiles written before autoFaceBudget decode with automatic budgeting");
   RuntimeConfig manual=expected;
   manual.shapeOverlay.autoFaceBudget=false;manual.shapeOverlay.lineBudget=2048;
   auto document=ll::reflection::serialize<Json>(manual).value();
   RuntimeConfig round;
   check(decodeRuntimeConfig(document,round)&&!round.shapeOverlay.autoFaceBudget
    &&round.shapeOverlay.lineBudget==2048,
    "an explicit manual MiniHUD face budget round-trips");}
  auto explicitZero=good;explicitZero["keybinds"]=std::vector<int>(featureCount,0);
  explicitZero["keybindModifiers"]=std::vector<unsigned>(featureCount,8);
  check(normalizeFeatureKeybinds(explicitZero)
   &&explicitZero["keybinds"][static_cast<unsigned>(Feature::FlexibleBlockPlacement)]==0,
   "explicit zero in the new FlexiblePlacement slot remains unbound");
  auto opaque=good;opaque["futureModule"]={{"enabled",true},{"nullable",nullptr}};
  check(validConfigDocument(typedConfigDocument(opaque,good),good),"unknown fields stay out of typed decoder");
  Json destination={{"futureModule",{{"destinationOnly",42}}}};overlayProfileFields(destination,opaque);
  check(destination["futureModule"]["nullable"].is_null() && destination["futureModule"]["destinationOnly"]==42,"nested unknown/null data retained");
  check(modifierBits(true,false,false)==1 && modifierBits(false,true,false)==2 && modifierBits(false,false,true)==4,"canonical matches baseline Schematic modifier enum");

  check(validConfigDocument(good,good),"current document shape accepted");
  auto badExclusions=good;badExclusions["inventorySortOptions"]["excludedStorage"].push_back(false);
  check(!validConfigDocument(badExclusions,good),"unknown excluded-slot tail rejected");
  badExclusions=good;badExclusions["inventorySortOptions"]["excludedInventory"][0]=1;
  check(!validConfigDocument(badExclusions,good),"excluded-slot element requires boolean");
  auto badTransfer=good;badTransfer["inventoryTransferOptions"]["wheelOne"]=1;
  check(!validConfigDocument(badTransfer,good),"gesture flag requires boolean");
  for(auto patch:{Json{{"toolProtectionOptions",{{"remaining",UINT64_C(4294967297)}}}},Json{{"handRestockOptions",{{"threshold",true}}}},Json{{"hitboxOptions",{{"color",UINT64_C(4294967296)}}}},Json{{"zoomOptions",nullptr}}}) {
   auto bad=good;bad.merge_patch(patch);check(!validConfigDocument(bad,good),"unknown field/type/32-bit overflow rejected before SDK narrowing");
  }
  auto reject=[&](Json bad){auto before=bad;check(!normalizeFeatureKeybinds(bad),"invalid contract rejected");check(bad==before,"failure leaves entire document intact");};
  for(unsigned length:{0u,6u,33u}){auto bad=good;bad["keybinds"]=std::vector<int>(length);reject(bad);bad=good;bad["keybindModifiers"]=std::vector<int>(length);reject(bad);}
   for(unsigned length:{11u,12u,13u,14u}){auto future=good;future["keybinds"]=std::vector<int>(length,65);future["keybindModifiers"]=std::vector<unsigned>(length,4);check(normalizeFeatureKeybinds(future)&&future["keybinds"].size()==featureCount&&future["keybindModifiers"][length-1]==4,"Map-compatible intermediate future extents retained");}
  for(auto value:{Json(-1),Json(256),Json(true),Json(1.5),Json("A"),Json(nullptr),Json(UINT64_MAX)}){auto bad=good;bad["keybinds"][14]=value;reject(bad);}
  for(auto value:{Json(-1),Json(9),Json(true),Json(0.5),Json(UINT64_MAX)}){auto bad=good;bad["keybindModifiers"][8]=value;reject(bad);bad=good;bad["mapToggleModifiers"]=value;reject(bad);}
  for(auto value:{Json(0),Json(2),Json(-1),Json(true),Json(nullptr)}){auto bad=good;bad["featureSlotSchema"]=value;reject(bad);}
  for(auto value:{Json(-1),Json(UINT64_MAX),Json(true)}){auto bad=good;bad["favoriteModules"]=value;reject(bad);}
  reject(Json::array());auto missing=good;missing.erase("keybinds");missing.erase("keybindModifiers");check(normalizeFeatureKeybinds(missing),"missing arrays keep defaults");
  auto bad=expected;bad.featureSlotSchema=2;check(!validRuntimeConfig(bad),"unsupported schema rejected in typed updates");
  bad=expected;bad.hitboxOptions.maxActors=257;check(!validRuntimeConfig(bad),"invalid reserved feature settings rejected");
  for(unsigned m=0;m<=8;++m){check(validModifiers(m),"all modifier values valid");check(modifiersMatch(m,m),"modifier match");}
  check(hotkeyConflict({65,8,1},{65,1,1}) && !hotkeyConflict({65,1,1},{65,2,1}),"modifier conflict policy");
  for(unsigned length=7;length<=32;++length){auto source=good;source["keybinds"]=std::vector<int>(length,65);source["keybindModifiers"]=std::vector<unsigned>(length,4);source["futureNull"]=nullptr;RuntimeConfig decoded;check(decodeRuntimeConfig(source,decoded)&&decoded.keybinds.size()==std::max(length,featureCount)&&decoded.keybindModifiers[length-1]==4,"common startup/profile decoder accepts Map-compatible extents");}
  auto v1=good;v1["version"]=1;v1["brightness"]=99;v1["zoomMultiplier"]=.5;RuntimeConfig migrated;check(decodeRuntimeConfig(v1,migrated)&&migrated.version==2&&migrated.brightness==25&&migrated.zoomOptions.targetFov==35,"shared v1 migration clamps brightness and translates FOV");
  for(auto version:{Json(0),Json(3),Json(-1),Json(UINT64_MAX),Json(nullptr)}){auto bad=good;bad["version"]=version;auto prior=migrated;check(!decodeRuntimeConfig(bad,migrated)&&ll::reflection::serialize<Json>(prior).value()==ll::reflection::serialize<Json>(migrated).value(),"invalid version rejects without changing accepted state");}
  // Round-5 experimental quarantine migration: a profile written before the
  // opt-in existed keeps its saved module values, but no quarantined module is
  // effective until the new explicit opt-in is set and round-trips.
  {auto legacyExperimental=good;
   legacyExperimental.erase("experimentalFeaturesEnabled");
   legacyExperimental["fastRightClick"]=true;legacyExperimental["fastLeftClick"]=true;
   legacyExperimental["angleSnap"]=true;legacyExperimental["accurateBlockPlacement"]=true;
   legacyExperimental["fastBlockPlacement"]=true;
   RuntimeConfig loaded;
   check(decodeRuntimeConfig(legacyExperimental,loaded),
    "a pre-round-5 profile with saved experimental modules decodes");
   check(!loaded.experimentalFeaturesEnabled,
    "the missing experimental opt-in defaults to OFF on upgrade");
   check(loaded.fastRightClick&&loaded.fastLeftClick&&loaded.angleSnap
    &&loaded.accurateBlockPlacement&&loaded.fastBlockPlacement,
    "the migration preserves all saved experimental requests");
   auto inert=runtimeSettings(loaded,kAllRenderPasses,UINT32_MAX);
   check(!inert.on(Feature::FastRightClick)&&!inert.on(Feature::FastLeftClick)
    &&!inert.on(Feature::AngleSnap)&&!inert.on(Feature::AccurateBlockPlacement)
    &&!inert.fastBlockPlacement,
    "saved experimental modules stay inert after an upgrade without opt-in");
   loaded.experimentalFeaturesEnabled=true;
   auto opted=ll::reflection::serialize<Json>(loaded).value();
   RuntimeConfig round;
   check(decodeRuntimeConfig(opted,round)&&round.experimentalFeaturesEnabled,
    "the explicit experimental opt-in persists through the codec");
   check(runtimeSettings(round,kAllRenderPasses,UINT32_MAX).on(Feature::FastRightClick)
    &&runtimeSettings(round,kAllRenderPasses,UINT32_MAX).on(Feature::FastLeftClick)
    &&runtimeSettings(round,kAllRenderPasses,UINT32_MAX).on(Feature::AngleSnap)
    &&runtimeSettings(round,kAllRenderPasses,UINT32_MAX).on(Feature::AccurateBlockPlacement)
    &&runtimeSettings(round,kAllRenderPasses,UINT32_MAX).fastBlockPlacement,
    "the opted-in experimental requests round-trip to the effective runtime");}
  std::cout<<"Pinned SDK slot/schema migration: "<<checks<<" checks PASS; native DLL NOT RUN\n";return 0;
 }catch(std::exception const& e){std::cerr<<e.what()<<'\n';return 1;}
}
