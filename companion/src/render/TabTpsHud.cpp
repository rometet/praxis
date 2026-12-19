#include "platform/TabTpsClient.h"
#include "core/Settings.h"
#include "core/TabTpsDisplayPolicy.h"
#include "core/TabTpsDisplayStorage.h"
#include "core/TopHudLayout.h"
#include "gui/GuiBridge.h"
#include "runtime/InformationRuntime.h"
#include "render/InformationHud.h"
#include "ll/api/mod/NativeMod.h"
#include <Windows.h>
#include <imgui.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace praxis::companion::tabtps {
namespace {
namespace v2=source;
struct DisplaySettings{
    bool tabEnabled=false;
    bool actionbarEnabled=false;
    bool bossbarEnabled=false;
    bool customOverlayNoPlayerList=false;
    std::string header="";
    std::string footer="tps,mspt";
    std::string actionbar="tps,mspt,ping";
    std::string bossbar="tps,mspt,ping";
    std::string separator=" ";
    v2::Fill fill=v2::Fill::Mspt;
    int notches=20;
    float tabYOffset=22.f;
    float fontScale=1.25f;
};
struct Store{
    std::mutex mutex;
    bool loaded{};
    DisplaySettings options;
    std::filesystem::path file;
    std::string error;
    bool savePending{};
    ULONGLONG savePendingSince{};
};
Store& store(){static auto* p=new Store;return *p;}

bool validModules(std::string_view csv){
    std::vector<v2::Module> x;return v2::modules(csv,x);
}
std::filesystem::path configPath() {
    auto m=ll::mod::NativeMod::current();
    if(!m)return {};
    return m->getConfigDir()/"tabtps-display-v2.ini";
}
bool boolean(std::string const& value,bool& out) {
    if(value=="0"){out=false;return true;}
    if(value=="1"){out=true;return true;}
    return false;
}
void loadLocked(Store& state) {
    if(state.loaded)return;
    state.loaded=true;
    try {state.file=configPath();}catch(...){state.error="Cannot resolve mod config path";return;}
    if(state.file.empty())return;
    std::ifstream in(state.file);
    if(!in)return;
    std::string line;
    while(std::getline(in,line)){
        auto n=line.find('=');
        if(n==line.npos||n>=100)continue;
        auto key=line.substr(0,n),value=line.substr(n+1);
        if(!value.empty()&&value.back()=='\r')value.pop_back();
        auto& cfg=state.options;
        if(key=="tab")boolean(value,cfg.tabEnabled);
        else if(key=="actionbar")boolean(value,cfg.actionbarEnabled);
        else if(key=="bossbar")boolean(value,cfg.bossbarEnabled);
        else if(key=="hidePlayers")boolean(value,cfg.customOverlayNoPlayerList);
        else if(key=="header" && value.size()<=160 && validModules(value))cfg.header=value;
        else if(key=="footer" && value.size()<=160 && validModules(value))cfg.footer=value;
        else if(key=="actionModules" && value.size()<=160 && validModules(value))cfg.actionbar=value;
        else if(key=="bossModules" && value.size()<=160 && validModules(value))cfg.bossbar=value;
        else if(key=="separator" && display::validSeparator(value))cfg.separator=value;
        else if(key=="fill"){try {int v=std::stoi(value);if(v>=0&&v<=3)cfg.fill=static_cast<v2::Fill>(v);}catch(...){}}
        else if(key=="notches"){try {int v=std::stoi(value);if(v==0||v==6||v==10||v==12||v==20)cfg.notches=v;}catch(...){}}
        else if(key=="offsetY"){try{float v=std::stof(value);if(std::isfinite(v)&&v>=0&&v<=400)cfg.tabYOffset=v;}catch(...){}}
        else if(key=="fontScale"){try{float v=std::stof(value);if(display::validFontScale(v))cfg.fontScale=v;}catch(...){}}
    }
}
void saveSettingsLocked(Store& state) {
    auto const& cfg=state.options;
    std::ostringstream out;
    out<<"# Bedrock port options, not original Java TabTPS config\n";
    out<<"tab="<<cfg.tabEnabled<<"\nactionbar="<<cfg.actionbarEnabled
       <<"\nbossbar="<<cfg.bossbarEnabled
       <<"\nhidePlayers="<<cfg.customOverlayNoPlayerList
       <<"\nheader="<<cfg.header<<"\nfooter="<<cfg.footer
       <<"\nactionModules="<<cfg.actionbar<<"\nbossModules="<<cfg.bossbar
       <<"\nseparator="<<cfg.separator
       <<"\nfill="<<int(cfg.fill)<<"\nnotches="<<cfg.notches
       <<"\noffsetY="<<cfg.tabYOffset<<"\nfontScale="<<cfg.fontScale<<"\n";
    auto const result=display::writeDisplaySettings(state.file,out.str());
    if(result==display::DisplayStorageResult::WriteFailed){
        state.error="Cannot write settings";
        return;
    }
    if(result==display::DisplayStorageResult::ReplaceFailed){
        state.error="Settings save failed";
        return;
    }
    state.error.clear();
    state.savePending=false;
}
void flushSettingsLocked(Store& state,bool force=false) {
    if(!state.savePending)return;
    auto const now=GetTickCount64();
    if(!display::displaySaveDue(now,state.savePendingSince,force))return;
    state.savePendingSince=now;
    saveSettingsLocked(state);
}
DisplaySettings snapshotSettings() {
    auto& state=store();
    std::lock_guard lock(state.mutex);
    loadLocked(state);
    flushSettingsLocked(state);
    return state.options;
}
void applySettings(DisplaySettings const& cfg,bool deferSave=false){
    {
        auto& state=store();
        std::lock_guard lock(state.mutex);
        loadLocked(state);
        state.options=cfg;
        if(!state.file.empty()){ // settings still work in session
            state.savePending=true;
            state.savePendingSince=GetTickCount64();
            flushSettingsLocked(state,!deferSave);
        }
    }
    clearPanelSnapshots();
}
bool foreground(){
    DWORD owner{};
    HWND window=GetForegroundWindow();
    return window && GetWindowThreadProcessId(window,&owner)
        && owner==GetCurrentProcessId();
}
bool inputContext(){
    return runtimeReady.load(std::memory_order_acquire)
        && inputAllowed.load(std::memory_order_acquire)
        && !guiInputCaptured()&&foreground();
}
bool tabPressed(){
    return inputContext() && (GetAsyncKeyState(VK_TAB)&0x8000)!=0;
}
std::vector<v2::Colored> renderLine(
    v2::Snapshot const& s,std::string const& csv,std::string const& separator){
    std::vector<v2::Module> modules;
    if(!v2::modules(csv,modules))return {};
    return v2::render(s,modules,separator);
}
ImVec4 color(std::uint32_t c){
    return {float((c>>16)&255)/255.f,float((c>>8)&255)/255.f,float(c&255)/255.f,1.f};
}
// Java-style, unobtrusive, transparent HUD. Draw straight into ImGui's
// foreground list: a layout Window (even AlwaysAutoResize + NoBackground)
// clips per-character gradient text and creates unwanted dark rectangles.
// Text and its one-pixel Minecraft-like shadow never capture input.
struct TextGeometry {
    float width{};
    float height{};
    float x{};
    float y{};
    float unclampedWidth{};
    float pixelSize{};
};
struct ColoredGlyph {
    std::size_t length{};
    char32_t codepoint{};
};
ColoredGlyph coloredGlyph(std::vector<v2::Colored> const& line,std::size_t offset) noexcept {
    unsigned char bytes[4]{};
    auto const count=std::min<std::size_t>(4,line.size()-offset);
    for(std::size_t i=0;i<count;++i)
        bytes[i]=static_cast<unsigned char>(line[offset+i].c);
    display::Utf8Codepoint decoded{};
    if(display::decodeUtf8(bytes,count,decoded))return {decoded.length,decoded.value};
    return {1,static_cast<unsigned char>(line[offset].c)};
}
float coloredGlyphAdvance(ImFont* font,ColoredGlyph const& glyph,float scale) {
    return font->GetCharAdvance(static_cast<ImWchar>(glyph.codepoint))*scale;
}
TextGeometry drawColoredLine(ImDrawList* draw, ImVec2 center, float y,
                             std::vector<v2::Colored> const& line,
                             float scale, ImGuiViewport const& view) {
    if(line.empty())return {};
    auto* font=ImGui::GetFont();
    float const pixelSize=ImGui::GetFontSize()*std::clamp(scale,.325f,6.0f);
    float fontSize=pixelSize;
    if(!font || !(fontSize>0.f) || !(font->FontSize>0.f))return {};
    auto measure=[&](float size){
        float advance=0.f;
        for(std::size_t i=0;i<line.size();){
            auto const glyph=coloredGlyph(line,i);
            advance+=coloredGlyphAdvance(font,glyph,size/font->FontSize);
            i+=glyph.length;
        }
        return advance;
    };
    float width=measure(fontSize);
    float const unclampedWidth=width;
    // The exact same glyph advances are used for measuring AND drawing,
    // so letters never extend beyond their reserved, viewport-clamped area.
    const float limit=std::max(32.f,view.Size.x-24.f);
    if(width>limit && width>0.f){
        fontSize*=limit/width;
        width=measure(fontSize);
    }
    float const minX=view.Pos.x+12.f;
    float const maxX=std::max(minX,view.Pos.x+view.Size.x-12.f-width);
    float const left=std::clamp(center.x-width*.5f,minX,maxX);
    float x=left;
    auto const fontScale=fontSize/font->FontSize;
    for(std::size_t i=0;i<line.size();){
        auto const glyph=coloredGlyph(line,i);
        char text[5]{};
        for(std::size_t j=0;j<glyph.length;++j)text[j]=line[i+j].c;
        if(glyph.codepoint!=U' '){
            draw->AddText(font,fontSize,{x+1.f,y+1.f},
                IM_COL32(0,0,0,180),text,text+glyph.length);
            draw->AddText(font,fontSize,{x,y},
                ImGui::GetColorU32(color(line[i].rgb)),text,text+glyph.length);
        }
        x+=coloredGlyphAdvance(font,glyph,fontScale);
        i+=glyph.length;
    }
    return {width,fontSize+3.f,left,y,unclampedWidth,pixelSize};
}
// Height of one rendered telemetry line. The boss-bar stack also reserves the
// 8 px bar below it, so this must match drawColoredLine/drawWindow exactly
// instead of guessing from unrelated ImGui window padding.
float telemetryLineHeight(float scale) {
    auto* font=ImGui::GetFont();
    if(!font||!(font->FontSize>0.f))return 0.f;
    return ImGui::GetFontSize()*std::clamp(scale,.325f,6.f)+3.f;
}
void displayWindow(std::uint64_t generation,std::size_t panelIndex,ImVec2 anchor,float y,
    std::vector<v2::Colored> const& header,
    std::vector<v2::Colored> const& footer,float opacity,float scale,
    HudTransform const& transform,
    bool boss=false,v2::Snapshot const* sample=nullptr,
    v2::Fill fill=v2::Fill::Mspt,int segments=20) {
    (void)opacity; // The requested Java-style text has no panel background.
    auto* viewport=ImGui::GetMainViewport();
    if(!viewport || !(viewport->Size.x>0.f&&viewport->Size.y>0.f))return;
    auto* draw=ImGui::GetForegroundDrawList();
    auto center=ImVec2{viewport->Pos.x+viewport->Size.x*anchor.x,0.f};
    // The boss bar Y comes from topHudStack, which has already proved that the
    // text + bar fit below Jade. Clamping it again here could silently move it
    // back over the Jade panel on a compact viewport.
    float const requestedY=boss ? std::max(0.f,y)
        : std::clamp(y,6.f,std::max(6.f,viewport->Size.y-24.f));
    float currentY=viewport->Pos.y+requestedY;
    PanelSnapshot panel{};
    panel.generation=generation;
    panel.viewport={viewport->Pos.x,viewport->Pos.y,viewport->Size.x,viewport->Size.y};
    panel.requestedY=requestedY;
    panel.anchorX=anchor.x;
    panel.anchorY=anchor.y;
    panel.transform=transform;
    panel.fontSize=ImGui::GetFontSize();
    panel.boss=boss;
    float minX=std::numeric_limits<float>::max();
    float minY=std::numeric_limits<float>::max();
    float maxX=std::numeric_limits<float>::lowest();
    float maxY=std::numeric_limits<float>::lowest();
    bool any{};
    auto include=[&](float x,float y,float w,float h){
        if(!(w>0.f)||!(h>0.f))return;
        any=true;minX=std::min(minX,x);minY=std::min(minY,y);
        maxX=std::max(maxX,x+w);maxY=std::max(maxY,y+h);
    };
    auto publish=[&](){
        if(any){
            panel.rect={minX,minY,maxX-minX,maxY-minY};
            panel.contentWidth=panel.rect.width;
            panel.contentHeight=panel.rect.height;
            panel.valid=true;
        }
        publishPanelSnapshot(panelIndex,panel);
    };
    if(transform.custom&&validHudTransform(transform)){
        scale*=transform.scale;
        auto* font=ImGui::GetFont();
        if(!font||!(font->FontSize>0.f))return;
        float const pixelSize=ImGui::GetFontSize()*std::clamp(scale,.325f,6.f);
        float const limit=std::max(32.f,viewport->Size.x-24.f);
        auto measure=[&](std::vector<v2::Colored> const& line){
            TextGeometry result{};
            if(line.empty())return result;
            for(std::size_t i=0;i<line.size();){
                auto const glyph=coloredGlyph(line,i);
                result.width+=coloredGlyphAdvance(font,glyph,pixelSize/font->FontSize);
                i+=glyph.length;
            }
            result.height=pixelSize*(result.width>limit?limit/result.width:1.f)+3.f;
            result.width=std::min(result.width,limit);
            return result;
        };
        auto h=measure(header),f=measure(footer);
        float width=std::max(h.width,f.width);
        if(boss)width=std::min(std::max(190.f,width),limit);
        float height=h.height+f.height+(boss?10.f:0.f);
        auto box=placeTabTps({viewport->Size.x*anchor.x-width*.5f,requestedY,width,height},
                             transform,viewport->Size.x,viewport->Size.y);
        // Keep the same 12px horizontal and 4px bottom safety margins as the draw pass.
        float x=std::clamp(box.x,12.f,std::max(12.f,viewport->Size.x-12.f-box.width));
        center.x=viewport->Pos.x+x+box.width*.5f;
        currentY=viewport->Pos.y+std::clamp(box.y,0.f,std::max(0.f,viewport->Size.y-height-4.f));
    }
    panel.referenceScale=scale;
    panel.referencePixelSize=panel.fontSize*std::clamp(scale,.325f,6.f);
    float lineWidth=0.f;
    auto drawLine=[&](std::vector<v2::Colored> const& line){
        if(line.empty())return;
        auto g=drawColoredLine(draw,center,currentY,line,scale,*viewport);
        if(g.width>0.f&&g.height>0.f){
            include(g.x,currentY,g.width,g.height);
            if(panel.lineCount<panel.lineWidths.size()){
                panel.lineWidths[panel.lineCount]=g.unclampedWidth;
                ++panel.lineCount;
                panel.referencePixelSize=g.pixelSize;
            }
        }
        currentY+=g.height;
        lineWidth=std::max(lineWidth,g.width);
    };
    drawLine(header);
    drawLine(footer);
    if(!boss){publish();return;}
    // Original Java semantics: notched bar fill and grade color; unlike
    // Java's title, the label is drawn without a rectangular background.
    const auto grade=sample?v2::bossGrade(*sample,fill):v2::Grade::Missing;
    const auto progress=sample?v2::bossProgress(*sample,fill):std::optional<float>{};
    const auto rgb=(grade==v2::Grade::Good)?v2::green
        :(grade==v2::Grade::Medium)?v2::yellow
        :(grade==v2::Grade::Low)?v2::red:v2::gray;
    float const width=std::min(std::max(190.f,lineWidth),
                               std::max(32.f,viewport->Size.x-24.f));
    auto const chunks=segments<=0?1:segments;
    float const gap=segments<=0?0.f:2.f;
    float const barW=std::max(1.f,(width-gap*(chunks-1))/chunks);
    float const left=center.x-width*.5f;
    if(currentY+9.f>viewport->Pos.y+viewport->Size.y-4.f){publish();return;}
    include(left,currentY,width,8.f);
    const auto fraction=progress?std::clamp(*progress,0.f,1.f):0.f;
    for(int i=0;i<chunks;++i){
        const float x=left+i*(barW+gap);
        draw->AddRectFilled({x,currentY},{x+barW,currentY+8.f},
                            IM_COL32(48,48,48,135),1.f);
        float const local=std::clamp(fraction*chunks-i,0.f,1.f);
        if(progress&&local>0.f)
            draw->AddRectFilled({x,currentY},{x+barW*local,currentY+8.f},
                                ImGui::GetColorU32(color(rgb)),1.f);
    }
    publish();
}
bool inputCsv(char const* label,std::string& current,bool& changed){
    char buffer[192]{};
    std::snprintf(buffer,sizeof(buffer),"%s",current.c_str());
    if(ImGui::InputText(label,buffer,sizeof(buffer))){
        std::string proposal=buffer;
        if(proposal.size()<=160 && validModules(proposal)){
            current=proposal;changed=true;
        }
        else ImGui::TextDisabled("モジュールIDが不正です。tps,mspt,ping,cpu,memory,players を使用してください。");
        return true;
    }
    return false;
}
}
bool suppressVanillaTabKey(int keyCode) noexcept {
    if(keyCode!=VK_TAB)return false;
    try{
        auto cfg=snapshotSettings();
        return cfg.tabEnabled && cfg.customOverlayNoPlayerList && inputContext();
    }catch(...){return false;}
}
bool tabHudNeeded() noexcept {
    try{
        auto cfg=snapshotSettings();
        return inputContext()&&(cfg.actionbarEnabled||cfg.bossbarEnabled
            ||(cfg.tabEnabled&&tabPressed()));
    }catch(...){return false;}
}
void drawTabHud(void* ctx) noexcept {
    clearPanelSnapshots();
    if(!ctx||!tabHudNeeded())return;
    auto const generation=worldGeneration.load();
    auto* previous=ImGui::GetCurrentContext();
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx));
    try{
        const auto cfg=snapshotSettings();
        auto const layouts=informationOptions()->hudLayouts.tabTps;
        auto sample=telemetryView(GetTickCount64());
        v2::Snapshot unknown{};
        auto const& view=sample?*sample:unknown;
        if(cfg.tabEnabled&&tabPressed()){
            // Source Java tab header/footer are modelled independently.
            // Hide-players option uses an independent performance-only canvas;
            // native Bedrock player list suppression requires input hook audit.
            auto head=renderLine(view,cfg.header,cfg.separator);
            auto foot=renderLine(view,cfg.footer,cfg.separator);
            if(!head.empty()||!foot.empty()){
                // Déesse/Bedrock's native list may occupy up to 360 px.
                // Keep the Java-style telemetry footer BELOW that list.
                const float y=cfg.tabYOffset
                    +(cfg.customOverlayNoPlayerList?0.f:365.f);
                displayWindow(generation,0,{.5f,0.f},y,
                    head,foot,0.f,cfg.fontScale,layouts[0]);
            }
        }
        if(cfg.actionbarEnabled){
            // No fresh sample (server stopped sending, or the 2.5 s freshness
            // window expired): say so explicitly. Rendering one row of "--"
            // dashes looked like a live reading and hid the difference between
            // "healthy" and "no telemetry" from both players and automation.
            std::vector<v2::Colored> list;
            if(sample)list=renderLine(view,cfg.actionbar,cfg.separator);
            else v2::appendSolid(list,"TabTPS: データなし",v2::gray);
            if(!list.empty()){
                const auto* viewport=ImGui::GetMainViewport();
                const float height=viewport?viewport->Size.y:0.f;
                // Native hotbar/health usually occupy the bottom ~130 px.
                // Place Java-like action text ABOVE them, never over slots.
                displayWindow(generation,1,{.5f,0.f},
                    std::max(20.f,height-215.f),{},list,0.f,cfg.fontScale,layouts[1]);
            }
        }
        // The native player list uses the same top-center area as the
        // original boss bar. Suppress the boss HUD only while Tab is held;
        // its user-enabled state is kept intact and restored on key release.
        if(cfg.bossbarEnabled && !(cfg.tabEnabled&&tabPressed())){
            auto list=renderLine(view,cfg.bossbar,cfg.separator);
            // Deterministic top-centre stacking with the Jade panel. The Jade
            // renderer publishes its ACTUAL rectangle for this frame; merely
            // enabling the feature no longer reserves a band. Therefore the
            // boss bar stays at the very top while looking at air, and moves
            // below Jade only while a panel is really on screen. A missing or
            // stale rectangle fails closed to the top position.
            auto const jade=jadeHudBounds();
            bool const jadeVisible=jade.width>0.f&&jade.height>0.f;
            auto const* viewport=ImGui::GetMainViewport();
            float const height=viewport?viewport->Size.y:0.f;
            // Actual drawn content: the telemetry line first, then the 8 px
            // notched bar. Reserve exactly that, not a generic window row.
            float const lineHeight=telemetryLineHeight(cfg.fontScale);
            float const bossHeight=lineHeight>0.f?lineHeight+10.f:0.f;
            auto const stack=topHudStack(height,jadeVisible,jade.y,
                jade.y+jade.height,bossHeight);
            if(layouts[2].custom||stack.tabBossVisible)
                displayWindow(generation,2,{.5f,0.f},stack.tabBossY,
                    {},list,0.f,cfg.fontScale,layouts[2],true,sample?&*sample:nullptr,
                    cfg.fill,cfg.notches);
        }
    }catch(...){clearPanelSnapshots();}
    ImGui::SetCurrentContext(previous);
}
void drawTabTpsSettingsPage() noexcept {
    try{
        auto cfg=snapshotSettings();
        bool changed=false;
        bool deferSave=false;
        ImGui::TextUnformatted("TabTPS");
        ImGui::TextDisabled("原典: jpenilla/TabTPS e0e55e9 (MIT) のBedrock向け移植");
        ImGui::TextWrapped("サーバーが送る計測値をそのまま表示します。BDSの60秒TPS、シミュレーションMSPT、プレイヤーごとのping、OS CPU、プロセスRAM、オンライン人数を独立に取得します。");
        ImGui::SeparatorText("独立した表示（初期値はOFF）");
        changed|=ImGui::Checkbox("Tab表示を有効にする",&cfg.tabEnabled);
        changed|=ImGui::Checkbox("Action Bar HUDを有効にする",&cfg.actionbarEnabled);
        changed|=ImGui::Checkbox("Boss Bar HUDを有効にする",&cfg.bossbarEnabled);
        changed|=ImGui::Checkbox("バニラのプレイヤー一覧を隠す（性能表示のみ）",&cfg.customOverlayNoPlayerList);
        ImGui::TextDisabled("OFF: バニラのプレイヤー一覧を表示し、その下に性能表示を追加します。");
        ImGui::SeparatorText("表示順（カンマ区切り）");
        inputCsv("Tabヘッダー（既定は空）",cfg.header,changed);
        inputCsv("Tabフッター",cfg.footer,changed);
        inputCsv("Action Bar",cfg.actionbar,changed);
        inputCsv("Boss Bar",cfg.bossbar,changed);
        char sep[display::separatorMaxBytes+1]{};
        std::snprintf(sep,sizeof(sep),"%s",cfg.separator.c_str());
        if(ImGui::InputText("区切り文字",sep,sizeof(sep))){
            std::string_view const value(sep);
            if(display::validSeparator(value)){
                cfg.separator=std::string(value);changed=true;
            }
        }
        ImGui::SeparatorText("Boss Bar");
        int fill=static_cast<int>(cfg.fill);
        char const* types[]={"MSPT","TPS","MSPT（反転）","TPS（反転）"};
        if(ImGui::Combo("塗り方",&fill,types,4)){
            cfg.fill=static_cast<v2::Fill>(fill);changed=true;
        }
        int notches=0;
        int const options[]{0,6,10,12,20};
        for(int i=0;i<5;++i)if(cfg.notches==options[i])notches=i;
        char const* overlays[]={"進捗バー","6分割","10分割","12分割","20分割"};
        if(ImGui::Combo("目盛り",&notches,overlays,5)){
            cfg.notches=options[notches];changed=true;
        }
        bool const offsetChanged=ImGui::SliderFloat(
            "Tabフッターの追加Yオフセット",&cfg.tabYOffset,0.f,300.f,"%.0f px");
        bool const scaleChanged=ImGui::SliderFloat(
            "表示倍率",&cfg.fontScale,display::minFontScale,display::maxFontScale,"%.2fx");
        changed|=offsetChanged||scaleChanged;
        deferSave|=offsetChanged||scaleChanged;
        if(changed)applySettings(cfg,deferSave);
        ImGui::SeparatorText("現在の観測値（偽のTPSへフォールバックしません）");
        auto snapshot=telemetryView(GetTickCount64());
        if(snapshot){
            auto fields=v2::render(*snapshot,{v2::Module::Tps,v2::Module::Mspt,v2::Module::Ping,
              v2::Module::Cpu,v2::Module::Memory,v2::Module::Players});
            ImGui::TextWrapped("%s",v2::plain(fields).c_str());
            if(snapshot->tpsCenti<0)ImGui::TextDisabled("60秒TPSを計測中です。");
        }else ImGui::TextDisabled("新しいTabTPS v2テレメトリがありません（対応サーバーへ接続してください）。");
        ImGui::TextDisabled("RAMはBDSプロセスのWorking Set / Private Commitで、Javaヒープではありません。");
        ImGui::TextDisabled("表示は250msごとに更新されます。サーバー側の計測は独立しています。");
        {
            auto& state=store();
            std::lock_guard lock(state.mutex);
            if(!state.error.empty()){
                std::string_view error=state.error;
                if(error=="Cannot resolve mod config path")ImGui::TextDisabled("設定ファイルの場所を解決できません。");
                else if(error=="Cannot write settings"||error=="Settings save failed")
                    ImGui::TextDisabled("設定を保存できませんでした。");
                else ImGui::TextDisabled("状態: %s",state.error.c_str());
            }
        }
    }catch(...){ImGui::TextUnformatted("TabTPSの設定を表示できません");}
}
} // namespace praxis::companion::tabtps
