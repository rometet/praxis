#define PRAXIS_GUI_HEADLESS_TEST
#include "../src/gui/GuiBridge.cpp"
#include "resourcepacks/PackBrowser.h"
#include <imgui_internal.h>
#include <backends/imgui_impl_dx11.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <fstream>
#include <chrono>
#include <limits>
#include <thread>
#include <stdexcept>
#include <set>
#include "JapaneseUiText.inc"

namespace praxis::companion {
RuntimeConfig testConfig;
// The GUI test links policy/UI only; native FastBlockPlacement hooks are
// deliberately not registered or linked into this synthetic ImGui harness.
bool fastBlockPlacementRemoteTrial() noexcept {return false;}
void setFastBlockPlacementRemoteTrial(bool) noexcept {}
bool fastBlockPlacementRemoteTrialTripped() noexcept {return false;}
bool fastBlockPlacementNativeTimingRejected() noexcept {return false;}
void resetFastBlockPlacementRemoteSafety() noexcept {}
bool fastBlockPlacementWireProbe() noexcept {return false;}
void setFastBlockPlacementWireProbe(bool) noexcept {}
bool fastBlockPlacementWireProbeFailed() noexcept {return false;}
bool fastBlockPlacementWireProbeInstalled() noexcept {return false;}
char const* handRestockStatus() noexcept {return "未実行";}
unsigned mapCalls{}, infoCalls{}, previewCalls{}, cameraStatusCalls{}, checks{}, frames{};
std::uint32_t lastBindingEdits{};
std::uint64_t testRevision{},testProfile{};
bool testUpdateResult=true,testFlushResult=true;
char const* cameraStatusFixture="OFF";
char const* cameraCandidateStatus() noexcept {
    ++cameraStatusCalls;
    return cameraStatusFixture;
}
RuntimeConfig runtimeConfigSnapshot() { return testConfig; }
bool updateRuntimeConfig(RuntimeConfig const& next) { testConfig = next; return true; }
RuntimeConfigView runtimeConfigView() {return {testConfig,testRevision,testProfile};}
bool updateRuntimeConfigIfRevision(RuntimeConfig const& next,std::uint64_t revision,std::uint32_t edits) {lastBindingEdits=edits;if(revision!=testRevision||!testUpdateResult)return false;++testRevision;return updateRuntimeConfig(next);}
bool flushRuntimeConfig() noexcept { return testFlushResult; }
bool flushRuntimeConfigAndWait(std::uint64_t,unsigned) noexcept { return testFlushResult; }
LegacyOreUiStatusSnapshot runtimeLegacyOreUiStatus() { return {}; }
bool retryLegacyOreUiApplication() noexcept { return true; }
std::string miniHudWorldScopeStatus() { return "headless / オーバーワールド / 保存済み 0 件"; }
bool resetCurrentMiniHudShapeWorld() noexcept { return true; }
std::vector<std::string> listRuntimeProfiles() { return {"Example"}; }
bool saveRuntimeProfile(std::string const&) noexcept { return true; }
bool loadRuntimeProfile(std::string const&) noexcept { return true; }
bool deleteRuntimeProfile(std::string const&) noexcept { return true; }
std::string configStorageStatus() { return "Configuration saved"; }
std::shared_ptr<DeathLogSnapshot const> deathLogSnapshot() noexcept {
    static auto const snapshot=std::make_shared<DeathLogSnapshot>();
    return snapshot;
}
bool clearDeathLog() noexcept { return true; }
bool informationHudNeeded() noexcept { return true; }
bool effectHudNeeded() noexcept { return false; }
bool debugHudNeeded() noexcept { return false; }
bool foodHudNeeded() noexcept { return false; }
std::shared_ptr<InformationOptions const> informationOptions() noexcept {return std::make_shared<InformationOptions>(testConfig.informationOptions);}
void drawEffectHud(void*) noexcept {}
void drawDebugHud(void*) noexcept {}
void drawFoodHud(void*) noexcept {}
bool shulkerPreviewNeeded() noexcept { return true; }
bool mapHudNeeded() noexcept { return true; }
bool blockInfoHudNeeded() noexcept { return false; }
void drawBlockInfoHud(void*) noexcept {}
void drawInformationHud(void*) noexcept { ++infoCalls; }
void drawShulkerPreviewContent(void*) noexcept { ++previewCalls; }
void drawMapHud(void*) noexcept { ++mapCalls; }
namespace tabtps {
bool tabHudNeeded() noexcept { return false; }
void drawTabHud(void*) noexcept {}
void drawTabTpsSettingsPage() noexcept {}
}
void drawCommandKeysPage(RuntimeConfig&, bool&) {}
void cancelCommandKeysCapture() noexcept {}
// QuickTrade was removed from the production UI; no stubs are needed here.
// Map's terrain/settings runtime has its own integration tests. Here the stub
// verifies that the existing Map page still reaches its actual consumer API.
void drawMapSettings() noexcept { ++mapCalls; ImGui::TextUnformatted("Map settings consumer"); }
std::array<int,map::mapActionCount> testMapKeys{};
std::array<int,map::mapActionCount> mapActionBindings() noexcept {return testMapKeys;}
bool setMapActionBinding(map::MapAction action,int key) noexcept {
    if(unsigned(action)>=testMapKeys.size())return false;
    testMapKeys[unsigned(action)]=key;
    return true;
}
HudRect durabilityHudBounds() noexcept { return {}; }
HudRect informationHudBounds() noexcept { return {}; }
std::shared_ptr<InformationSnapshot const> informationSnapshot() noexcept {
    static auto const snapshot = std::make_shared<InformationSnapshot>(); return snapshot;
}
std::shared_ptr<BlockStateSample const> lastInspectedBlockSample() noexcept { return {}; }
void logGuiInfo(char const*) noexcept {}
void logGuiError(char const* message) noexcept { std::fprintf(stderr, "%s\n", message); }
namespace map {
unsigned graphicsCalls{}, graphicsResets{};
ID3D11Device* suppliedDevice{};
ID3D11DeviceContext* suppliedContext{};
void setMapGraphics(ID3D11Device* device,ID3D11DeviceContext* context) noexcept {
    ++graphicsCalls; suppliedDevice=device; suppliedContext=context;
}
void clearMapGraphics() noexcept { ++graphicsResets; suppliedDevice=nullptr; suppliedContext=nullptr; }
}
}

namespace {
using namespace praxis::companion;
using Microsoft::WRL::ComPtr;
void check(bool success, char const* message) {
    ++checks;
    if (!success) throw std::runtime_error(message);
}
std::filesystem::path preparePackUiFixture(){
    auto root=std::filesystem::temp_directory_path()/("PraxisPackUi-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    check(std::filesystem::create_directory(root),"unique owned pack UI fixture");
    for(unsigned i=1;i<=2;++i){
        auto folder=root/std::to_string(i);std::filesystem::create_directories(folder/"textures");
        std::ofstream file(folder/"manifest.json",std::ios::binary);
        file<<"{\"format_version\":2,\"header\":{\"name\":\""<<std::string(200,'A')<<i
            <<"\",\"uuid\":\"00000000-0000-0000-0000-00000000000"<<i
            <<"\",\"version\":[1,0,0]},\"modules\":[{\"type\":\"resources\",\"uuid\":\"00000000-0000-0000-0000-00000000010"
            <<i<<"\",\"version\":[1,0,0]}]}";
        file.close();check(bool(file),"owned UI manifest written");
    }
    check(packs::startBrowser()&&packs::requestScan(root),"actual background browser admits UI fixture");
    auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(packs::browserView().busy&&std::chrono::steady_clock::now()<deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    auto view=packs::browserView();
    check(!view.busy&&view.catalog->complete&&view.catalog->packs.size()==2,"actual local catalog available to resource page");
    return root;
}
void checkJapaneseGlyphs(ImFont* font) {
    std::vector<unsigned int> missing;
    for(auto* text:japaneseUiCorpus)while(*text) {
        unsigned int character{};int const bytes=ImTextCharFromUtf8(&character,text,nullptr);
        check(bytes>0,"valid UTF-8 in actual UI corpus");text+=bytes;
        if(character<32)continue;
        if(!font->FindGlyphNoFallback(static_cast<ImWchar>(character))) {
            if(std::find(missing.begin(),missing.end(),character)==missing.end())missing.push_back(character);
        }
    }
    // First-run Japanese labels for the independent Lamium coexistence / block compare pages.
    for(auto* text:{"ブロック比較","互換性","状態","対象","基準","基準を消去",
                    "比較結果: 一致","比較結果: 異なる","このブロックを基準にする",
                    "クイック切替","詳細設定","表示項目","位置・外観","検出状況",
                    "使い方","未取得","情報","保存","リソパ","未検出",
                    "実験的機能","非推奨","試験的","自己責任","隔離","保存値","実行状態","有効化"}) {
        while(*text) {
            unsigned int character{};int const bytes=ImTextCharFromUtf8(&character,text,nullptr);
            check(bytes>0,"new UI label has valid UTF-8");text+=bytes;
            if(character<32)continue;
            if(!font->FindGlyphNoFallback(static_cast<ImWchar>(character))
                &&std::find(missing.begin(),missing.end(),character)==missing.end())
                missing.push_back(character);
        }
    }
    for(auto character:missing)std::fprintf(stderr,"Missing UI glyph U+%04X\n",character);
    check(missing.empty(),"rendered Japanese characters are available in existing font atlas");
}
void saveRender(char const* path, ImDrawData* data, int width, int height) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
          nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "WARP device");
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width; desc.Height = height; desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> image;
    ComPtr<ID3D11RenderTargetView> target;
    check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &image)), "offscreen target");
    check(SUCCEEDED(device->CreateRenderTargetView(image.Get(), nullptr, &target)), "offscreen view");
    auto* view = target.Get();
    context->OMSetRenderTargets(1, &view, nullptr);
    float const background[]{0.09f, 0.1f, 0.12f, 1.0f};
    context->ClearRenderTargetView(view, background);
    auto const fontTextureBeforeUpload = ImGui::GetIO().Fonts->TexID;
    check(ImGui_ImplDX11_Init(device.Get(), context.Get()), "offscreen backend");
    check(ImGui_ImplDX11_CreateDeviceObjects(), "offscreen font texture");
    std::vector<std::pair<ImDrawCmd*,ImTextureID>> temporaryTextures;
    for (auto* list:data->CmdLists)
        for (auto& command:list->CmdBuffer)
            if (command.TextureId==fontTextureBeforeUpload) {
                temporaryTextures.emplace_back(&command,command.TextureId);
                command.TextureId=ImGui::GetIO().Fonts->TexID;
            }
    ImGui_ImplDX11_RenderDrawData(data);
    desc.BindFlags = 0; desc.Usage = D3D11_USAGE_STAGING; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> readback;
    check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &readback)), "readback texture");
    context->CopyResource(readback.Get(), image.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "readback");
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    unsigned drawnPixels{};
    for (int y=0; y<height; ++y) {
        auto const* row = static_cast<unsigned char*>(mapped.pData)+y*mapped.RowPitch;
        for (int x=0; x<width; ++x) {
            out.write(reinterpret_cast<char const*>(row+x*4), 3);
            if (row[x*4]!=23 || row[x*4+1]!=26 || row[x*4+2]!=31) ++drawnPixels;
        }
    }
    context->Unmap(readback.Get(), 0);
    // Multiple captures can use the same frame. Never leave an SRV from the
    // temporary WARP device in the borrowed draw commands after shutdown.
    for(auto const& [command,texture]:temporaryTextures)command->TextureId=texture;
    ImGui_ImplDX11_Shutdown();
    check(out.good(), "render artifact write");
    check(drawnPixels>10000, "offscreen artifact contains rendered Praxis pixels");
}
ImGuiWindow* activeWindow(ImGuiContext* context, char const* fragment) {
    for (auto* window : context->Windows)
        if (window->Active && std::string_view(window->Name).find(fragment)!=std::string_view::npos)
            return window;
    return nullptr;
}
ImGuiID bindingId(ImGuiWindow* window, int slot, char const* label) {
    int const group=0;
    int const section=slot==20||slot==21||slot==26?2:1;
    auto seed=ImHashData(&section,sizeof(section),window->ID);
    seed=ImHashData(&group,sizeof(group),seed);
    seed=ImHashData(&slot,sizeof(slot),seed);
    return ImHashStr(label,0,seed);
}
void navigationFrame(ImGuiContext* context) {
    ImGui::NewFrame();
    drawPraxisContent(context);
    check(context->ErrorCountCurrentFrame==0,"navigation has no ImGui errors");
    check(context->FontStack.empty()&&context->ColorStack.empty()&&context->StyleVarStack.empty(),
          "navigation restores borrowed host stacks");
    ImGui::Render(); ++frames;
}
void testModuleListControls(){
    auto* context=ImGui::CreateContext();auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.LogFilename=nullptr;io.DisplaySize={1280,720};io.DeltaTime=1.f/60;io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    testConfig={};legacyGuiState={};check(configureLegacyUiFont(LegacyUiFontFamily::CorporateLogo,18.f),"module list test font");
    unsigned char* px{};int w{},h{};io.Fonts->GetTexDataAsRGBA32(&px,&w,&h);
    auto frame=[&]{navigationFrame(context);};auto settle=[&]{for(int i=0;i<3;++i)frame();};
    std::snprintf(legacyGuiState.search,sizeof(legacyGuiState.search),"%s","NoRender");settle();
    check(moduleRowTestProbes.size()==1,"module search shows one matching card");auto row=moduleRowTestProbes.front();
    check(std::string_view(cardNameFor(row.card))=="NoRender","search result retains stable module identity");
    check(row.detailMax.x<=row.toggleMin.x||row.detailMax.y<=row.toggleMin.y,"module selection and toggle do not overlap");
    auto click=[&](unsigned id){auto* win=activeWindow(context,"##module_card_");check(win&&id,"actual module row widget exists");ImGui::FocusWindow(win);ImGui::SetFocusID(id,win);ImGui::ActivateItemByID(id);frame();frame();};
    auto const* enabled=cardEnabledField(testConfig,row.card);check(enabled!=nullptr,"module has actual persisted enable field");bool before=*enabled;
    click(row.toggle);check(*cardEnabledField(testConfig,row.card)!=before&&legacyGuiState.selected==-1,"row toggle changes only enable state");
    legacyGuiState.moduleStateFilter=*cardEnabledField(testConfig,row.card)?2:1;settle();check(moduleRowTestProbes.empty(),"opposite state filter excludes row");
    legacyGuiState.moduleStateFilter=0;settle();check(moduleRowTestProbes.size()==1,"clearing state filter restores search match");
    row=moduleRowTestProbes.front();click(row.detail);check(legacyGuiState.selected==int(row.card),"clicking feature name opens exact detail");
    io.DisplaySize={640,480};legacyGuiState.selected=-3;settle();
    auto* content=activeWindow(context,"##praxis_content");check(content!=nullptr,"settings scroll child exists");
    check(content->ScrollMax.y>20.f,"settings page has scrollable content at compact size");
    ImGui::SetScrollY(content,content->ScrollMax.y);settle();float const saved=content->Scroll.y;
    check(saved>20.f,"settings scrolled before leaving");
    legacyGuiState.selected=-14;settle();check(content->Scroll.y<=1.f,"information starts at its own top");
    legacyGuiState.selected=-3;settle();check(std::abs(content->Scroll.y-saved)<=1.f,"settings scroll restored after short information page");
    legacyGuiState={};testConfig={};ImGui::DestroyContext(context);std::puts("Module list and independent page scroll restoration PASS");
}
void checkCameraBounds(ImGuiContext* context) {
    auto* content=activeWindow(context,"##praxis_content");
    check(content,"camera settings content exists");
    if(content->DC.CursorMaxPos.x>content->WorkRect.Max.x+1.f) {
        auto const display=ImGui::GetIO().DisplaySize;
        std::fprintf(stderr,"Camera overflow: viewport=%.0fx%.0f font=%d page=%d cursorX=%.2f workMaxX=%.2f contentWidth=%.2f\n",
            display.x,display.y,testConfig.guiStyle.fontFamily,legacyGuiState.selected,
            content->DC.CursorMaxPos.x,content->WorkRect.Max.x,content->WorkRect.GetWidth());
        saveRender("praxis-ui-camera-bounds-failure.ppm",ImGui::GetDrawData(),int(display.x),int(display.y));
    }
    check(content->DC.CursorMaxPos.x<=content->WorkRect.Max.x+1.f,
          "camera labels and controls fit horizontally without clipping");
    check(content->ScrollMax.y>=std::max(0.f,content->ContentSize.y-content->InnerRect.GetHeight())-1.f,
          "camera page vertical overflow remains reachable by scrolling");
}
int cardIndexFor(Feature feature) {
    for (std::size_t i = 0; i < cards.size(); ++i)
        if (cards[i].feature == feature && !hiddenPlacementCard(cards[i].feature))
            return static_cast<int>(i);
    return -1;
}
void testExperimentalQuarantineUi(ImGuiContext* context) {
    auto& io=ImGui::GetIO();
    (void)io;
    testConfig={};
    check(experimentalCardCount()==5,"exactly the five amended modules are quarantined");
    check(experimentalCard(kFastBlockPlacementCard),"FastBlockPlacement is quarantined");
    check(!experimentalCard(kMiniHudCard),"MiniHUD remains a normal feature card");
    check(!experimentalCard(cardIndexFor(Feature::FlexibleBlockPlacement)),
          "FlexibleBlockPlacement remains a normal feature card");
    for(Feature feature:{Feature::FastRightClick,Feature::FastLeftClick,Feature::AngleSnap,
              Feature::AccurateBlockPlacement})
        check(experimentalCard(cardIndexFor(feature)),"the amended feature card is quarantined");

    legacyGuiState={};legacyGuiState.selected=-1;
    for(int i=0;i<2;++i)navigationFrame(context);
    ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
    auto normalText=std::string(context->LogBuffer.c_str());ImGui::LogFinish();ImGui::Render();++frames;
    for(auto const* hidden:{"高速右クリック","高速左クリック","角度スナップ",
              "正確な向きの設置","高速ブロック設置"})
        check(normalText.find(hidden)==std::string::npos,
              "a quarantined module name is absent from the normal feature list");
    check(normalText.find("実験的機能（非推奨）を開く")!=std::string::npos,
          "the normal list exposes only an explicitly labelled experimental entry");

    std::snprintf(legacyGuiState.search,sizeof(legacyGuiState.search),"%s","FastRightClick");
    for(int i=0;i<2;++i)navigationFrame(context);
    ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
    auto searchText=std::string(context->LogBuffer.c_str());ImGui::LogFinish();ImGui::Render();++frames;
    check(searchText.find("条件に一致する機能はありません")!=std::string::npos,
          "searching a quarantined stable name does not surface its card");
    check(searchText.find("高速右クリック")==std::string::npos,
          "the quarantined Japanese name is not revealed by search");
    check(searchText.find("実験的機能（非推奨）を開く")!=std::string::npos,
          "the explicit experimental entry stays reachable after search");
    legacyGuiState.search[0]='\0';

    legacyGuiState.selected=-21;
    for(int i=0;i<2;++i)navigationFrame(context);
    ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
    auto experimentalText=std::string(context->LogBuffer.c_str());ImGui::LogFinish();ImGui::Render();++frames;
    check(experimentalText.find("実験的機能")!=std::string::npos
          &&experimentalText.find("非推奨・試験的")!=std::string::npos,
          "the experimental page is explicitly labelled in Japanese");
    check(experimentalText.find("初期値はOFF")!=std::string::npos,
          "the experimental page renders its explicit opt-in area");
    check(experimentalText.find("保存値:")!=std::string::npos
          &&experimentalText.find("実行状態:")!=std::string::npos,
          "the experimental page separates the saved request from the effective state");
    for(auto const* shown:{"高速右クリック","高速左クリック","角度スナップ",
              "正確な向きの設置","高速ブロック設置"})
        check(experimentalText.find(shown)!=std::string::npos,
              "every quarantined module is listed on the experimental page");

    testConfig.fastRightClick=true;
    testConfig.experimentalFeaturesEnabled=false;
    check(!runtimeSettings(testConfig,kAllRenderPasses,UINT32_MAX).on(Feature::FastRightClick),
          "the saved ON is inert while the opt-in is OFF");
    testConfig.experimentalFeaturesEnabled=true;
    check(runtimeSettings(testConfig,kAllRenderPasses,UINT32_MAX).on(Feature::FastRightClick),
          "the explicit opt-in publishes the saved ON");

    // A stale in-memory route must never render a quarantined detail page while
    // the opt-in is off.
    testConfig.experimentalFeaturesEnabled=false;
    legacyGuiState={};legacyGuiState.selected=cardIndexFor(Feature::FastRightClick);
    navigationFrame(context);
    check(legacyGuiState.selected==-21,
          "a quarantined detail route redirects to the experimental page without opt-in");

    testConfig.experimentalFeaturesEnabled=true;
    legacyGuiState.selected=cardIndexFor(Feature::FastRightClick);
    for(int i=0;i<2;++i)navigationFrame(context);
    ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
    auto detailText=std::string(context->LogBuffer.c_str());ImGui::LogFinish();ImGui::Render();++frames;
    check(detailText.find("実験的機能（非推奨・試験的）")!=std::string::npos,
          "the opted-in detail page keeps the experimental warning");
    auto* content=activeWindow(context,"##praxis_content");
    check(content,"the quarantined detail page renders in the content column");
    ImGui::FocusWindow(content);
    ImGui::SetFocusID(content->GetID("< 実験的機能へ戻る"),content);
    ImGui::ActivateItemByID(content->GetID("< 実験的機能へ戻る"));
    navigationFrame(context);
    check(legacyGuiState.selected==-21,
          "the quarantined detail page returns to the experimental section");

    legacyGuiState={};testConfig={};testConfig.experimentalFeaturesEnabled=true;
}

void testDirectSidebarNavigation(ImGuiContext* context) {
    legacyGuiState={};legacyGuiState.selected=-1;
    for(int i=0;i<3;++i)navigationFrame(context);
    auto findSidebar=[&] {
        for(auto* window:context->Windows)
            if(std::string_view(window->Name).find("##praxis_sidebar")!=std::string_view::npos)
                return window;
        return static_cast<ImGuiWindow*>(nullptr);
    };
    check(findSidebar(),"persistent sidebar exists");
    ImGuiWindow* sidebar{};
    struct Destination { char const* label; int page; };
    constexpr Destination destinations[]{
        {"機能一覧",-1},{"HUD",-8},{"実験的機能",-21},{"コマンドキー",-19},
        {"リソパ",-12},{"ブロック比較",-13},{"地図",-7},
        {"キー割当",-4},{"設定",-3},{"情報",-14}};
    for(auto const& destination:destinations) {
        navigationFrame(context);
        sidebar=findSidebar();
        check(sidebar,"sidebar survives page changes");
        ImGui::FocusWindow(sidebar);
        ImGui::SetFocusID(sidebar->GetID(destination.label),sidebar);
        ImGui::ActivateItemByID(sidebar->GetID(destination.label));
        navigationFrame(context);
        check(legacyGuiState.selected==destination.page,
              "one click on a persistent sidebar label reaches its direct page");
    }
    legacyGuiState={};legacyGuiState.selected=-8;
    for(int i=0;i<3;++i)navigationFrame(context);
    check(std::find(hudSettingsTestSections.begin(),hudSettingsTestSections.end(),"TabTPS")
              !=hudSettingsTestSections.end(),
          "TabTPS is an inline HUD setting, not a separate tab");
    check(std::find(hudSettingsTestSections.begin(),hudSettingsTestSections.end(),
                    "満腹度HUD / AppleSkin")!=hudSettingsTestSections.end(),
          "AppleSkin is merged into the Food HUD card");
    legacyGuiState={};legacyGuiState.selected=-3;
    for(int i=0;i<3;++i)navigationFrame(context);
    ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
    auto settingsText=std::string(context->LogBuffer.c_str());ImGui::LogFinish();ImGui::Render();++frames;
    check(settingsText.find("プロファイルと保存")!=std::string::npos
          &&settingsText.find("UIフォント")!=std::string::npos,
          "settings page combines profiles and display settings");
    legacyGuiState={};legacyGuiState.selected=-1;
}

void testCameraNavigation(ImGuiContext* context,bool captureCompact) {
    for (Feature feature : {Feature::Freelook, Feature::FreeCamera}) {
        auto& io=ImGui::GetIO();
        auto const flags=io.ConfigFlags;
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        int const card=cardIndexFor(feature);
        check(card>=0,"camera feature card exists");
        legacyGuiState={};legacyGuiState.selected=card;
        for(int i=0;i<3;++i)navigationFrame(context);
        checkCameraBounds(context);
        if(captureCompact)
            saveRender(feature==Feature::Freelook?"praxis-ui-camera-freelook-640.ppm"
                                                 :"praxis-ui-camera-free-640.ppm",
                ImGui::GetDrawData(),int(io.DisplaySize.x),int(io.DisplaySize.y));
        auto* content=activeWindow(context,"##praxis_content");
        std::set<ImGuiID> expected{content->GetID("##cameraSensitivity")};
        if(feature==Feature::FreeCamera) {
            expected.insert(content->GetID("##cameraFlightSpeed"));
            expected.insert(content->GetID("##cameraWheelDistance"));
        } else {
            expected.insert(content->GetID("押す間だけ"));
        }
        std::set<ImGuiID> reached;
        ImGui::FocusWindow(content);
        ImGui::SetFocusID(content->GetID("##cameraSensitivity"),content);
        for(int step=0;step<40&&reached.size()<expected.size();++step) {
            io.AddKeyEvent(ImGuiKey_Tab,true);navigationFrame(context);
            io.AddKeyEvent(ImGuiKey_Tab,false);navigationFrame(context);
            navigationFrame(context);
            if(expected.contains(context->NavId)) {
                reached.insert(context->NavId);
                auto* window=context->NavWindow;
                auto rect=ImGui::WindowRectRelToAbs(window,window->NavRectRel[context->NavLayer]);
                check(rect.Min.y>=window->ClipRect.Min.y-1.f&&rect.Max.y<=window->ClipRect.Max.y+1.f,
                      "focused camera control is visible after native ImGui scrolling");
            }
        }
        check(reached==expected,"camera feature page controls are keyboard reachable");
        io.ConfigFlags=flags;
    }
}
void testHotkeyGapNavigation(ImGuiContext* context) {
    auto& io=ImGui::GetIO();auto const flags=io.ConfigFlags;
    io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    legacyGuiState={};legacyGuiState.selected=-4;
    for(int i=0;i<3;++i)navigationFrame(context);
    auto* child=activeWindow(context,"##unified_hotkeys");
    check(child,"unified bindings child exists");
    std::set<ImGuiID> expected,reserved,reached;
    // Rows mirror the production filter: the hidden AccurateBlockPlacement card is
    // not advertised in the unified list either.
    for(int slot=0;slot<int(featureCount);++slot)
        if((ownedFeatureSlotMask&featureRegistryBit(slot)))expected.insert(bindingId(child,slot,"###assign"));
        else for(auto label:{"###assign","解除","初期化"})reserved.insert(bindingId(child,slot,label));
    ImGui::FocusWindow(child);ImGui::SetFocusID(bindingId(child,0,"###assign"),child);
    for(int step=0;step<200&&reached.size()<expected.size();++step) {
        io.AddKeyEvent(ImGuiKey_Tab,true);navigationFrame(context);
        io.AddKeyEvent(ImGuiKey_Tab,false);navigationFrame(context);
        check(!reserved.contains(context->NavId),"reserved storage gaps have no visible binding controls");
        if(expected.contains(context->NavId))reached.insert(context->NavId);
        if(context->NavId==bindingId(child,21,"###assign")) {
            navigationFrame(context);
            saveRender("praxis-ui-hotkeys-camera-640.ppm",ImGui::GetDrawData(),int(io.DisplaySize.x),int(io.DisplaySize.y));
        }
    }
    check(reached==expected,"bindings for every advertised module, including camera20/21, are reachable");
    io.ConfigFlags=flags;
}
void testInventoryActionNavigation(ImGuiContext* context) {
    auto& io=ImGui::GetIO();auto const flags=io.ConfigFlags;io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    legacyGuiState={};legacyGuiState.selected=-4;
    for(int i=0;i<3;++i)navigationFrame(context);
    auto* child=activeWindow(context,"##unified_hotkeys");check(child,"inventory action binding child exists");
    auto actionId=[&](int id){int section=2,group=5;auto seed=ImHashData(&section,sizeof(section),child->ID);seed=ImHashData(&group,sizeof(group),seed);seed=ImHashData(&id,sizeof(id),seed);return ImHashStr("###assign",0,seed);};
    std::set<ImGuiID> expected,reached;for(int i=0;i<4;++i)expected.insert(actionId(i));
    ImGui::FocusWindow(child);ImGui::SetFocusID(bindingId(child,0,"###assign"),child);
    for(int step=0;step<220&&reached.size()<expected.size();++step){
        io.AddKeyEvent(ImGuiKey_Tab,true);navigationFrame(context);io.AddKeyEvent(ImGuiKey_Tab,false);navigationFrame(context);
        if(expected.contains(context->NavId))reached.insert(context->NavId);
    }
    check(reached==expected,"four execution/cancel bindings are reachable through real ImGui navigation");
    saveRender("praxis-ui-inventory-actions-640.ppm",ImGui::GetDrawData(),int(io.DisplaySize.x),int(io.DisplaySize.y));
    for(int page:{13,14}){
        legacyGuiState={};legacyGuiState.selected=page;for(int i=0;i<3;++i)navigationFrame(context);
        auto* content=activeWindow(context,"##praxis_content");check(content,"inventory settings content exists");
        ImGui::FocusWindow(content);ImGui::SetFocusID(content->GetID("< 機能一覧へ戻る"),content);
        std::set<ImGuiID> controls;
        for(auto name:page==13?std::vector<char const*>{"##sortMethod","##sortMaxSteps","収納画面を除外"}:std::vector<char const*>{"まとめ移動で1個残す","##transferMaxSteps","収納画面を除外"})controls.insert(content->GetID(name));
        reached.clear();
        for(int step=0;step<45&&reached.size()<controls.size();++step){
            io.AddKeyEvent(ImGuiKey_Tab,true);navigationFrame(context);io.AddKeyEvent(ImGuiKey_Tab,false);navigationFrame(context);navigationFrame(context);
            if(controls.contains(context->NavId)){reached.insert(context->NavId);auto* win=context->NavWindow;auto rect=ImGui::WindowRectRelToAbs(win,win->NavRectRel[context->NavLayer]);
                check(rect.Min.y>=win->ClipRect.Min.y-1.f&&rect.Max.y<=win->ClipRect.Max.y+1.f,"inventory focused control visible after scrolling");}
        }
        check(reached==controls,"new sort/transfer controls are keyboard reachable");
    }
    io.ConfigFlags=flags;
}
void testPraxisUniquePages(ImGuiContext* context) {
    // Borrowed UI samples are already plain, owned strings.
    auto savedConfig=testConfig;
    testConfig.informationOptions.inspector.blockState=true;
    worldGeneration.store(900);
    auto first=parseBlockStateSample("minecraft:observer @ 1, 2, 3\n{name:observer,states:{facing_direction:2}}",900,100);
    auto same=parseBlockStateSample("minecraft:observer @ 7, 8, 9\n{name:observer,states:{facing_direction:2}}",900,110);
    auto different=parseBlockStateSample("minecraft:observer @ 7, 8, 9\n{name:observer,states:{facing_direction:3}}",900,120);
    check(first&&same&&different,"production UI fixture states parse");
    legacyGuiState={};legacyGuiState.selected=-13;legacyGuiState.pinnedBlock=*first;
    auto drawToLog=[&] {
        ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
        auto result=std::string(context->LogBuffer.c_str());ImGui::LogFinish();
        ImGui::Render();++frames;
        check(context->ErrorCountCurrentFrame==0,"unique page has valid ImGui lifecycle");
        return result;
    };
    blockOnMenuOpen.store(std::make_shared<BlockStateSample const>(*same));
    check(drawToLog().find("比較結果: 一致")!=std::string::npos,
          "same serialized state at another coordinate shown as matching");
    blockOnMenuOpen.store(std::make_shared<BlockStateSample const>(*different));
    check(drawToLog().find("比較結果: 異なる")!=std::string::npos,
          "different observer direction shown as mismatch");
    worldGeneration.store(901);
    check(drawToLog().find("まだ基準を保存していません")!=std::string::npos,
          "entering another world expires pinned state");
    legacyGuiState={};legacyGuiState.selected=-14;
    testConfig.zoom=true;
    auto coexistent=drawToLog();
    check(coexistent.find("Lamium")!=std::string::npos,
          "coexistence status remains visible without the verbose diagnostic");
    check(testConfig.zoom,"read-only compatibility diagnostic does not change Praxis settings");
    blockOnMenuOpen.store(nullptr);
    legacyGuiState={};testConfig=savedConfig;worldGeneration.store(0);
}
void testAngleSnapAndMiniHudUi(ImGuiContext* context) {
    // AngleSnap is quarantined in round 5; its detail page still exists and is
    // tested with the explicit experimental opt-in.
    testConfig.experimentalFeaturesEnabled=true;
    auto renderPage=[&](int page) {
        legacyGuiState={};legacyGuiState.selected=page;
        for(int repeat=0;repeat<3;++repeat)navigationFrame(context);
        ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
        auto text=std::string(context->LogBuffer.c_str());ImGui::LogFinish();
        ImGui::Render();++frames;
        check(context->ErrorCountCurrentFrame==0,"round-3 UI page has a valid ImGui lifecycle");
        return text;
    };
    int const angle=cardIndexFor(Feature::AngleSnap);
    check(angle>=0,"AngleSnap page exists");
    auto const angleText=renderPage(angle);
    check(angleText.find("スナップ（マウス移動を刻みに丸める）")!=std::string::npos,
          "AngleSnap page visibly separates step snapping from fixed angles");
    check(angleText.find("固定する左右角度(度)")!=std::string::npos
          &&angleText.find("固定する上下角度(度)")!=std::string::npos,
          "AngleSnap exposes explicit yaw/pitch angle controls");
    check(angleText.find("現在の左右角度を使用")!=std::string::npos
          &&angleText.find("現在の上下角度を使用")!=std::string::npos,
          "AngleSnap can capture the current view as a fixed angle");
    check(angleText.find("推奨設定")!=std::string::npos,
          "AngleSnap offers the step-snap preset for new users");
    check(angleText.find("ONにした時点の角度")!=std::string::npos,
          "legacy capture-at-enable behaviour is labelled instead of hidden");
    testConfig.shapeOverlay.enabled=true;
    if(testConfig.shapeOverlay.shapes.empty()) testConfig.shapeOverlay.shapes.push_back(ShapeDefinition{});
    testConfig.shapeOverlay.shapes[0].name="テスト球";
    testConfig.shapeOverlay.shapes[0].enabled=true;
    testConfig.shapeOverlay.selectedShape=0;
    auto const miniHudText=renderPage(static_cast<int>(cards.size()));
    check(miniHudText.find("形状を追加")!=std::string::npos
          &&miniHudText.find("プリセットを追加")!=std::string::npos,
          "MiniHUD main page has direct add and preset actions");
    check(miniHudText.find("描画の詳細")!=std::string::npos,
          "MiniHUD advanced rendering/budget options are collapsed");
    check(miniHudText.find("面数を自動調整")==std::string::npos,
          "advanced face-budget controls stay collapsed on the main page");
    testConfig.shapeOverlay=ShapeOverlayOptions{};
}
void testCameraStatusPages(ImGuiContext* context,bool capture) {
    char const* const nativeStatuses[]{"Freelook active","FreeCamera active; WASD/Space/Shift flies",
                                      "Restore pending: camera owner conflict"};
    char const* const japaneseStatuses[]{"フリールック使用中","フリーカメラ使用中（WASD・Space・Shiftで移動）",
                                        "復帰待ち: 別のカメラ操作と競合しています"};
    int const card=cardIndexFor(Feature::FreeCamera);
    check(card>=0,"camera status feature card exists");
    for(unsigned state=0;state<std::size(nativeStatuses);++state) {
        cameraStatusFixture=nativeStatuses[state];
        legacyGuiState={};legacyGuiState.selected=card;
        for(int repeat=0;repeat<3;++repeat) navigationFrame(context);
        checkCameraBounds(context);
        ImGui::NewFrame();ImGui::LogToBuffer();drawPraxisContent(context);
        auto statusText=std::string(context->LogBuffer.c_str());ImGui::LogFinish();ImGui::Render();++frames;
        check(statusText.find(japaneseStatuses[state])!=std::string::npos,
              "camera status text is localized on the feature page");
        if(capture) {
            auto file=std::string("praxis-ui-camera-status-")+std::to_string(state)+".ppm";
            saveRender(file.c_str(),ImGui::GetDrawData(),int(ImGui::GetIO().DisplaySize.x),int(ImGui::GetIO().DisplaySize.y));
        }
    }
    cameraStatusFixture="OFF";
}
void renderCase(ImVec2 viewport, int family, float hostScale, bool capture) {
    auto* context = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr; io.LogFilename = nullptr;
    io.DisplaySize = viewport; io.DeltaTime = 1.f/60.f;
    io.ConfigErrorRecoveryEnableAssert = false;
    ImFontConfig hostConfig{}; hostConfig.SizePixels = 36;
    auto* const hostFont = io.Fonts->AddFontDefault(&hostConfig);
    io.FontDefault = hostFont;
    testConfig = {}; testConfig.guiStyle.fontFamily = family;
    // The page sweep still renders every existing detail page, including the
    // quarantined experimental ones, with the explicit opt-in on. Normal-list
    // visibility is independent of this flag and is asserted by the dedicated
    // quarantine test below.
    testConfig.experimentalFeaturesEnabled = true;
    // Owned display fixture; no physical key injection or input capture.
    testConfig.inventorySortOptions.actionKey = 82;
    check(keyName(82)=="R", "sort action displays the actual Windows key name for 82");
    auto hostStyle = ImGuiStyle{};
    hostStyle.ScaleAllSizes(hostScale*1.18f);
    hostStyle.WindowPadding = {16*hostScale*1.18f,16*hostScale*1.18f};
    hostStyle.FramePadding = {12*hostScale*1.18f*.82f,12*hostScale*1.18f*.42f};
    ImGui::GetStyle() = hostStyle;
    io.FontGlobalScale = hostScale*.5f*1.18f;
    auto const fontScale = io.FontGlobalScale;
    initializeSharedLegacyUiFont(context);
    check(sharedLegacyUiFontReady(context), "embedded Praxis font appended");
    check(io.FontDefault == hostFont && io.Fonts->Fonts.Size == 2, "host default and font retained");
    check(io.Fonts->Sources.back().FontDataOwnedByAtlas, "appended font owns resource copy");
    for (int i=1; i<io.Fonts->Sources.Size; ++i) {
        auto const& fontData = io.Fonts->Sources[i];
        check(fontData.FontDataOwnedByAtlas && fontData.GlyphRanges
              && reinterpret_cast<std::uintptr_t>(fontData.GlyphRanges)
                  >= reinterpret_cast<std::uintptr_t>(fontData.FontData)+fontData.FontDataSize,
              "shared font ranges live with owned font data, not in companion DLL");
    }
    unsigned char* pixels{}; int atlasWidth{}, atlasHeight{};
    io.Fonts->GetTexDataAsRGBA32(&pixels, &atlasWidth, &atlasHeight);
    check(pixels && atlasWidth>0 && atlasHeight>0, "shared atlas builds");
    check(io.Fonts->Fonts.back()->FontSize == 18, "exact 18px Praxis font");
    int const sourcesBefore=io.Fonts->Sources.Size;
    if(viewport.x==2048 && hostScale==2)std::printf("Japanese shared atlas family=%d width=%d height=%d sources=%d\n",family,atlasWidth,atlasHeight,sourcesBefore);
    check(io.Fonts->Fonts.back()->FindGlyphNoFallback(0x65E5), "Japanese glyph preserved");
    // The Jade panel is sized with this exact font. "minecraft:observer" is
    // the live report whose final glyph used to disappear when the native font
    // was measured but the ImGui font was drawn.
    float jadeMeasured = 0.0f;
    check(measureLegacyUiText("minecraft:observer", 18.0f, jadeMeasured)
          && jadeMeasured > 0.0f, "Jade title is measured with the shared draw font");
    check(jadeMeasured == io.Fonts->Fonts.back()->CalcTextSizeA(
              18.0f, std::numeric_limits<float>::max(), 0.0f, "minecraft:observer").x,
          "Jade measurement is the exact CalcTextSizeA metric used by AddText");
    sharedFontRequired.store(true);
    std::vector<int> pages{-19,-14,-13,-12,-9,-8,-7,-4,-3,-1};
    for(int page=0;page<static_cast<int>(cards.size());++page)pages.push_back(page);
    // The two standalone cards have no persisted Feature slot but must render too.
    pages.push_back(static_cast<int>(cards.size()));
    pages.push_back(static_cast<int>(cards.size())+1);
    for (int page:pages) {
        legacyGuiState = {}; legacyGuiState.selected = page;
        for (int repeat=0; repeat<3; ++repeat) {
            if(page==-12&&repeat>0)
                for(auto* window:context->Windows)
                    if(std::string_view(window->Name).find("##praxis_content")!=std::string_view::npos)
                        ImGui::SetScrollY(window,repeat==1?window->ScrollMax.y:0.f);
            if(page>=0 && page<static_cast<int>(cards.size()) && cards[page].feature==Feature::InventorySort && repeat>0)
                for(auto* window:context->Windows)
                    if(std::string_view(window->Name).find("##praxis_content")!=std::string_view::npos)
                        for(auto label:{"手持ちの除外","収納の除外"})
                            window->StateStorage.SetInt(window->GetID(label),1);

            ImGui::NewFrame();
            auto* const previousFont = ImGui::GetFont();
            if (page == static_cast<int>(Feature::WeatherChanger) && repeat > 0) {
                for (auto* window : context->Windows)
                    if (std::string_view(window->Name).find("##praxis_content") != std::string_view::npos)
                        window->StateStorage.SetInt(window->GetID("実機確認用の診断"), 1);
            }
            if(page==-8) {
                testConfig.informationOptions.inspector={true,true,true,true,true};
                for(auto* window:context->Windows)
                    if(std::string_view(window->Name).find("##praxis_content")!=std::string_view::npos)
                        window->StateStorage.SetBool(window->GetID("見ている対象・端末の情報"),true);
            }
            drawPraxisContent(context);
            if(page==-4)for(auto const& probe:unifiedHotkeyUiProbes){
                check(!probe.visible||probe.withinClip,"visible hotkey action buttons stay inside their content column at every viewport/font/scale");
                check(probe.contextTop>=probe.nameBottom-.01f&&
                      (probe.conflictTop<0||probe.conflictTop>=probe.contextBottom-.01f),"hotkey name, context and conflict descriptions do not overlap");
                if(probe.group==0){
                    check((ownedFeatureSlotMask&featureRegistryBit(probe.id))!=0,"reserved slots never appear as assignment rows");
                    check(probe.category==(probe.id==20||probe.id==21||probe.id==26?2:1),"camera activation stays in action category without changing persisted group zero");
                }
            }
            if(page==static_cast<int>(Feature::ToolProtection)&&repeat==2) {
                auto const& probe=toolPercentLabelProbe;
                check(probe.window&&probe.widgetId==probe.window->GetID("耐久率の下限 (%)"),
                      "short percentage label retains the previous exact slider ImGui ID");
                if(viewport.x==640) {
                    check(probe.labelRight<=probe.clipRight+.01f,
                          "percentage threshold label fits inside compact content clip");
                    if(hostScale==1)std::printf("ToolProtection compact family=%d old_label=%.1f short_label=%.1f available=%.1f slider_id=%08X PASS\n",
                        family,probe.legacyWidth,probe.visibleWidth,probe.availableWidth,probe.widgetId);
                }
            }
            if (page == static_cast<int>(Feature::WeatherChanger) && repeat > 0) {
                bool diagnosticsOpen{};
                for (auto* window : context->Windows)
                    if (window->Active && std::string_view(window->Name).find("##praxis_content") != std::string_view::npos)
                        diagnosticsOpen = window->StateStorage.GetInt(window->GetID("実機確認用の診断")) == 1;
                check(diagnosticsOpen, "production diagnostic panel expanded for UI verification");
            }
            check(ImGui::GetCurrentContext()==context, "borrowed context restored");
            check(io.FontDefault==hostFont && io.FontGlobalScale==fontScale
                  && ImGui::GetFont()==previousFont, "host font and scale restored");
            auto const& restored = ImGui::GetStyle();
            check(restored.WindowPadding.x==hostStyle.WindowPadding.x
                  && restored.FramePadding.y==hostStyle.FramePadding.y
                  && restored.ItemSpacing.x==hostStyle.ItemSpacing.x, "host spacing restored");
            check(context->CurrentWindowStack.Size==1 && context->FontStack.empty()
                  && context->ColorStack.empty() && context->StyleVarStack.empty(), "Praxis scopes balanced");
            check(context->ErrorCountCurrentFrame==0, "no ImGui errors");
            if(page==-12){
                auto* content=activeWindow(context,"##praxis_content");
                check(content&&content->ScrollMax.y>=std::max(0.f,content->ContentSize.y-content->InnerRect.GetHeight())-1.f,
                      "pack proposal page preserves vertical scroll access");
                if(content->DC.CursorMaxPos.x>content->WorkRect.Max.x+1.f)
                    std::fprintf(stderr,"Pack page width: viewport=%.0fx%.0f font=%d workWidth=%.2f cursorX=%.2f workMax=%.2f\n",
                        viewport.x,viewport.y,family,content->WorkRect.GetWidth(),content->DC.CursorMaxPos.x,content->WorkRect.Max.x);
                check(content->DC.CursorMaxPos.x<=content->WorkRect.Max.x+1.f,
                      "pack proposal text and controls fit compact content width");
            }
            check(io.Fonts->Sources.Size==sourcesBefore && io.Fonts->TexWidth==atlasWidth && io.Fonts->TexHeight==atlasHeight,
                  "Japanese UI does not enlarge or reload the existing atlas");
            auto* sidebar = ImGui::FindWindowByName("Praxis Client###praxis_client/##praxis_sidebar_50A26670");
            if (!sidebar) {
                for (auto* candidate:context->Windows)
                    if (std::string_view(candidate->Name).find("##praxis_sidebar")!=std::string_view::npos)
                        sidebar=candidate;
            }
            check(sidebar && sidebar->FontWindowScale==1.f, "Praxis sidebar has original font scale");
            {
                { LegacyUiScope enlarged(22.f); check(std::abs(ImGui::GetFontSize()-22.f)<.01f, "adjusted UI font size"); }
                LegacyUiScope scope;
                check(ImGui::GetFontSize()==18.f, "logical font unaffected by host scale");
                check(ImGui::GetFontSize()+2*ImGui::GetStyle().FramePadding.y<=31.f,
                      "category and page button heights contain font and padding");
                for (char const* label : {"機能一覧", "HUD", "実験的機能", "コマンドキー",
                                          "リソパ", "ブロック比較", "地図", "キー割当", "設定", "情報"})
                    check(ImGui::CalcTextSize(label).x + 2*ImGui::GetStyle().FramePadding.x
                          <= sidebar->WorkRect.GetWidth(), "sidebar label fits button");
            }
            if (page==-1 && repeat==2) {
                unsigned cardsDrawn{};
                for (auto* window:context->Windows) {
                    if (!window->Active) continue;
                    auto const name=std::string_view(window->Name);
                    if (name.find("##module_card_")!=std::string_view::npos
                        && name.find("##module_title")==std::string_view::npos
                        && name.find("##description")==std::string_view::npos) {
                        ++cardsDrawn;
                        check(window->DC.CursorMaxPos.y<=window->InnerRect.Max.y,
                              "card controls remain inside their original bounds");
                    }
                    if (name.find("##module_title")!=std::string_view::npos
                        ||name.find("##description")!=std::string_view::npos)
                        check(window->DC.CursorMaxPos.y<=window->InnerRect.Max.y,
                              "card title and description are not clipped vertically");
                }
                unsigned expectedCards{};
                for (std::size_t i=0;i<kFeatureCardCount;++i)
                    if (!experimentalCard(i)) ++expectedCards;
                check(cardsDrawn==expectedCards,"all advertised non-experimental utility cards rendered");
                if (viewport.y<=480)
                    check(sidebar->ScrollMax.y>0,"compact viewport retains scroll access to categories and favorites");
            }
            ImGui::Render(); ++frames;
            if(page>=0&&page<static_cast<int>(cards.size())
                &&(cards[page].feature==Feature::Freelook||cards[page].feature==Feature::FreeCamera))
                checkCameraBounds(context);
            auto* data = ImGui::GetDrawData();
            check(data && data->Valid && data->TotalVtxCount>0, "real ImGui draw data emitted");
            if(capture&&page==-12&&repeat==2)saveRender("praxis-ui-resourcepacks.ppm",data,int(viewport.x),int(viewport.y));
            for (auto* list:data->CmdLists) {
                for (auto const& v:list->VtxBuffer)
                    check(std::isfinite(v.pos.x)&&std::isfinite(v.pos.y), "finite rendered geometry");
            }
            if (capture && page==-1 && repeat==2)
                saveRender("praxis-ui-modules.ppm",data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            if (capture && page==-8 && repeat==2)
                saveRender("praxis-ui-hud-bundle.ppm",data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            if (capture && page==0 && repeat==2)
                saveRender("praxis-ui-norender.ppm",data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            if (capture && page==7 && repeat==2)
                saveRender("praxis-ui-timechanger.ppm",data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            if (capture && page==static_cast<int>(Feature::WeatherChanger) && repeat==2)
                saveRender("praxis-ui-weather-diagnostics.ppm",data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            if(capture && page>=8 && repeat==2){
                auto const name=page<static_cast<int>(cards.size())
                    ? std::string(featureNames[static_cast<unsigned>(cards[page].feature)])
                    : (page==static_cast<int>(cards.size())?"MiniHUD":"FastBlockPlacement");
                auto file=std::string("praxis-ui-")+name+".ppm";
                saveRender(file.c_str(),data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            }
            if(capture&&repeat==2&&(page==-9||page==-4))
                saveRender(page==-9?"praxis-ui-layout.ppm":"praxis-ui-hotkeys.ppm",data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            if(capture&&repeat==2) {
                auto file=std::string("praxis-ui-ja-page-")+std::to_string(page)+".ppm";
                saveRender(file.c_str(),data,static_cast<int>(viewport.x),static_cast<int>(viewport.y));
            }
            if(family==0&&hostScale==1&&viewport.x==640&&repeat==2&&
               (page==-9||page==-4||page>=8)) {
                auto file=std::string("praxis-ui-compact-page-")+std::to_string(page)+".ppm";
                saveRender(file.c_str(),data,640,480);
            }
        }
    }
    if(family==0&&viewport.x==1280&&hostScale==1){
        packs::PackPlan plan;plan.validation=packs::ApplyResult::Valid;plan.currentKnown=true;plan.proposed.push_back({"a",packs::ProposalChange::Enable});
        ImGui::NewFrame();ImGui::Begin("Pack apply safety fixture");
        // 26.60: apply/reload controls are not advertised at all. Permanently
        // dead disabled buttons were removed as misleading; browsing and the
        // limitation banner remain.
        check(drawResourcePackApplyControls(plan)==ResourcePackAction::None,
              "26.60 draws no apply control even with a valid proposal and known fixture state");
        packs::TitlePackView title;title.available=true;title.current.known=true;
        check(drawResourcePackApplyControls(plan,title)==ResourcePackAction::None,
              "26.60 gate keeps title Apply unadvertised pending native verification");
        title.canReload=true;
        check(drawResourcePackApplyControls(plan,title)==ResourcePackAction::None,
              "26.60 gate keeps world Reload unadvertised pending native verification");
        title.busy=true;
        check(drawResourcePackApplyControls(plan,title)==ResourcePackAction::None,
              "busy native admission cannot be bypassed through any drawn control");
        packs::TitlePackControl control;title.until=100;title.busy=false;control.publish(title);
        auto catalog=std::make_shared<packs::Catalog>();catalog->complete=true;catalog->generation=1;
        catalog->packs.push_back({"a","a","uuid","1.0.0","","texture",true});
        packs::Selection selection;selection.generation=1;selection.order={"a"};
        check(control.requestResult(catalog,selection,10,true).accepted,"direct Reload request still reaches the copied request queue");
        auto request=control.take();check(request&&request->reload,"GUI Reload never collapses to Apply on dequeue");
        ImGui::End();ImGui::Render();++frames;
    }
    {
        packs::PackPlan plan;plan.validation=packs::ApplyResult::Valid;plan.proposed.push_back({"a",packs::ProposalChange::Enable});
        packs::TitlePackView world;world.inWorld=true;world.available=true;world.current.known=true;world.canReload=true;
        ImGui::NewFrame();ImGui::Begin("Native Settings world route fixture");
        check(drawResourcePackApplyControls(plan,world)==ResourcePackAction::None,"world controls wait for explicit input");
        ImGui::End();ImGui::Render();++frames;
        plan.proposed.clear();plan.validation=packs::ApplyResult::StaleCatalog;
        ImGui::NewFrame();ImGui::Begin("Native Settings world route fixture");
        check(drawResourcePackApplyControls(plan,world)==ResourcePackAction::None,"26.60 gate keeps world reload unadvertised pending native verification");
        ImGui::End();ImGui::Render();++frames;
    }
    if(family==0&&viewport.x==1280&&hostScale==1)testPraxisUniquePages(context);
    if(family==0&&viewport.x==1280&&hostScale==1)testDirectSidebarNavigation(context);
    if(family==0&&viewport.x==1280&&hostScale==1)testExperimentalQuarantineUi(context);
    testCameraNavigation(context,family==0&&viewport.x==640&&hostScale==2);
    if(family==0&&viewport.x==640&&hostScale==2)testHotkeyGapNavigation(context);
    if(family==0&&viewport.x==640&&hostScale==2)testInventoryActionNavigation(context);
    if(family==0&&viewport.x==1280&&hostScale==1)testAngleSnapAndMiniHudUi(context);
    testCameraStatusPages(context,capture);
    auto const mapBefore=mapCalls, infoBefore=infoCalls, previewBefore=previewCalls;
    ImGui::NewFrame(); drawChunkHudContent(context); ImGui::Render(); ++frames;
    check(mapCalls==mapBefore+1 && infoCalls==infoBefore+1 && previewCalls==previewBefore+1,
          "shared HUD reaches Map, Information and Shulker consumers");
    check(context->FontStack.empty() && io.FontGlobalScale==fontScale, "HUD font scope restored");
    // A later host atlas rebuild must continue to work with atlas-owned copies.
    io.Fonts->ClearTexData(); check(io.Fonts->Build(), "host atlas rebuild after companion registration");
    sharedFontRequired.store(false);
    ImGui::DestroyContext(context);
}
void testStandaloneFont(int family) {
    auto* context=ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=nullptr; io.LogFilename=nullptr;
    io.DisplaySize={2048,1152}; io.DeltaTime=1.f/60.f;
    testConfig={}; testConfig.guiStyle.fontFamily=family;
    testConfig.inventorySortOptions.actionKey=82;
    check(configureLegacyUiFont(static_cast<LegacyUiFontFamily>(family),18.f),"standalone embedded font loads");
    unsigned char* pixels{}; int width{},height{};
    io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    check(pixels&&io.FontDefault->FontSize==18,"standalone exact 18px atlas");
    checkJapaneseGlyphs(io.FontDefault);
    float standaloneMeasured = 0.0f;
    check(measureLegacyUiText("minecraft:observer", 18.0f, standaloneMeasured)
          && standaloneMeasured == io.FontDefault->CalcTextSizeA(
              18.0f, std::numeric_limits<float>::max(), 0.0f, "minecraft:observer").x,
          "standalone Jade measurement uses io.FontDefault exactly");
    std::printf("Japanese standalone atlas family=%d width=%d height=%d fonts=%d sources=%d\n",family,width,height,io.Fonts->Fonts.Size,io.Fonts->Sources.Size);
    check(!sharedLegacyUiFontReady(context),"standalone does not reuse retired shared font cache");
    auto* font=io.FontDefault;
    legacyGuiState={};
    for (int repeat=0; repeat<3; ++repeat) {
        ImGui::NewFrame(); drawPraxisContent(context);
        check(ImGui::GetFont()==font&&context->FontStack.empty(),"standalone font scope preserved");
        ImGui::Render(); ++frames;
        if (family==0&&repeat==2)
            saveRender("praxis-ui-standalone.ppm",ImGui::GetDrawData(),2048,1152);
    }
    ImGui::DestroyContext(context);
}
std::atomic_bool closeEntered{}, closeAllowed{}, closeFinished{}, unregisterObservedFinished{}, stopFinished{};
void holdClose() noexcept {
    closeEntered.store(true);
    while (!closeAllowed.load()) std::this_thread::yield();
    closeFinished.store(true);
}
bool completeUnregister(void*) noexcept {
    unregisterObservedFinished.store(closeFinished.load()); return true;
}
bool rejectUnregister(void*) noexcept { return false; }
bool fakeRegistered(void*) noexcept { return true; }
bool fakeCaptured() noexcept { return true; }
void testBridgeCloseDrain() {
    registered=true;
    unregisterFn=completeUnregister;
    closeFn.store(holdClose);
    registeredFn.store(fakeRegistered);
    inputCapturedFn.store(fakeCaptured);
    bool stopResult{};
    std::thread closer([] { closeLholoBridge(); });
    auto const deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while (!closeEntered.load()&&std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
    if (!closeEntered.load()) { closeAllowed.store(true); closer.join(); check(false,"close callback enters lease"); }
    std::thread stopper([&] { stopResult=stopLholoBridge(); stopFinished.store(true); });
    while (closeFn.load()!=nullptr&&std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
    bool const waiting=!stopFinished.load()&&closeFn.load()==nullptr&&bridgeReaders.load()!=0;
    closeAllowed.store(true); closer.join(); stopper.join();
    check(waiting,"provider shutdown drains in-flight close callback");
    check(stopResult&&unregisterObservedFinished.load()&&bridgeReaders.load()==0,
          "provider unregistration occurs after close reader retires");
    registered=true; unregisterFn=rejectUnregister;
    closeFn.store(holdClose); registeredFn.store(fakeRegistered); inputCapturedFn.store(fakeCaptured);
    check(!stopLholoBridge()&&closeFn.load()==holdClose&&registeredFn.load()==fakeRegistered
          &&inputCapturedFn.load()==fakeCaptured,"failed provider unregister retains callback leases");
    unregisterFn=completeUnregister; check(stopLholoBridge(),"retained provider unregister retries safely");
}
void testMapGraphicsAdapters() {
    auto* device=reinterpret_cast<ID3D11Device*>(std::uintptr_t{0x1234});
    auto* context=reinterpret_cast<ID3D11DeviceContext*>(std::uintptr_t{0x5678});
    prepareSharedMapGraphics(device,context);
    check(map::graphicsCalls==1&&map::suppliedDevice==device&&map::suppliedContext==context,
          "shared frame forwards borrowed graphics to Map consumer");
    resetSharedMapGraphics();
    check(map::graphicsResets==1&&!map::suppliedDevice&&!map::suppliedContext,
          "provider graphics reset clears Map resource consumer");
}
std::atomic_bool providerPresent{}, queryEntered{}, queryAllowed{}, queryFinished{}, queryUnregisteredAfterDrain{};
void* expectedOwner{};
bool queryProvider(void* owner) noexcept { return owner==expectedOwner&&providerPresent.load(); }
bool holdQuery(void* owner) noexcept {
    queryEntered.store(true);
    while (!queryAllowed.load()) std::this_thread::yield();
    queryFinished.store(true);
    return owner==expectedOwner;
}
bool unregisterAfterQuery(void*) noexcept {
    queryUnregisteredAfterDrain.store(queryFinished.load()); return true;
}
void testBridgeRegistrationQuery() {
    check(!lholoBridgeRegistered(),"unregistered provider query is false");
    unsigned ownerToken{};
    expectedOwner=&ownerToken;
    bridgeOwner.store(reinterpret_cast<HMODULE>(expectedOwner));
    registeredFn.store(queryProvider);
    providerPresent.store(true);
    check(lholoBridgeRegistered(),"current owner registration is queried");
    providerPresent.store(false);
    check(!lholoBridgeRegistered(),"provider callback registration disappearance is detected");
    registeredFn.store(holdQuery); registered=true; unregisterFn=unregisterAfterQuery;
    bool queryResult{}, stopResult{};
    stopFinished.store(false);
    std::thread reader([&] { queryResult=lholoBridgeRegistered(); });
    auto const deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
    while (!queryEntered.load()&&std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
    if (!queryEntered.load()) { queryAllowed.store(true); reader.join(); check(false,"registration query enters lease"); }
    std::thread stopper([&] { stopResult=stopLholoBridge(); stopFinished.store(true); });
    while (registeredFn.load()!=nullptr&&std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
    bool const waiting=!stopFinished.load()&&registeredFn.load()==nullptr&&bridgeReaders.load()!=0;
    bool const retired=registeredFn.load()==nullptr&&!lholoBridgeRegistered();
    queryAllowed.store(true); reader.join(); stopper.join();
    check(waiting&&retired,"shutdown stops new registration queries and drains the in-flight query");
    check(queryResult&&stopResult&&queryUnregisteredAfterDrain.load()&&bridgeReaders.load()==0,
          "provider unregister happens after registration query finishes");
    check(!lholoBridgeRegistered()&&!bridgeOwner.load(),"retired provider query has no stale owner or callback");
}
#include "GuiUsabilityCases.inc"
#include "HudOrganizationCases.inc"
void testStandaloneToggleBindings() {
    auto* context=ImGui::CreateContext();auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;io.LogFilename=nullptr;io.DisplaySize={1280,720};io.DeltaTime=1.f/60;
    check(configureLegacyUiFont(LegacyUiFontFamily::CorporateLogo,18.f),"standalone toggle test uses the product Japanese font");
    unsigned char* pixels{};int width{},height{};io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    unifiedHotkeyTestKeys={};unifiedHotkeyTestOwner=true;unifiedHotkeyTestApi={};
    RuntimeConfig c;bool changed{};std::uint32_t edits{};
    auto draw=[&]{
        bool rowChanged=false;std::uint32_t rowEdits={};ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({1280,720});
        ImGui::Begin("standalone toggles");ImGui::LogToBuffer();
        drawUnifiedHotkeys(c,rowChanged,rowEdits);
        std::string text=context->LogBuffer.c_str();ImGui::LogFinish();
        check(!rowChanged&&!rowEdits,"unified hotkey display never rewrites saved bindings");
        ImGui::End();ImGui::Render();return text;
    };
    auto text=draw();
    check(text.find("ミニHUD形状 表示/非表示")!=std::string::npos,
          "MiniHUD toggle key is listed in the shared key registry");
    check(text.find("高速ブロック設置 ON/OFF")!=std::string::npos,
          "FastBlockPlacement toggle key is listed in the shared key registry");
    for(auto pair:{std::pair{standaloneToggleGroupMiniHud,0},std::pair{standaloneToggleGroupFastBlock,0}}){
        auto found=std::find_if(unifiedHotkeyUiProbes.begin(),unifiedHotkeyUiProbes.end(),
            [&](auto const& p){return p.group==pair.first&&p.id==pair.second;});
        check(found!=unifiedHotkeyUiProbes.end(),
              "standalone toggle rows submit the shared assign/clear/reset controls");
    }
    // Assignment/clear/reset ride the same production setBinding path.
    check(unifiedHotkeyTestApplyBinding(c,standaloneToggleGroupMiniHud,0,'J',0,0,edits)
          &&c.shapeOverlayToggleKey=='J'&&c.shapeOverlayToggleModifiers==0,
          "MiniHUD toggle key assignment persists through the shared registry");
    check(unifiedHotkeyTestApplyBinding(c,standaloneToggleGroupFastBlock,0,'B',2,0,edits)
          &&c.fastBlockPlacementToggleKey=='B'&&c.fastBlockPlacementToggleModifiers==2,
          "FastBlockPlacement toggle key assignment persists through the shared registry");
    check(validRuntimeConfig(c),"standalone toggle keys keep the profile valid");
    check(unifiedHotkeyTestApplyBinding(c,standaloneToggleGroupMiniHud,0,0,0,1,edits)
          &&c.shapeOverlayToggleKey==0&&c.shapeOverlayToggleModifiers==8,
          "clear returns the MiniHUD toggle to unbound with Any modifiers");
    // Conflicts against feature-slot bindings are detected by the same registry.
    check(unifiedHotkeyTestApplyBinding(c,standaloneToggleGroupMiniHud,0,'G',0,0,edits),
          "MiniHUD toggle accepts G for the conflict fixture");
    check(unifiedHotkeyTestApplyBinding(c,0,static_cast<unsigned>(Feature::Fullbright),'G',0,0,edits),
          "Fullbright accepts G for the conflict fixture");
    text=draw();
    check(text.find("重複相手")!=std::string::npos,
          "standalone toggle conflicts are reported by the shared registry");
    // Negative contract: the standalone card no longer edits its toggle key.
    {ImGui::NewFrame();ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({1280,720});
     ImGui::Begin("standalone detail");ImGui::LogToBuffer();
     bool const beforeChanged=changed;std::uint32_t const beforeEdits=edits;
     drawStandaloneKeyBinding(c,standaloneToggleGroupFastBlock,"高速ブロック設置 ON/OFF",changed,edits);
     std::string detail=context->LogBuffer.c_str();ImGui::LogFinish();ImGui::End();ImGui::Render();
     check(detail.find("切り替えキー")!=std::string::npos,
           "standalone detail page still reports its stored toggle key");
     check(detail.find("[割当]")==std::string::npos&&detail.find("[解除]")==std::string::npos
           &&detail.find("[初期化]")==std::string::npos,
           "standalone detail page exposes no assign/clear/reset key control");
     check(changed==beforeChanged&&edits==beforeEdits,
           "standalone detail page never writes or re-marks a binding");}
    // Engine-reserved keys stay invalid for standalone toggles.
    c.fastBlockPlacementToggleKey=0x79;
    check(!validRuntimeConfig(c),"engine-reserved F10 cannot become a standalone toggle key");
    c.fastBlockPlacementToggleKey=0;
    check(validRuntimeConfig(c),"unbound standalone toggles keep the profile valid");
    // Real LHolo 26.60 contract (read-only counterpart inspection: LHolo
    // src/input/HotkeyTypes.h kHotkeyCount==18, src/ui/HudControlApi.cpp
    // writeHotkey rejecting F10/F11): the appended toggle slots 16/17 must be
    // readable, writable and listed through the same shared registry.
    for(unsigned id=0;id<18;++id){auto& row=usabilityForeignKeys[id];row={};row.size=sizeof(row);row.id=id;row.contexts=id==0||(id>=12&&id<=15)?3:1;std::snprintf(row.label,sizeof(row.label),"LHolo input %u",id);}
    unifiedHotkeyTestApi={sizeof(HudControlApiV1),1,usabilityForeignCount,usabilityForeignRead,usabilityForeignWrite,usabilityForeignReadLayout,usabilityForeignWriteLayout};
    check(unifiedHotkeyTestApplyBinding(c,3,16,'E',0,0,edits)&&usabilityForeignKeys[16].key=='E',
          "counterpart toggle slot 16 accepts a write through the shared registry");
    check(unifiedHotkeyTestApplyBinding(c,3,17,'R',1,0,edits)&&usabilityForeignKeys[17].key=='R'
          &&usabilityForeignKeys[17].modifiers==1,
          "counterpart toggle slot 17 accepts a chord write through the shared registry");
    check(!unifiedHotkeyTestApplyBinding(c,3,16,0x79,0,0,edits)&&usabilityForeignKeys[16].key=='E',
          "the mirrored counterpart contract rejects the engine-reserved F10");
    check(unifiedHotkeyTestApplyBinding(c,3,16,0,0,1,edits)&&usabilityForeignKeys[16].key==0,
          "counterpart toggle slot 16 clears through the shared registry");
    text=draw();
    check(text.find("LHolo input 16")!=std::string::npos&&text.find("LHolo input 17")!=std::string::npos,
          "the appended counterpart toggle slots are listed in the shared registry");
    unifiedHotkeyTestApi={};
    usabilityForeignWrites=0;usabilityForeignLastId=0;usabilityForeignLastModifiers=0;
    // CommandKeys macros join the same shared registry: an armed macro's chord
    // is listed and editable there, so it conflicts with feature/action/LHolo
    // rows in both directions.
    c.commandKeys.names[0]="テスト";c.commandKeys.commands[0]="/time set day";
    c.commandKeys.keys[0]='G';c.commandKeys.modifiers[0]=0;
    check(validRuntimeConfig(c),"an armed CommandKeys macro keeps the profile valid");
    text=draw();
    check(text.find("CommandKeys：テスト")!=std::string::npos,
          "an armed CommandKeys macro is listed in the shared key registry");
    check(unifiedHotkeyTestApplyBinding(c,commandKeysMacroGroup,0,'H',2,0,edits)
          &&c.commandKeys.keys[0]=='H'&&c.commandKeys.modifiers[0]==2,
          "macro chord assignment persists through the shared registry");
    check(unifiedHotkeyTestApplyBinding(c,commandKeysMacroGroup,0,0,0,1,edits)
          &&c.commandKeys.keys[0]==0&&c.commandKeys.modifiers[0]==0,
          "macro chord clear unbinds the macro");
    c.commandKeys={};
    unifiedHotkeyTestKeys={};unifiedHotkeyTestOwner=true;cancelUnifiedHotkeyCapture();
    ImGui::DestroyContext(context);
}

void testCameraSingleKeyHotkeyUi() {
    auto* context=ImGui::CreateContext();auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;io.LogFilename=nullptr;io.DisplaySize={1280,720};io.DeltaTime=1.f/60;
    check(configureLegacyUiFont(LegacyUiFontFamily::CorporateLogo,18.f),"camera hotkey test uses the product Japanese font");
    unsigned char* pixels{};int width{},height{};io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    unifiedHotkeyTestKeys={};unifiedHotkeyTestOwner=true;
    for(unsigned id=0;id<18;++id){auto& row=usabilityForeignKeys[id];row={};row.size=sizeof(row);row.id=id;row.contexts=id==0||(id>=12&&id<=15)?3:1;std::snprintf(row.label,sizeof(row.label),"LHolo input %u",id);}
    usabilityForeignKeys[12].key='G';usabilityForeignKeys[12].modifiers=2; // native LHolo Alt -> canonical4
    unifiedHotkeyTestApi={sizeof(HudControlApiV1),1,usabilityForeignCount,usabilityForeignRead,usabilityForeignWrite,usabilityForeignReadLayout,usabilityForeignWriteLayout};
    auto draw=[&] {
        bool changed=false;std::uint32_t edits{};ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({1280,720});ImGui::Begin("Camera input comparison");
        ImGui::LogToBuffer();drawUnifiedHotkeys(testConfig,changed,edits);
        std::string text=context->LogBuffer.c_str();ImGui::LogFinish();ImGui::End();ImGui::Render();
        check(!changed&&!edits,"hotkey display and conflict projection never rewrite saved bindings");return text;
    };
    for(unsigned modifiers:{0u,1u,8u}) {
        testConfig={};testConfig.keybinds[20]='G';testConfig.keybindModifiers[20]=modifiers;
        testConfig.keybinds[21]='F';testConfig.keybindModifiers[21]=modifiers;
        testConfig.keybinds[0]='G';testConfig.keybindModifiers[0]=4;testConfig.zoomKey='F';testConfig.zoomModifiers=4;
        // Keep this camera-only conflict fixture independent from the three
        // FlexiblePlacement rows exposed in the shared keybinding UI.
        testConfig.flexiblePlacementOptions.rotationKey=VK_F2;
        testConfig.flexiblePlacementOptions.offsetKey=VK_F3;
        testConfig.flexiblePlacementOptions.adjacentKey=VK_F4;
        testConfig.flexiblePlacementOptions.rotationModifiers=8;
        testConfig.flexiblePlacementOptions.offsetModifiers=8;
        testConfig.flexiblePlacementOptions.adjacentModifiers=8;
        std::string text;for(int i=0;i<3;++i)text=draw();
        for(auto pair:{std::pair{0,20},std::pair{0,21},std::pair{0,0},std::pair{3,12},std::pair{1,0}}) {
            auto found=std::find_if(unifiedHotkeyUiProbes.begin(),unifiedHotkeyUiProbes.end(),[&](auto const& p){return p.group==pair.first&&p.id==pair.second;});
            check(found!=unifiedHotkeyUiProbes.end(),"camera/normal/Zoom/LHolo bindings remain represented in the actual UI");
            check((found->conflictTop>=0)==(modifiers!=1||pair==std::pair{0,0}||pair==std::pair{3,12}),"UI conflict projection matches camera0/Any8 and preserves exact camera chords");
        }
        check(testConfig.keybindModifiers[20]==modifiers&&testConfig.keybindModifiers[21]==modifiers,"camera UI leaves persisted0/1/8 unchanged");
        if(modifiers==0)check(text.find("単キー（修飾キー不問）")!=std::string::npos,"camera0 UI explains its single-key modifier requirement");
    }
    unifiedHotkeyTestApi={};unifiedHotkeyTestKeys={};cancelUnifiedHotkeyCapture();ImGui::DestroyContext(context);
}

void testTabTpsLayoutPreview() {
    auto* context=ImGui::CreateContext();auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;io.LogFilename=nullptr;io.DisplaySize={800,600};io.DeltaTime=1.f/60;
    check(configureLegacyUiFont(LegacyUiFontFamily::CorporateLogo,18.f),"TabTPS layout preview font");
    unsigned char* pixels{};int width{},height{};io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    unifiedHotkeyTestApi={};unifiedHotkeyTestKeys={};unifiedHotkeyTestOwner=true;testConfig={};
    tabtps::PanelSnapshot snapshot{};
    worldGeneration.store(44);snapshot.generation=44;
    snapshot.valid=true;snapshot.viewport={10.f,20.f,800.f,600.f};snapshot.rect={110.f,120.f,123.f,45.f};
    snapshot.fontSize=18.f;snapshot.referenceScale=1.f;snapshot.referencePixelSize=18.f;
    snapshot.lineWidths={123.f,0.f};snapshot.lineCount=1;snapshot.requestedY=100.f;snapshot.anchorX=.5f;
    auto draw=[&]{
        ImGui::NewFrame();ImGui::SetNextWindowPos({0,0});ImGui::SetNextWindowSize({800,600});
        ImGui::Begin("TabTPS layout preview fixture");bool changed=false;
        drawHudLayoutEditor(testConfig,changed,8,{});ImGui::End();ImGui::Render();++frames;
    };
    tabtps::publishPanelSnapshot(0,snapshot);draw();
    check(hudLayoutTestSelectedTarget==8&&hudLayoutTestSnapshotRects[8],
          "HUD editor consumes the real TabTPS draw snapshot");
    auto const actual=hudLayoutTestPanelRects[8];
    check(std::abs(actual.x-100.f)<.02f&&std::abs(actual.y-100.f)<.02f
          &&std::abs(actual.width-123.f)<.02f&&std::abs(actual.height-45.f)<.02f,
          "HUD editor preserves actual rectangle and removes viewport origin once");
    check(!hudLayoutTestSnapshotRects[9]&&!hudLayoutTestSnapshotRects[10],
          "undrawn Action and Boss panels retain explicit fallback status");
    worldGeneration.store(45);draw();
    check(!hudLayoutTestSnapshotRects[8],"previous world snapshot ignored");
    snapshot.generation=45;tabtps::publishPanelSnapshot(0,snapshot);
    chunkHudNeeded();draw();
    check(!hudLayoutTestSnapshotRects[8]&&std::abs(hudLayoutTestPanelRects[8].width-250.f)<.02f,
          "missing snapshot uses the labelled 250px fallback, not a stale rectangle");
    worldGeneration.store(0);ImGui::DestroyContext(context);
}
}
int main() {
    try {
        check(cameraStatusJa("OFF")!=cameraStatusJa("OFF; camera restored"),
              "camera display retains the distinction between inactive and successfully restored");
        check(cameraStatusJa("Future camera diagnostic: detail=123")=="Future camera diagnostic: detail=123",
              "unknown native camera diagnostics remain intact at presentation");
        check(std::string_view(featureDisplayName("FutureCameraModule"))=="FutureCameraModule",
              "new aliases do not change unknown stable module names");
        check(cards[7].feature==Feature::TimeChanger&&cards[8].feature==Feature::WeatherChanger&&cards[9].feature==Feature::Hitbox,
              "TimeChanger/Weather favorite cards retained; Hitbox appends at nine");
        check(cards.size()==28&&cards[15].feature==Feature::AutoTool&&cards[16].feature==Feature::EffectTimer
              &&cards[17].feature==Feature::AngleSnap&&cards[18].feature==Feature::ToggleSneakSprint
              &&cards[19].feature==Feature::DebugScreen&&cards[20].feature==Feature::Freelook
              &&cards[21].feature==Feature::FreeCamera&&cards[22].feature==Feature::AntiEffect
              &&cards[23].feature==Feature::OffhandSwap&&cards[24].feature==Feature::FastRightClick
              &&cards[25].feature==Feature::FastLeftClick&&cards[26].feature==Feature::AccurateBlockPlacement
              &&cards[27].feature==Feature::FlexibleBlockPlacement,
              "five Tsukuyomi utilities append before camera/placement cards");
        for(auto name:{"NoRender","TimeChanger","WeatherChanger"})
            check(std::string_view(featureDisplayName(name))==name,"requested English feature names retained");
        for(unsigned i=0;i<kRenderPassCount;++i)
            check(std::string_view(renderPassDisplayNames[i])==kRenderPassLabels[i],"NoRender choices use the canonical English names");
        check(enabledField(testConfig,Feature::InventoryHUD)==nullptr,"retired InventoryHUD has no UI toggle");
        for(auto const& card:cards)check((ownedFeatureSlotMask&featureRegistryBit(static_cast<unsigned>(card.feature)))!=0,
              "reserved slots never form a module card");
        testStandaloneToggleBindings();
        testTabTpsLayoutPreview();
        testCameraSingleKeyHotkeyUi();
for (int family=0; family<3; ++family) testStandaloneFont(family);
        auto const packUiFixture=preparePackUiFixture();
        for (int family=0; family<3; ++family)
            for (auto viewport : {ImVec2{480,800},ImVec2{640,480},ImVec2{1280,720},
                                  ImVec2{2048,1152},ImVec2{3840,2160}})
                for (float scale : {1.f,2.f,5.f})
                    renderCase(viewport,family,scale,family==0&&viewport.x==2048&&scale==2);
        testBridgeCloseDrain();
        testMapGraphicsAdapters();
        testBridgeRegistrationQuery();
        testGuiOpeningAndHotkeys();
        testModuleListControls();
        testHudOrganization();
        check(packs::stopBrowser(),"offline UI fixture worker retires");
        check(packUiFixture.is_absolute()&&packUiFixture.filename().string().starts_with("PraxisPackUi-")
              &&std::filesystem::equivalent(packUiFixture.parent_path(),std::filesystem::temp_directory_path()),
              "owned fixture cleanup stays inside test TEMP");
        std::filesystem::remove_all(packUiFixture);
        std::ifstream shared("praxis-ui-modules.ppm",std::ios::binary), standalone("praxis-ui-standalone.ppm",std::ios::binary);
        std::string const sharedPixels{std::istreambuf_iterator<char>{shared},{}};
        std::string const standalonePixels{std::istreambuf_iterator<char>{standalone},{}};
        // WARP raster audit: 17 differing pixels in 2048x1152; 14 <=2,
        // three on an antialiased edge <=16. Keep exact header/size, the
        // 64-pixel total budget and separate three-pixel edge budget. No
        // general relaxed threshold, image translation, crop or masking.
        auto nearIdenticalPixels=[](std::string const& a,std::string const& b) {
            if(a.empty()||a.size()!=b.size())return false;
            auto header=a.find("\n255\n");
            if(header==std::string::npos)return false;
            header+=5;
            if(a.compare(0,header,b,0,header)!=0||(a.size()-header)%3!=0)return false;
            unsigned minorPixels=0,edgePixels=0;
            for(std::size_t i=header;i+2<a.size();i+=3) {
                bool different=false,edge=false;
                for(unsigned channel=0;channel<3;++channel) {
                    int const delta=int(static_cast<unsigned char>(a[i+channel]))
                        -int(static_cast<unsigned char>(b[i+channel]));
                    if(delta<-16||delta>16)return false;
                    edge|=delta<-2||delta>2;
                    different|=(delta!=0);
                }
                if(edge&&++edgePixels>3)return false;
                if(different&&++minorPixels>64)return false;
            }
            std::printf("Raster parity: different=%u, stronger edge=%u (of 2359296 pixels)\n",minorPixels,edgePixels);
            return true;
        };
        check(nearIdenticalPixels(sharedPixels,standalonePixels),
              "shared and standalone Corporate Logo UI layouts match within 64 antialias-edge pixels at 2048x1152");
        check(mapCalls>0,"Map settings page connected");
        check(cameraStatusCalls>0,"camera page reaches the native status API double");
        std::printf("Praxis real ImGui checks=%u frames=%u font families=3 viewports=5 host scales=3\n",checks,frames);
        std::puts("Camera/inventory controls and 19-module bindings: synthetic ImGui navigation; Minecraft NOT_RUN");
        return 0;
    } catch (std::exception const& e) {
        std::fprintf(stderr,"Praxis UI failed after %u frames: %s (type=%s)\n",frames,e.what(),typeid(e).name()); return 1;
    }
}
