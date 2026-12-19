#include "gui/HudTools.h"
#include "gui/KeyText.h"
#include "gui/JapaneseText.h"
#include "gui/PresentationHints.h"
#include "api/HudControlApi.h"
#include "map/MapRuntime.h"
#include "gui/GuiBridge.h"
#include "runtime/Runtime.h"
#include "core/TabTpsLayoutSnapshot.h"
#include "platform/TabTpsClient.h"
#include "core/InventoryActionPolicy.h"
#include <atomic>
#include <memory>
#ifndef PRAXIS_HUD_TOOLS_HEADLESS
#include "ll/api/mod/ModManagerRegistry.h"
#include "ll/api/mod/NativeMod.h"
#endif
#include <Windows.h>
#include <imgui.h>
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
#include <imgui_internal.h>
#endif
#include <vector>
#include <string>
#include <cstdio>
#include <cctype>

namespace praxis::companion {
std::string unifiedHotkeyTestResetStatus;
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
std::array<bool,256> unifiedHotkeyTestKeys{};
bool unifiedHotkeyTestOwner{true};
HudControlApiV1 unifiedHotkeyTestApi{};
std::vector<UnifiedHotkeyUiProbe> unifiedHotkeyUiProbes;
std::vector<FeatureBindingProbe> featureBindingProbes;
std::vector<HotkeyControllessPageProbe> hotkeyControllessPageProbes;
std::array<float,4> unifiedHotkeyHeaderProbe{};
std::array<float,2> unifiedHotkeyFilterClearProbe{};
#endif
namespace {
struct OptionalLholo {
    HMODULE module{};HudControlApiV1 api{};
    std::shared_ptr<void> owner;
    OptionalLholo() noexcept {
#ifndef PRAXIS_HUD_TOOLS_HEADLESS
        try {
            auto mod=ll::mod::ModManagerRegistry::getInstance().getMod("LHolo");
            if(!mod||mod->getType()!=ll::mod::NativeModManagerName||!mod->isEnabled())return;
            auto native=std::static_pointer_cast<ll::mod::NativeMod>(mod);
            if(!native->getHandle()||!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(native->getHandle()),&module))return;
            owner=native; // Keep LHolo's NativeMod& and module valid for all API calls.
            auto getter=reinterpret_cast<HudControlGetApiV1>(GetProcAddress(module,"lholo_get_hud_control_api_v1"));
            api.size=sizeof(api);
            if(!getter||!getter(1,&api)||api.version!=1||api.size!=sizeof(api))api={};
        } catch(...) {api={};}
#else
        api=unifiedHotkeyTestApi;
#endif
    }
    ~OptionalLholo(){if(module)FreeLibrary(module);}
    OptionalLholo(OptionalLholo const&)=delete;
    OptionalLholo& operator=(OptionalLholo const&)=delete;
    bool ready()const{return api.version==1&&api.hotkey_count&&api.read_hotkey&&api.write_hotkey&&api.read_layout&&api.write_layout;}
};
bool contains(std::string const& text,char const* pattern) {
    std::string a=text,b=pattern;for(auto& c:a)c=char(std::tolower(static_cast<unsigned char>(c)));for(auto& c:b)c=char(std::tolower(static_cast<unsigned char>(c)));
    return a.find(b)!=std::string::npos;
}
std::string keyText(unsigned key,unsigned modifiers) {
    // Shared formatter with GuiBridge/CommandKeys: no raw VK fallback and one
    // consistent modifier wording.
    return hotkeyDisplayName(key,modifiers);
}
bool hotkeyKeyDown(unsigned key) {
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    return key<unifiedHotkeyTestKeys.size() && unifiedHotkeyTestKeys[key];
#else
    return (GetAsyncKeyState(key)&0x8000)!=0;
#endif
}
unsigned currentModifiers() {
    return modifierBits(hotkeyKeyDown(VK_CONTROL),hotkeyKeyDown(VK_SHIFT),hotkeyKeyDown(VK_MENU));
}
struct Binding {std::string label;HotkeyChord chord;int group{},id{};};
std::atomic_uint64_t captureGeneration{};
struct Capture {int group{-1},id{};std::string label;std::array<bool,256> down{};std::uint64_t generation{};};
Capture capture;
bool captureOwnerActive() noexcept {
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    return unifiedHotkeyTestOwner;
#else
    DWORD process{};auto window=GetForegroundWindow();
    return window&&GetWindowThreadProcessId(window,&process)&&process==GetCurrentProcessId()&&guiInputCaptured();
#endif
}
bool currentCaptureActive() noexcept {
    return capture.group>=0&&capture.generation==captureGeneration.load(std::memory_order_acquire)&&captureOwnerActive();
}
void beginCapture(Binding const& row) {
    capture.group=row.group;capture.id=row.id;capture.label=row.label;
    capture.generation=captureGeneration.load(std::memory_order_acquire);
    for(unsigned k=0;k<256;++k)capture.down[k]=hotkeyKeyDown(k);
}
bool setBinding(RuntimeConfig& c,OptionalLholo& host,int group,int id,unsigned key,unsigned modifiers,unsigned operation,std::uint32_t& bindingEdits) {
    if(group==3)return host.ready()&&host.api.write_hotkey(id,key,praxisModifiersToLholo(modifiers),operation);
    if(group==commandKeysMacroGroup){
        if(id<0||id>=int(commandKeysSlots))return false;
        auto& k=c.commandKeys.keys[unsigned(id)];auto& m=c.commandKeys.modifiers[unsigned(id)];
        if(operation==0){if(!commandKeysCaptureAllowed(key)||!validModifiers(modifiers))return false;k=int(key);m=modifiers;}
        else {k=0;m=0;} // a macro has no default chord: clear and reset both unbind it
        return true;
    }
    if(group==4)return setMapActionBinding(static_cast<map::MapAction>(id),operation==0?int(key):0);
    RuntimeConfig defaults;
    if(group==5){
        if(id<0||id>=int(InventoryAction::Count))return false;
        int* value=nullptr;unsigned* mods=nullptr;
        switch(InventoryAction(id)){
        case InventoryAction::Sort:value=&c.inventorySortOptions.actionKey;mods=&c.inventorySortOptions.actionModifiers;break;
        case InventoryAction::SameType:value=&c.inventoryTransferOptions.sameKey;mods=&c.inventoryTransferOptions.sameModifiers;break;
        case InventoryAction::All:value=&c.inventoryTransferOptions.allKey;mods=&c.inventoryTransferOptions.allModifiers;break;
        case InventoryAction::Cancel:value=&c.inventoryTransferOptions.cancelKey;mods=&c.inventoryTransferOptions.cancelModifiers;break;
        default:return false;
        }
        *value=operation==0?int(key):0;*mods=operation==0?modifiers:anyModifiers;return true;
    }
    if(group==8){
        if(id<0||id>1)return false;
        auto& value=id==0?c.accuratePlacementOptions.intoKey:c.accuratePlacementOptions.reverseKey;
        auto& mods=id==0?c.accuratePlacementOptions.intoModifiers:c.accuratePlacementOptions.reverseModifiers;
        auto const& d=defaults.accuratePlacementOptions;
        value=operation==0?int(key):operation==1?0:id==0?d.intoKey:d.reverseKey;
        mods=operation==0?modifiers:operation==1?anyModifiers:id==0?d.intoModifiers:d.reverseModifiers;
        return true;
    }
    if(group==7){
 if(id!=0)return false;
 if(operation==0){c.pickBlockKey=int(key);c.pickBlockModifiers=modifiers;}
 else if(operation==1){c.pickBlockKey=0;c.pickBlockModifiers=anyModifiers;}
 else {c.pickBlockKey=0;c.pickBlockModifiers=anyModifiers;}
 return true;
}
if(group==6){
        if(id<0||id>2)return false;
        int* value=nullptr;unsigned* mods=nullptr;
        switch(id){
        case 0:value=&c.flexiblePlacementOptions.rotationKey;mods=&c.flexiblePlacementOptions.rotationModifiers;break;
        case 1:value=&c.flexiblePlacementOptions.offsetKey;mods=&c.flexiblePlacementOptions.offsetModifiers;break;
        case 2:value=&c.flexiblePlacementOptions.adjacentKey;mods=&c.flexiblePlacementOptions.adjacentModifiers;break;
        default:return false;
        }
        auto const& flexibleDefaults=defaults.flexiblePlacementOptions;
        if(operation==0){*value=int(key);*mods=modifiers;}
        else if(operation==1){*value=0;*mods=anyModifiers;}
        else {
            *value=id==0?flexibleDefaults.rotationKey:id==1?flexibleDefaults.offsetKey:flexibleDefaults.adjacentKey;
            *mods=id==0?flexibleDefaults.rotationModifiers:id==1?flexibleDefaults.offsetModifiers:flexibleDefaults.adjacentModifiers;
        }
        return true;
    }
    if(group==9||group==10){
        if(id!=0)return false;
        bool const sneak=group==9;
        int* value=sneak?&c.toggleSneakSprintOptions.sneakToggleKey:&c.toggleSneakSprintOptions.sprintToggleKey;
        unsigned* mods=sneak?&c.toggleSneakSprintOptions.sneakModifiers:&c.toggleSneakSprintOptions.sprintModifiers;
        auto const& defaultsForToggle=defaults.toggleSneakSprintOptions;
        if(operation==0){*value=int(key);*mods=modifiers;}
        else if(operation==1){*value=0;*mods=anyModifiers;}
        else {
            *value=sneak?defaultsForToggle.sneakToggleKey:defaultsForToggle.sprintToggleKey;
            *mods=sneak?defaultsForToggle.sneakModifiers:defaultsForToggle.sprintModifiers;
        }
        return true;
    }
    if(group==standaloneToggleGroupMiniHud||group==standaloneToggleGroupFastBlock){
        auto& value=group==standaloneToggleGroupMiniHud?c.shapeOverlayToggleKey:c.fastBlockPlacementToggleKey;
        auto& mods=group==standaloneToggleGroupMiniHud?c.shapeOverlayToggleModifiers:c.fastBlockPlacementToggleModifiers;
        if(operation==0){value=int(key);mods=modifiers;}
        else {value=0;mods=anyModifiers;} // 解除 and 初期化 both return to unbound.
        return true;
    }
    if(group==0){
        if(id<0||static_cast<unsigned>(id)>=featureCount
            ||!(ownedFeatureSlotMask&featureRegistryBit(static_cast<unsigned>(id))))return false;
        bindingEdits|=featureRegistryBit(static_cast<unsigned>(id));
        c.keybinds[id]=operation==0?key:operation==1?0:defaults.keybinds[id];c.keybindModifiers[id]=operation==0?modifiers:8;
    }
    if(group==1){c.zoomKey=operation==0?key:operation==1?0:defaults.zoomKey;c.zoomModifiers=operation==0?modifiers:8;}
    if(group==2){c.mapToggleKey=operation==0?key:operation==1?0:defaults.mapToggleKey;c.mapToggleModifiers=operation==0?modifiers:8;}
    return (group>=0&&group<=2)||group==standaloneToggleGroupMiniHud||group==standaloneToggleGroupFastBlock;
}
std::string resetAllBindings(RuntimeConfig& c,OptionalLholo& host,bool& changed,
    std::uint32_t& bindingEdits,BindingCommit const& commit);
}
void cancelUnifiedHotkeyCapture() noexcept {captureGeneration.fetch_add(1,std::memory_order_acq_rel);}
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
bool unifiedHotkeyTestCapturing() noexcept {return currentCaptureActive();}
bool unifiedHotkeyTestResetAll(RuntimeConfig& c,std::uint32_t& bindingEdits,BindingCommit const& commit) {
    OptionalLholo host;bool changed=false;
    unifiedHotkeyTestResetStatus=resetAllBindings(c,host,changed,bindingEdits,commit);
    return changed;
}
#endif
namespace {
bool isCameraRow(Binding const& row) {    return row.group==0&&(row.id==static_cast<int>(Feature::Freelook)||row.id==static_cast<int>(Feature::FreeCamera));
}
HotkeyChord effectiveChord(Binding const& row) {
    auto chord=row.chord;
    if(isCameraRow(row))chord.modifiers=cameraHotkeyModifiers(chord.modifiers);
    return chord;
}
std::vector<Binding> collectUnifiedBindings(RuntimeConfig& c,OptionalLholo& host,bool* complete=nullptr) {
    std::vector<Binding> rows;
    for(unsigned i=0;i<featureCount;++i)if(ownedFeatureSlotMask&featureRegistryBit(i))rows.push_back({featureDisplayName(featureNames[i]),{unsigned(c.keybinds[i]),c.keybindModifiers[i],1},0,int(i)});
    rows.push_back({"FlexiblePlacement: 回転 HOLD",{unsigned(c.flexiblePlacementOptions.rotationKey),c.flexiblePlacementOptions.rotationModifiers,1},6,0});
    rows.push_back({"FlexiblePlacement: オフセット HOLD",{unsigned(c.flexiblePlacementOptions.offsetKey),c.flexiblePlacementOptions.offsetModifiers,1},6,1});
    rows.push_back({"FlexiblePlacement: 隣接 HOLD",{unsigned(c.flexiblePlacementOptions.adjacentKey),c.flexiblePlacementOptions.adjacentModifiers,1},6,2});
    rows.push_back({"AccuratePlacement: Into HOLD",{unsigned(c.accuratePlacementOptions.intoKey),c.accuratePlacementOptions.intoModifiers,1},8,0});
    rows.push_back({"AccuratePlacement: Reverse HOLD",{unsigned(c.accuratePlacementOptions.reverseKey),c.accuratePlacementOptions.reverseModifiers,1},8,1});
    rows.push_back({"Pick Block",{unsigned(c.pickBlockKey),c.pickBlockModifiers,1},7,0});
    rows.push_back({"スニーク切替",{unsigned(c.toggleSneakSprintOptions.sneakToggleKey),
        c.toggleSneakSprintOptions.sneakModifiers,1},9,0});
    rows.push_back({"ダッシュ切替",{unsigned(c.toggleSneakSprintOptions.sprintToggleKey),
        c.toggleSneakSprintOptions.sprintModifiers,1},10,0});
    rows.push_back({"ズーム（実行）",{unsigned(c.zoomKey),c.zoomModifiers,1},1,0});
    rows.push_back({"地図のON/OFF",{unsigned(c.mapToggleKey),c.mapToggleModifiers,1},2,0});
    rows.push_back({"ミニHUD形状 表示/非表示",{unsigned(c.shapeOverlayToggleKey),c.shapeOverlayToggleModifiers,1},standaloneToggleGroupMiniHud,0});
    rows.push_back({"高速ブロック設置 ON/OFF",{unsigned(c.fastBlockPlacementToggleKey),c.fastBlockPlacementToggleModifiers,1},standaloneToggleGroupFastBlock,0});
    // Every persisted macro slot stays visible and editable here, including one
    // whose key is still unbound: the CommandKeys page can save an unbound
    // macro, and this page is now the only place that assigns chords.
    for(unsigned slot=0;slot<commandKeysSlots;++slot)
        if(!c.commandKeys.names[slot].empty()||!c.commandKeys.commands[slot].empty()||c.commandKeys.keys[slot]>0)
            rows.push_back({std::string("CommandKeys：")+(c.commandKeys.names[slot].empty()?"(名称未設定)":c.commandKeys.names[slot]),
                {unsigned(std::clamp(c.commandKeys.keys[slot],0,255)),c.commandKeys.modifiers[slot],1},commandKeysMacroGroup,int(slot)});
    auto mapKeys=mapActionBindings();constexpr std::array mapLabels{"ミニマップ切替","拡大","縮小","洞窟切替","自分を中心に","地点を追加"};
    for(unsigned i=0;i<mapKeys.size();++i)rows.push_back({mapLabels[i],{unsigned(mapKeys[i]),8,1},4,int(i)});
    auto const actionSettings=runtimeSettings(c,0);
    constexpr std::array actionLabels{"所持品の整理を実行","同種をまとめ移動","全体を移動","所持品操作を取消"};
    for(unsigned i=0;i<unsigned(InventoryAction::Count);++i)rows.push_back({actionLabels[i],inventoryActionBinding(actionSettings,InventoryAction(i)),5,int(i)});
    auto const count=host.ready()?host.api.hotkey_count():0u;
    if(complete)*complete=!host.ready()||(count>0&&count<=128);
    for(unsigned i=0;i<std::min(count,128u);++i) {
        HudControlHotkeyV1 row{};row.size=sizeof(row);
        if(!host.api.read_hotkey(i,&row)||row.size!=sizeof(row)||row.key>255||row.modifiers>7) {
            if(complete)*complete=false;
            continue;
        }
        row.label[127]=0;
        rows.push_back({row.label,{row.key,lholoModifiersToPraxis(row.modifiers),row.contexts},3,int(row.id)});
    }
    rows.push_back({"Praxisメニュー (F10)",{VK_F10,8,3},-1,0});
    rows.push_back({"Minecraft全画面 (F11)",{VK_F11,8,3},-1,1});
    return rows;
}
void drawUnifiedCaptureModal(RuntimeConfig& c,OptionalLholo& host,bool& changed,std::uint32_t& bindingEdits) {
    if(capture.group>=0){
        ImGui::OpenPopup("キーを割当##unified");
        auto const display=ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowSizeConstraints({std::min(280.f,display.x-24),0},{std::max(160.f,display.x-24),std::max(140.f,display.y-24)});
        if(ImGui::BeginPopupModal("キーを割当##unified",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("%s",capture.label.c_str());
            ImGui::TextWrapped("キー入力待ち / Escで取消 / F10・F11は固定");
            if(capture.group==4)disabledTextWrapped("地図の操作キーは修飾キーの有無を問いません。");
            bool cancel=ImGui::Button("取消");
            for(unsigned key=VK_BACK;currentCaptureActive()&&key<256;++key){
                bool down=hotkeyKeyDown(key),edge=down&&!capture.down[key];capture.down[key]=down;
                if(!currentCaptureActive()){cancel=true;break;}
                if(!edge||key==VK_SHIFT||key==VK_CONTROL||key==VK_MENU||key==VK_LSHIFT||key==VK_RSHIFT||key==VK_LCONTROL||key==VK_RCONTROL||key==VK_LMENU||key==VK_RMENU||key==VK_LWIN||key==VK_RWIN||key==VK_F10||key==VK_F11)continue;
                if(key==VK_ESCAPE)cancel=true;
                else {
                    auto const modifiers=currentModifiers();
                    if(!currentCaptureActive())cancel=true;
                    else if(setBinding(c,host,capture.group,capture.id,key,modifiers,0,bindingEdits)){changed=true;cancel=true;}
                }
                break;
            }
            if(cancel){capture={};ImGui::CloseCurrentPopup();}ImGui::EndPopup();
        }
    }
}
std::string resetAllBindings(RuntimeConfig& c,OptionalLholo& host,bool& changed,
    std::uint32_t& bindingEdits,BindingCommit const& commit) {
    auto const original=c;
    auto const originalEdits=bindingEdits;
    bool complete{};
    auto const rows=collectUnifiedBindings(c,host,&complete);
    if(!complete)return "LHoloのキー割当をすべて読み取れないため初期化を中止しました。";
    std::vector<Binding> applied;
    applied.reserve(rows.size());
    std::string failed;
    auto append=[&](std::string& target,std::string const& label) {
        if(!target.empty())target+="・";
        target+=label.empty()?"名称未設定":label;
    };
    for(auto const& row:rows) {
        if(row.group<0)continue;
        if(setBinding(c,host,row.group,row.id,0,0,2,bindingEdits)) {
            if(row.group==3||row.group==4)applied.push_back(row);
        } else append(failed,row.label);
    }
    if(failed.empty()&&commit) {
        try {if(!commit())failed="Praxis（設定変更を拒否）";}
        catch (...) {failed="Praxis（設定更新中の例外）";}
    }
    if(failed.empty()){
        changed=!commit;
        return host.ready()?"PraxisとLHoloの全割当を初期化しました。":"Praxisの全割当を初期化しました。";
    }
    std::string rollbackFailed;
    for(auto it=applied.rbegin();it!=applied.rend();++it) {
        auto const chord=effectiveChord(*it);
        auto const operation=chord.key?0u:1u;
        if(!setBinding(c,host,it->group,it->id,chord.key,chord.modifiers,operation,bindingEdits))
            append(rollbackFailed,it->label);
    }
    // Local values are restored exactly, including unknown future slots.
    // External writes are compensated individually above; any failure is named.
    c=original;
    bindingEdits=originalEdits;
    std::string message="初期化に失敗しました: "+failed+"。";
    if(rollbackFailed.empty())message+="適用済み項目を元へ戻しました。";
    else message+="ロールバックにも失敗: "+rollbackFailed
        +"。一部の外部設定が初期化後のまま残っている可能性があります。";
    return message;
}
} // namespace

void drawUnifiedHotkeys(RuntimeConfig& c,bool& changed,std::uint32_t& bindingEdits,BindingCommit const& commit) {
    if(capture.group>=0&&(capture.generation!=captureGeneration.load(std::memory_order_acquire)||!captureOwnerActive()))capture={};
    OptionalLholo host;
    static char search[128]{};static bool conflictsOnly{};static int category{};
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    unifiedHotkeyUiProbes.clear();
#endif
    ImGui::TextUnformatted("キー割当");
    // Keep filters compact and offer a one-click way back to the full list.
    static int bindingFilter{}; // 0 all, 1 assigned, 2 unassigned
    static bool scrollToTop{};
    bool filterChanged=false;
    auto const font=ImGui::GetFontSize();
    auto const headerWidth=ImGui::GetContentRegionAvail().x;
    auto const wide=headerWidth>font*36.f;
    ImGui::SetNextItemWidth(wide?std::min(headerWidth*.55f,font*28.f):-1.f);
    filterChanged|=ImGui::InputTextWithHint("##hotkey_search","機能名・Mod・キーを検索",search,sizeof(search));
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    auto const searchMin=ImGui::GetItemRectMin(),searchMax=ImGui::GetItemRectMax();
    unifiedHotkeyHeaderProbe[0]=(searchMin.x+searchMax.x)*.5f;unifiedHotkeyHeaderProbe[1]=(searchMin.y+searchMax.y)*.5f;
#endif
    if(wide)ImGui::SameLine();
    ImGui::SetNextItemWidth(wide?std::min(ImGui::GetContentRegionAvail().x,font*15.f):-1.f);
    filterChanged|=ImGui::Combo("##hotkey_binding_filter",&bindingFilter,"すべてのキー\0割当済み\0未設定\0");
    if(wide&&ImGui::GetContentRegionAvail().x>font*7.f)ImGui::SameLine();
    if(ImGui::Button("絞り込み解除")){search[0]=0;category=0;conflictsOnly=false;bindingFilter=0;filterChanged=true;}
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    auto const clearFilterMin=ImGui::GetItemRectMin(),clearFilterMax=ImGui::GetItemRectMax();
    unifiedHotkeyFilterClearProbe={(clearFilterMin.x+clearFilterMax.x)*.5f,(clearFilterMin.y+clearFilterMax.y)*.5f};
#endif
    // Direct category navigation; wrap on narrow windows, keep the existing
    // four registry categories and the same underlying row ownership.
    constexpr char const* tabs[]{"すべて","Praxis 機能","Praxis 操作","LHolo","固定キー"};
    for(int i=0;i<5;++i){
        if(i&&ImGui::GetContentRegionAvail().x>ImGui::CalcTextSize(tabs[i]).x+font*1.2f)ImGui::SameLine();
        if(category==i)ImGui::PushStyleColor(ImGuiCol_Button,ImGui::GetStyleColorVec4(ImGuiCol_HeaderActive));
        bool const pressed=ImGui::Button(tabs[i]);
        if(category==i)ImGui::PopStyleColor();
        if(pressed&&category!=i){category=i;filterChanged=true;}
    }
    filterChanged|=ImGui::Checkbox("重複だけ表示",&conflictsOnly);
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    auto const conflictsMin=ImGui::GetItemRectMin(),conflictsMax=ImGui::GetItemRectMax();
    unifiedHotkeyHeaderProbe[2]=(conflictsMin.x+conflictsMax.x)*.5f;unifiedHotkeyHeaderProbe[3]=(conflictsMin.y+conflictsMax.y)*.5f;
#endif
    scrollToTop|=filterChanged;
    auto rows=collectUnifiedBindings(c,host);
    auto bindingText=[&](Binding const& row) {return keyText(row.chord.key,effectiveChord(row).modifiers);};
    auto rowCategory=[](Binding const& row) {
        bool const camera=row.group==0&&(row.id==static_cast<int>(Feature::Freelook)||row.id==static_cast<int>(Feature::FreeCamera)||row.id==static_cast<int>(Feature::OffhandSwap));
        return camera?2:row.group==0?1:row.group==3?3:row.group==-1?4:2;
    };
    auto categoryLabel=[](int value) {return value==1?"Praxis：機能ON/OFF":value==2?"Praxis：操作キー／カメラ起動":value==3?"LHolo：設計図操作":"固定キー";};
    auto contextLabel=[&](Binding const& row) {return isCameraRow(row)&&row.chord.modifiers==0?"ゲーム操作中 / 単キー（修飾キー不問）":row.group==0&&row.id==static_cast<int>(Feature::OffhandSwap)?"ゲーム操作中 / 実行":row.chord.contexts==4?"所持品・収納画面 / 実行":row.chord.contexts==1?"ゲーム操作中":"メニュー操作・ゲーム中";};
    auto conflictFor=[&](Binding const& row) {
        std::string with;
        for(auto const& other:rows)if(&row!=&other&&hotkeyConflict(effectiveChord(row),effectiveChord(other))){
            if(!with.empty())with+=" / ";with+=categoryLabel(rowCategory(other));with+="：";with+=other.label;
        }
        return with;
    };
    unsigned conflicts=0;for(unsigned a=0;a<rows.size();++a)for(unsigned b=a+1;b<rows.size();++b)if(hotkeyConflict(effectiveChord(rows[a]),effectiveChord(rows[b])))++conflicts;
    if(ImGui::GetContentRegionAvail().x>240.f)ImGui::SameLine();
    ImGui::Text("重複: %u",conflicts);
    if(ImGui::CollapsingHeader("操作説明")){
        ImGui::TextWrapped("「割当」を選びキーを押す。Ctrl・Shift・Altも使用できます。Escで取消。「解除」は未設定、「初期化」は既定値。変更は現在の設定へ保存されます。");
        ImGui::TextWrapped("機能ON/OFFキー・操作を実行するキー・CommandKeysのマクロキーは、すべてこの画面で設定します。機能ページに重複した割当ボタンはありません。CommandKeysのマクロはキー未割当でも保存でき、自動で表示される行からここで割り当てます。");
        ImGui::TextWrapped("修飾キーの条件は従来どおりです。F10・F11は固定で変更できません。LHoloのAlt+ホイールはLHolo側でON/OFFします。");
    }
    if(!host.ready())disabledTextWrapped("LHolo連携は未準備です。LHolo側のキー割当を使えます。");
    float const footer=ImGui::GetFrameHeight()+ImGui::GetStyle().ItemSpacing.y;
    if(scrollToTop){ImGui::SetNextWindowScroll({0.f,0.f});scrollToTop=false;}
    ImGui::BeginChild("##unified_hotkeys",{0,std::max(40.f,ImGui::GetContentRegionAvail().y-footer)},ImGuiChildFlags_Borders);
    auto const& style=ImGui::GetStyle();
    float const assignWidth=font*14.f;
    float const clearWidth=ImGui::CalcTextSize("解除").x+style.FramePadding.x*2;
    float const resetWidth=ImGui::CalcTextSize("初期化").x+style.FramePadding.x*2;
    float const controlsWidth=clearWidth+resetWidth+style.ItemSpacing.x;
    bool const compact=ImGui::GetContentRegionAvail().x < controlsWidth+assignWidth+font*14.f;
    bool anyVisible{};
    for(int section=1;section<=4;++section){
        if(category && category!=section)continue;
        std::vector<Binding const*> visible;
        for(auto const& row:rows)if(rowCategory(row)==section){
            auto const with=conflictFor(row);
            if(conflictsOnly&&with.empty())continue;
            if(bindingFilter==1&&!row.chord.key)continue;
            if(bindingFilter==2&&row.chord.key)continue;
            std::string const searchable=std::string(categoryLabel(section))+" "+row.label+" "+contextLabel(row)+" "+bindingText(row);
            if(contains(searchable,search))visible.push_back(&row);
        }
        if(visible.empty())continue;
        anyVisible=true;ImGui::PushID(section);ImGui::SeparatorText(categoryLabel(section));
        bool const table=!compact&&ImGui::BeginTable("##bindings",3,ImGuiTableFlags_SizingStretchProp|ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_PadOuterX, {std::min(ImGui::GetContentRegionAvail().x,font*55.f),0.f});
        if(table){
            ImGui::TableSetupColumn("機能・使用場面",ImGuiTableColumnFlags_WidthStretch,1.f);
            ImGui::TableSetupColumn("現在キー",ImGuiTableColumnFlags_WidthFixed,assignWidth+style.CellPadding.x*2);
            ImGui::TableSetupColumn("操作",ImGuiTableColumnFlags_WidthFixed,controlsWidth+style.CellPadding.x*2);
            ImGui::TableHeadersRow();
        }
        for(auto const* pointer:visible){
            auto const& row=*pointer;
            ImGui::PushID(row.group);ImGui::PushID(row.id);
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
            UnifiedHotkeyUiProbe probe{};probe.group=row.group;probe.id=row.id;probe.category=section;probe.compact=compact;
            auto record=[&](int control){
                auto const a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
                auto* window=ImGui::GetCurrentWindow();
                if(ImGui::IsItemVisible()){
                    probe.visible=true;
                    probe.withinClip=probe.withinClip&&a.x>=window->ClipRect.Min.x-.5f&&b.x<=window->ClipRect.Max.x+.5f;
                }
                float const x=(a.x+b.x)*.5f,y=(a.y+b.y)*.5f;
                if(control==0){probe.assignX=x;probe.assignY=y;probe.assignId=ImGui::GetItemID();}
                else if(control==1){probe.clearX=x;probe.clearY=y;probe.clearId=ImGui::GetItemID();}
                else {probe.resetX=x;probe.resetY=y;probe.resetId=ImGui::GetItemID();}
            };
#endif
            if(table){ImGui::TableNextRow();ImGui::TableSetColumnIndex(0);}
            ImGui::TextWrapped("%s",row.label.c_str());
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
            probe.nameBottom=ImGui::GetItemRectMax().y;
#endif
            disabledTextWrapped(contextLabel(row));
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
            probe.contextTop=ImGui::GetItemRectMin().y;probe.contextBottom=ImGui::GetItemRectMax().y;
#endif
            // Draw all description lines in column zero before changing
            // columns. Returning to a table column restores its row origin.
            auto const with=conflictFor(row);
            if(!with.empty()){
                ImGui::PushStyleColor(ImGuiCol_Text,{1.f,.72f,.28f,1.f});
                ImGui::TextWrapped("重複相手: %s",with.c_str());ImGui::PopStyleColor();
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
                probe.conflictTop=ImGui::GetItemRectMin().y;
#endif
            }
            if(table)ImGui::TableSetColumnIndex(1);
            auto const chord=bindingText(row);
            if(row.group>=0){
                // The key itself is the assignment button. Keep a stable ID
                // even when its displayed text changes after assignment.
                auto const keyLabel=chord+"###assign";
                auto const buttonWidth=std::max(1.f,std::min(assignWidth,ImGui::GetContentRegionAvail().x));
                if(ImGui::Button(keyLabel.c_str(),{buttonWidth,0}))beginCapture(row);
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
                record(0);
#endif
                if(ImGui::IsItemHovered())ImGui::SetTooltip("%s\nクリックしてキーを割り当て",chord.c_str());
                if(row.group==commandKeysMacroGroup && row.chord.key){
                    int modifier=static_cast<int>(std::min(row.chord.modifiers,8u));
                    constexpr char const* names[]{"None","Ctrl","Shift","Ctrl+Shift","Alt","Ctrl+Alt","Shift+Alt","Ctrl+Shift+Alt","Any"};
                    ImGui::SetNextItemWidth(buttonWidth);
                    if(ImGui::Combo("##macro_modifiers",&modifier,names,9))
                        changed=setBinding(c,host,row.group,row.id,row.chord.key,static_cast<unsigned>(modifier),0,bindingEdits)||changed;
                }
                if(table)ImGui::TableSetColumnIndex(2);
                else if(row.group!=commandKeysMacroGroup&&ImGui::GetContentRegionAvail().x>=controlsWidth+buttonWidth+style.ItemSpacing.x)ImGui::SameLine();
                if(ImGui::Button("解除",{clearWidth,0}))changed=setBinding(c,host,row.group,row.id,0,0,1,bindingEdits)||changed;
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
                record(1);
#endif
                if(!compact || ImGui::GetContentRegionAvail().x>=controlsWidth)ImGui::SameLine();
                if(ImGui::Button("初期化",{resetWidth,0}))changed=setBinding(c,host,row.group,row.id,0,0,2,bindingEdits)||changed;
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
                record(2);unifiedHotkeyUiProbes.push_back(probe);
#endif
            }else {
                ImGui::TextWrapped("%s",chord.c_str());
                if(table)ImGui::TableSetColumnIndex(2);
                disabledTextWrapped("固定キー");
            }
            if(compact)ImGui::Separator();
            ImGui::PopID();ImGui::PopID();
        }
        if(table)ImGui::EndTable();ImGui::PopID();
    }
    if(!anyVisible)disabledTextWrapped("条件に一致する割当はありません。");
    ImGui::EndChild();
    if(ImGui::Button("全割当を初期化"))ImGui::OpenPopup("全割当の初期化##confirm");
    if(ImGui::BeginPopupModal("全割当の初期化##confirm",nullptr,ImGuiWindowFlags_AlwaysAutoResize)){
        ImGui::TextWrapped("Praxisと連携中のLHoloのキー割当をすべて初期値に戻します。");
        if(ImGui::Button("初期化する")){unifiedHotkeyTestResetStatus=resetAllBindings(c,host,changed,bindingEdits,commit);ImGui::CloseCurrentPopup();}
        ImGui::SameLine();if(ImGui::Button("キャンセル"))ImGui::CloseCurrentPopup();ImGui::EndPopup();
    }
    if(!unifiedHotkeyTestResetStatus.empty())ImGui::TextWrapped("%s",unifiedHotkeyTestResetStatus.c_str());
    drawUnifiedCaptureModal(c,host,changed,bindingEdits);
}

void drawFeatureKeyBinding(RuntimeConfig& c,unsigned feature,bool& changed,std::uint32_t& bindingEdits) {
    // Key assignment is centralized on the dedicated hotkey page (GUI -4).
    // This feature page only reports the stored shortcuts read-only, so the
    // same assignment cannot be edited from two places.
    if(feature>=featureCount||!(ownedFeatureSlotMask&featureRegistryBit(feature)))return;
    OptionalLholo host;
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    featureBindingProbes.clear();
#endif
    Binding row{featureDisplayName(featureNames[feature]),{unsigned(c.keybinds[feature]),c.keybindModifiers[feature],1},0,int(feature)};
    auto const rows=collectUnifiedBindings(c,host);
    auto overlapFor=[&](Binding const& subject) {
        std::string overlap;
        for(auto const& other:rows) {
            if(other.group==subject.group&&other.id==subject.id)continue;
            if(!hotkeyConflict(effectiveChord(subject),effectiveChord(other)))continue;
            if(!overlap.empty())overlap+=" / ";
            overlap+=other.label;
        }
        return overlap;
    };
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    FeatureBindingProbe probe{};probe.feature=feature;
#endif
    auto const displayedKey=keyText(row.chord.key,effectiveChord(row).modifiers);
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    probe.keyText=displayedKey;
#endif
    ImGui::SeparatorText("実行キー");
    ImGui::TextWrapped("%s：%s",row.label.c_str(),displayedKey.c_str());
    if(auto const overlap=overlapFor(row);!overlap.empty()) {
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
        probe.conflict=true;
#endif
        ImGui::TextColored({1.f,.72f,.28f,1.f},"重複相手: %s",overlap.c_str());
    }
    disabledTextWrapped("キーの変更・解除・初期化は「キー割当」で行います。");
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    featureBindingProbes.push_back(probe);
#endif
    // Placement action keys live in the same registry; list them read-only.
    for(auto const& action:rows){
        if(!((feature==static_cast<unsigned>(Feature::FlexibleBlockPlacement)&&action.group==6)
            ||(feature==static_cast<unsigned>(Feature::AccurateBlockPlacement)&&action.group==8)))continue;
        ImGui::PushID(action.group);ImGui::PushID(action.id);
        ImGui::TextWrapped("%s：%s",action.label.c_str(),keyText(action.chord.key,action.chord.modifiers).c_str());
        if(auto const overlap=overlapFor(action);!overlap.empty())ImGui::TextWrapped("重複相手: %s",overlap.c_str());
        ImGui::PopID();ImGui::PopID();
    }
}

void drawStandaloneKeyBinding(RuntimeConfig& c,int group,char const* label,bool& changed,std::uint32_t& bindingEdits) {
    // Standalone cards report their stored toggle key read-only for the same
    // single-owner reason as drawFeatureKeyBinding.
    if(group!=standaloneToggleGroupMiniHud&&group!=standaloneToggleGroupFastBlock)return;
    OptionalLholo host;
    Binding row{label,{0u,anyModifiers,1},group,0};
    row.chord.key=group==standaloneToggleGroupMiniHud
        ?static_cast<unsigned>(c.shapeOverlayToggleKey)
        :static_cast<unsigned>(c.fastBlockPlacementToggleKey);
    row.chord.modifiers=group==standaloneToggleGroupMiniHud
        ?c.shapeOverlayToggleModifiers:c.fastBlockPlacementToggleModifiers;
    ImGui::SeparatorText("切り替えキー");
    ImGui::TextWrapped("%s：%s",label,keyText(row.chord.key,effectiveChord(row).modifiers).c_str());
    disabledTextWrapped("ゲーム操作中にこのキーを押すとON/OFFが切り替わります。変更は「キー割当」で行います。");
}
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
bool unifiedHotkeyTestApplyBinding(RuntimeConfig& c,int group,int id,unsigned key,
    unsigned modifiers,unsigned operation,std::uint32_t& bindingEdits) {
    OptionalLholo host;
    return setBinding(c,host,group,id,key,modifiers,operation,bindingEdits);
}
unsigned hudLayoutTestTargetCount{};
int hudLayoutTestSelectedTarget{-1};
std::string hudLayoutTestSaveStatus;
bool hudLayoutTestDirty{};
std::array<HudRect,11> hudLayoutTestPanelRects{};
std::array<bool,11> hudLayoutTestSnapshotRects{};
#endif
void drawHudLayoutEditor(RuntimeConfig& c,bool& changed,int requestedTarget,HudLayoutSaveCallback const& save,
    HudDraftOwner owner,std::function<HudDraftOwner()> const& currentOwner) {
    static HudDraftOwner draftOwner;
    OptionalLholo host;static HudLayoutOptions draft;static bool initialized{};static int selected{};
    static std::array<HudControlLayoutV1,2> foreign{};static bool foreignReady{},dirty{},localDirty{},foreignDirty{};
    static unsigned foreignDirtyMask{};static std::string saveStatus;
    auto refresh=[&]{draftOwner=owner;draft=c.informationOptions.hudLayouts;initialized=true;dirty=false;localDirty=false;foreignDirty=false;foreignDirtyMask=0;saveStatus.clear();foreignReady=host.ready();
        for(unsigned i=0;i<2;++i){foreign[i]={};foreign[i].size=sizeof(foreign[i]);if(foreignReady&&!host.api.read_layout(i,&foreign[i]))foreignReady=false;}};
    if(!initialized||(!dirty&&(draftOwner!=owner||draft!=c.informationOptions.hudLayouts||foreignReady!=host.ready())))refresh();
    // Explicit navigation from a HUD detail page chooses its exact panel.
    // Never discard a dirty draft merely to switch targets or reconnect LHolo.
    if(requestedTarget>=6&&requestedTarget<8&&!foreignReady&&!dirty)refresh();
    if(requestedTarget>=0){
        if(tabTpsLayoutTarget(requestedTarget)||requestedTarget<(foreignReady?8:6))selected=requestedTarget;
        else saveStatus="指定されたLHolo HUDに接続できません。既存の下書きは保持されています。";
    }
    ImGui::TextUnformatted("HUD配置");
    ImGui::TextWrapped("プレビューをドラッグして移動。変更は「保存」で確定し、「読込み」で取り消せます。");
    if(ImGui::Button("読込み"))refresh();ImGui::SameLine();
    if(ImGui::Button("保存")){
        changed=false; // The callback applies this draft synchronously.
        bool const hadLocalChanges=localDirty;
        bool const hadForeignChanges=foreignDirtyMask!=0;
        bool localAccepted=!hadLocalChanges;
        if(dirty&&draftOwner!=(currentOwner?currentOwner():owner)){
            localAccepted=false;
            saveStatus="設定またはプロファイルが変わりました。保存せず「読込み」で最新の配置を確認してください。";
        } else if(hadLocalChanges){
            auto next=c;next.informationOptions.hudLayouts=draft;
            auto const result=save ? save(next) : HudLayoutSaveResult::Rejected;
            if(result!=HudLayoutSaveResult::Rejected)++draftOwner.revision;
            localAccepted=result==HudLayoutSaveResult::Saved;
            if(localAccepted)localDirty=false;
            else if(result==HudLayoutSaveResult::MemoryOnly)
                saveStatus="Praxisのメモリへは反映されましたが、ディスク保存に失敗しました。下書きを保持しているので再試行してください。LHoloへはまだ書き込んでいません。";
            else saveStatus="Praxisが配置を拒否しました。設定リビジョン・値・保存先を確認してください。下書きは保持され、LHoloへはまだ書き込んでいません。";
        }
        if(localAccepted&&hadForeignChanges&&currentOwner&&currentOwner()!=draftOwner){
            localAccepted=false;
            saveStatus="設定が変わったためLHoloへの保存を中止しました。「読込み」で確認してください。";
        }
        if(localAccepted){
            std::string failedPanels;
            if(foreignDirtyMask&&!host.ready())failedPanels="設計図・材料（LHolo未接続）";
            else for(unsigned i=0;i<2;++i)if(foreignDirtyMask&(1u<<i)){
                if(host.api.write_layout(&foreign[i],0))foreignDirtyMask&=~(1u<<i);
                else {if(!failedPanels.empty())failedPanels+="・";failedPanels+=i==0?"設計図":"材料";}
            }
            foreignDirty=foreignDirtyMask!=0;dirty=localDirty||foreignDirty;
            if(!failedPanels.empty())
                saveStatus=std::string(hadLocalChanges?"Praxisの配置は保存しました。":"")
                    +"LHoloの "+failedPanels+" を保存できませんでした。成功したパネルだけを確定し、失敗した下書きを保持しています。";
            else if(hadLocalChanges||hadForeignChanges)
                saveStatus=hadLocalChanges
                    ?"配置を保存しました。Praxisのディスク保存を確認し、LHoloの変更パネルだけを書き込みました。"
                    :"LHoloの変更した配置パネルだけを保存しました。";
            else saveStatus="保存する変更はありません。";
        }
    }ImGui::SameLine();
    if(ImGui::Button("全体を初期化")){draft.panels={};draft.effects={};draft.tabTps={};for(auto& value:foreign){value.custom=0;value.scale=1;value.x=value.y=0;value.anchor=0;}localDirty=true;foreignDirtyMask=foreignReady?3u:0u;foreignDirty=foreignReady;dirty=true;}
    if(dirty)ImGui::TextDisabled("未保存の編集があります");
    if(!saveStatus.empty())ImGui::TextWrapped("%s",saveStatus.c_str());
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    hudLayoutTestSaveStatus=saveStatus;hudLayoutTestDirty=dirty;
#endif
    std::vector<unsigned> targets{0,1,2,3,4,5,8,9,10};
    if(foreignReady){targets.push_back(6);targets.push_back(7);}
    auto const count=static_cast<unsigned>(targets.size());
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    hudLayoutTestTargetCount=count;
#endif
    auto localName=[](unsigned i)->char const*{
        if(tabTpsLayoutTarget(int(i)))return std::array{"TabTPS / Tab","TabTPS / Action Bar","TabTPS / Boss Bar"}[i-8];
        if(i==6)return "LHolo 設計図";
        if(i==7)return "LHolo 材料";
        return i==5?hudDisplayNames[6]:hudDisplayNames[i];};
    auto isForeign=[](unsigned i){return i==6||i==7;};
    auto hasTarget=[&](int i){return i>=0&&std::find(targets.begin(),targets.end(),unsigned(i))!=targets.end();};
    auto localTransform=[](HudLayoutOptions const& d,unsigned i)->HudTransform{
        return i<5?d.panels[i]:i==5?d.effects:tabTpsLayoutTarget(int(i))?d.tabTps[i-8]:HudTransform{};};
    if(!hasTarget(selected))selected=0;
    ImGui::SetNextItemWidth(std::max(1.f,ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize("対象HUD").x-ImGui::GetStyle().ItemInnerSpacing.x));
    if(ImGui::BeginCombo("対象HUD",localName(unsigned(selected)))){
        for(unsigned i:targets)if(ImGui::Selectable(localName(i),selected==int(i)))selected=i;
        ImGui::EndCombo();
    }
    if(!hasTarget(selected))selected=0;

#ifdef PRAXIS_HUD_TOOLS_HEADLESS
    hudLayoutTestSelectedTarget=selected;
#endif
    auto const tabTpsSnapshots=tabtps::panelSnapshots();
    disabledTextWrapped("TabTPSは最後に実描画した矩形を使用し、未描画時は目安です。LHoloの倍率は現在のHUD倍率に掛け合わせます。");
    auto display=ImGui::GetIO().DisplaySize;float cw=std::max(100.f,ImGui::GetContentRegionAvail().x),ch=std::max(80.f,std::min(360.f,ImGui::GetContentRegionAvail().y));
    float ratio=std::min(cw/std::max(1.f,display.x),ch/std::max(1.f,display.y));
    auto start=ImGui::GetCursorScreenPos();auto* draw=ImGui::GetWindowDrawList();draw->AddRectFilled(start,{start.x+display.x*ratio,start.y+display.y*ratio},IM_COL32(25,28,33,255));
    auto const& o=c.informationOptions;std::array<HudRect,11> defaults{{{o.x,o.y,260*o.scale,150*o.scale},{o.durabilityX,o.durabilityY,316*o.scale,268*o.scale},
        {o.playerHud.offhandX,o.playerHud.offhandY,244*o.playerHud.offhandScale,64*o.playerHud.offhandScale},{o.playerHud.foodX,o.playerHud.foodY,250*o.playerHud.foodScale,85*o.playerHud.foodScale},
        {10,300,240,125},{o.effectTimer.x,o.effectTimer.y,220,80},
        {12,display.y-180,330,168},{display.x-330,display.y-180,318,168},
        {display.x*.5f-125.f,387.f,250.f,52.f},
        {display.x*.5f-125.f,std::max(20.f,display.y-215.f),250.f,26.f},
        {display.x*.5f-125.f,6.f,250.f,36.f}}};
    // Overlapping preview panels must still let the selected target receive the drag.
    auto selectedIt=std::find(targets.begin(),targets.end(),unsigned(selected));
    if(selectedIt!=targets.end())std::rotate(targets.begin(),selectedIt,selectedIt+1);
    ImVec2 selectedMin{},selectedMax{};bool selectedBox{};
    for(unsigned i:targets){
        HudTransform t=!isForeign(i)?localTransform(draft,i):HudTransform{foreign[i-6].custom!=0,foreign[i-6].x,foreign[i-6].y,foreign[i-6].scale,int(foreign[i-6].anchor)};
        auto box=defaults[i];
        bool snapshotRect=false;
        if(tabTpsLayoutTarget(int(i))){
            auto const& snapshot=tabTpsSnapshots[i-8];
            auto const preview=tabtps::freshPanel(snapshot,worldGeneration.load(),GetTickCount64())
                ?tabtps::previewPanelRect(snapshot,t,display.x,display.y):HudRect{};
            if(preview.width>0.f&&preview.height>0.f){box=preview;snapshotRect=true;}
        }
        if(!snapshotRect){
            if(t.custom){
                float legacyScale=i<2?o.scale:i==2?o.playerHud.offhandScale:i==3?o.playerHud.foodScale:i==5?o.effectTimer.scale:1.f;
                box.width*=t.scale/legacyScale;box.height*=t.scale/legacyScale;
            }
            box=transformHud(box,t,display.x,display.y);
        }
        box=placeHud(box,display.x,display.y,{});
#ifdef PRAXIS_HUD_TOOLS_HEADLESS
        hudLayoutTestPanelRects[i]=box;hudLayoutTestSnapshotRects[i]=snapshotRect;
#endif
        ImVec2 a{start.x+box.x*ratio,start.y+box.y*ratio},z{a.x+box.width*ratio,a.y+box.height*ratio};
        if(i==unsigned(selected)){selectedMin=a;selectedMax=z;selectedBox=true;}
        draw->AddRectFilled(a,z,i==unsigned(selected)?IM_COL32(110,65,76,220):IM_COL32(50,65,76,180));draw->AddRect(a,z,IM_COL32(180,180,195,255));
        auto saved=ImGui::GetCursorPos();ImGui::SetCursorScreenPos(a);ImGui::PushID(i);
        ImGui::InvisibleButton("##panel",{std::max(5.f,z.x-a.x),std::max(5.f,z.y-a.y)});
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s / 左ドラッグで移動",localName(i));
        if(ImGui::IsItemClicked())selected=i;
        if(ImGui::IsItemActive()&&ImGui::IsMouseDragging(0)){box.x+=ImGui::GetIO().MouseDelta.x/ratio;box.y+=ImGui::GetIO().MouseDelta.y/ratio;moveHud(t,box,display.x,display.y);
            if(i<5){draft.panels[i]=t;localDirty=true;}
            else if(i==5){draft.effects=t;localDirty=true;}
            else if(tabTpsLayoutTarget(int(i))){draft.tabTps[i-8]=t;localDirty=true;}
            else {foreign[i-6].custom=1;foreign[i-6].x=t.x;foreign[i-6].y=t.y;foreign[i-6].anchor=t.anchor;foreignDirtyMask|=1u<<(i-6);foreignDirty=true;}dirty=true;}
        ImGui::PopID();ImGui::SetCursorPos(saved);
        char const* labels[]{"情報","装備","左手","満腹","チャンク","状態効果","設計図","材料","TabTPS Tab","TabTPS Action","TabTPS Boss"};
        ImVec4 clip{a.x+1,a.y+1,z.x-1,z.y-1};
        draw->AddText(ImGui::GetFont(),std::clamp(ImGui::GetFontSize()*ratio,8.f,12.f),{a.x+2,a.y+2},IM_COL32_WHITE,labels[i],nullptr,0,&clip);
    }
    if(selectedBox)draw->AddRect(selectedMin,selectedMax,IM_COL32(255,160,170,255),0.f,0,2.f);
    ImGui::Dummy({display.x*ratio,display.y*ratio});
    ImGui::SeparatorText("選択したHUDの位置・倍率");
    ImGui::TextWrapped("%s",localName(unsigned(selected)));
    // A preview click can change selected in this very frame, including crossing
    // the local/foreign boundary. Derive ownership AFTER the preview too.
    bool const editingForeign=isForeign(unsigned(selected));
    HudTransform transform=editingForeign?HudTransform{foreign[selected-6].custom!=0,foreign[selected-6].x,foreign[selected-6].y,foreign[selected-6].scale,int(foreign[selected-6].anchor)}
        :localTransform(draft,static_cast<unsigned>(selected));
    bool edited=false;edited|=ImGui::Checkbox("位置を指定",&transform.custom);
    edited|=ImGui::SliderFloat("倍率",&transform.scale,.5f,3,"%.2f");
    edited|=ImGui::Combo("基準位置",&transform.anchor,"左上\0上中央\0右上\0左中央\0中央\0右中央\0左下\0下中央\0右下\0");
    edited|=ImGui::InputFloat("横のずれ",&transform.x,1,10);edited|=ImGui::InputFloat("縦のずれ",&transform.y,1,10);
    if(ImGui::Button("基準へ揃える")){transform.custom=true;transform.x=transform.y=0;edited=true;}ImGui::SameLine();
    if(ImGui::Button("初期化")){transform={};edited=true;}
    if(edited){if(validHudTransform(transform)){
        if(!editingForeign&&selected<5){draft.panels[selected]=transform;localDirty=true;}
        else if(!editingForeign&&selected==5){draft.effects=transform;localDirty=true;}
        else if(tabTpsLayoutTarget(selected)){draft.tabTps[selected-8]=transform;localDirty=true;}
        else {auto& value=foreign[selected-6];value.custom=transform.custom;value.x=transform.x;value.y=transform.y;value.scale=transform.scale;value.anchor=transform.anchor;foreignDirtyMask|=1u<<(selected-6);foreignDirty=true;}
        dirty=true;}}
    if(!foreignReady)disabledTextWrapped("LHoloの配置連携は未準備です。Praxisの配置は編集できます。");
}
}
