// Production ImGui with isolated settings and borrowed-ABI doubles only.
// These inputs never reach the operating system or Minecraft.
void testHudOrganization() {
    auto* context=ImGui::CreateContext();auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;io.LogFilename=nullptr;io.DisplaySize={640,480};io.DeltaTime=1.f/60;
    io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
    testConfig={};testConfig.inventoryHud=true;testConfig.keybinds.resize(32);testConfig.keybindModifiers.resize(32,8);
    testConfig.keybinds[23]='I';testConfig.keybindModifiers[23]=4;testConfig.keybinds[31]='Z';
    testConfig.informationOptions.hudLayouts.tabTps[2]={true,44,55,1.5f,8};
    auto retiredLayout=HudTransform{true,77,23,2,8};testConfig.informationOptions.hudLayouts.inventory=retiredLayout;
    check(configureLegacyUiFont(LegacyUiFontFamily::CorporateLogo,18.f),"HUD test uses the product Japanese18px font");
    unsigned char* pixels{};int width{},height{};io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    legacyGuiState={};legacyGuiState.selected=-8;
    for(int i=0;i<3;++i)navigationFrame(context);
    auto* content=activeWindow(context,"##praxis_content");check(content,"HUD page uses the production content window");
    check(hudSettingsTestSections.size()==9,"all retained HUD cards, the Jade card, TabTPS and the foreign editor route are shown");
    check(content->DC.CursorMaxPos.x<=content->WorkRect.Max.x+1,"HUD cards fit the compact Japanese UI");
    auto* cardList=[&]{for(auto* window:context->Windows)if(std::string_view(window->Name).find("##hud_card_list")!=std::string_view::npos)return window;return static_cast<ImGuiWindow*>(nullptr);}();
    auto* cardDetail=[&]{for(auto* window:context->Windows)if(std::string_view(window->Name).find("##hud_detail")!=std::string_view::npos)return window;return static_cast<ImGuiWindow*>(nullptr);}();
    check(cardList&&cardDetail,"HUD settings expose the selection list and its detail pane");
    check(content->ScrollMax.y>0||(cardList->ScrollMax.y>0)||(cardDetail->ScrollMax.y>0),
          "every HUD setting stays reachable through native scrolling");
    check(hudSettingsTestCards.size()==9,"one selectable card exists per retained HUD group plus Jade");
    saveRender("praxis-ui-hud-640.ppm",ImGui::GetDrawData(),640,480);
    // Select the offhand card through the actual selectable, then verify the detail pane follows.
    ImGui::FocusWindow(cardList);ImGui::ActivateItemByID(hudSettingsTestCards[2].selectId);navigationFrame(context);
    check(hudSettingsTestDetailCard==2,"selecting a HUD card opens that card's detail settings");
    saveRender("praxis-ui-hud-640-selected.ppm",ImGui::GetDrawData(),640,480);
    // Toggle each existing config field through the actual ON/OFF buttons in the list.
    auto toggleCard=[&](int index)->bool {
        ImGuiID id{};
        for(auto const& probe:hudSettingsTestCards)if(probe.card==index)id=probe.toggleId;
        if(!id)return false;
        ImGui::FocusWindow(cardList);ImGui::ActivateItemByID(id);navigationFrame(context);
        return true;
    };
    bool const toggled=toggleCard(0)&&toggleCard(1)&&toggleCard(2)&&toggleCard(3)&&toggleCard(4)&&toggleCard(5);
    check(toggled,"every HUD card exposes its actual ON/OFF button");
    check(testConfig.informationOptions.infoHud&&testConfig.informationOptions.durabilityHud
        &&testConfig.informationOptions.playerHud.offhandHud&&testConfig.informationOptions.playerHud.foodHud
        &&testConfig.effectTimer,
        "HUD card toggles update the existing config fields");
    check(toggleCard(8)&&testConfig.informationOptions.blockInfoHud,
        "the Jade-equivalent crosshair block info card is a direct HUD entry with its own toggle");
    check(!testConfig.chunkBorder.showHud,"chunk HUD card toggle updates its existing initially-ON field");
    auto key=[&](ImGuiKey k){io.AddKeyEvent(k,true);navigationFrame(context);io.AddKeyEvent(k,false);navigationFrame(context);navigationFrame(context);};
    // Keyboard navigation must still reach the search field and card list.
    ImGui::FocusWindow(content);ImGui::SetFocusID(content->GetID("##hud_search"),content);
    for(int step=0;step<6;++step)key(ImGuiKey_Tab);
    check(context->NavId!=0,"HUD search and cards remain keyboard navigable");
    // Focus and type into the actual InputText widget, then inspect its rendered groups.
    ImGui::FocusWindow(content);ImGui::ActivateItemByID(content->GetID("##hud_search"));navigationFrame(context);
    io.AddInputCharactersUTF8("オフハンド");navigationFrame(context);navigationFrame(context);
    if(hudSettingsTestSections.size()!=1||hudSettingsTestSections.empty()||hudSettingsTestSections.front()!="オフハンドHUD"){std::fprintf(stderr,"HUDSEARCH sections=%zu first=%s activeId=%08X navId=%08X\n",hudSettingsTestSections.size(),hudSettingsTestSections.empty()?"<none>":hudSettingsTestSections.front().c_str(),context->ActiveId,context->NavId);}
    check(hudSettingsTestSections.size()==1&&hudSettingsTestSections.front()=="オフハンドHUD","Japanese text input filters the actual HUD page");
    saveRender("praxis-ui-hud-search-640.ppm",ImGui::GetDrawData(),640,480);
    io.AddKeyEvent(ImGuiMod_Ctrl,true);io.AddKeyEvent(ImGuiKey_LeftCtrl,true);key(ImGuiKey_A);
    io.AddKeyEvent(ImGuiMod_Ctrl,false);io.AddKeyEvent(ImGuiKey_LeftCtrl,false);key(ImGuiKey_Backspace);
    io.AddInputCharactersUTF8("Materials");navigationFrame(context);navigationFrame(context);
    check(hudSettingsTestSections.size()==1&&hudSettingsTestSections.front()=="設計図・材料HUD / HUD配置","English Materials alias finds the foreign HUD route");
    key(ImGuiKey_Escape);ImGui::FocusWindow(content);ImGui::SetFocusID(content->GetID("HUD配置を開く"),content);key(ImGuiKey_Enter);
    check(legacyGuiState.selected==-9,"actual HUD page button opens the product layout editor");
    navigationFrame(context);check(hudLayoutTestTargetCount==9,"layout editor includes three TabTPS targets without LHolo");
    saveRender("praxis-ui-hud-layout-640.ppm",ImGui::GetDrawData(),640,480);
    content=activeWindow(context,"##praxis_content");ImGui::FocusWindow(content);ImGui::SetFocusID(content->GetID("全体を初期化"),content);key(ImGuiKey_Enter);
    ImGui::SetFocusID(content->GetID("保存"),content);key(ImGuiKey_Enter);
    check(!testConfig.informationOptions.hudLayouts.tabTps[2].custom,"layout reset and save resets TabTPS");
    check(testConfig.informationOptions.hudLayouts.inventory==retiredLayout,"layout reset/save preserves the retired stored transform");
    unifiedHotkeyTestApi={sizeof(HudControlApiV1),1,usabilityForeignCount,usabilityForeignRead,usabilityForeignWrite,usabilityForeignReadLayout,usabilityForeignWriteLayout};
    ImGui::SetFocusID(content->GetID("読込み"),content);key(ImGuiKey_Enter);
    navigationFrame(context);check(hudLayoutTestTargetCount==11,"connected Schematic and Materials layout targets remain available");
    // The actual selected HUD detail must route into the specific layout panel,
    // not the last panel edited. Search state survives this round trip.
    legacyGuiState.selected=-8;for(int i=0;i<3;++i)navigationFrame(context);
    cardDetail=activeWindow(context,"##hud_detail");check(cardDetail,"filtered HUD detail exists");
    ImGui::FocusWindow(cardDetail);context->NavNextActivateId=cardDetail->GetID("材料HUDの配置");
    context->NavNextActivateFlags=ImGuiActivateFlags_None;navigationFrame(context);navigationFrame(context);
    check(legacyGuiState.selected==-9&&hudLayoutTestSelectedTarget==7,"Materials detail opens the exact foreign layout panel");
    legacyGuiState.selected=-8;for(int i=0;i<3;++i)navigationFrame(context);
    check(hudSettingsTestDetailCard==7,"return from layout preserves the selected HUD");
    cardDetail=activeWindow(context,"##hud_detail");ImGui::FocusWindow(cardDetail);
    context->NavNextActivateId=cardDetail->GetID("設計図HUDの配置");context->NavNextActivateFlags=ImGuiActivateFlags_None;
    navigationFrame(context);navigationFrame(context);
    check(legacyGuiState.selected==-9&&hudLayoutTestSelectedTarget==6,"Schematic detail opens the exact foreign layout panel");
    auto activateHud=[&](char const* label) {
        content=activeWindow(context,"##praxis_content");ImGui::FocusWindow(content);
        ImGui::SetFocusID(content->GetID(label),content);key(ImGuiKey_Enter);
    };
    // Inject only the second foreign panel failure. The local save succeeds,
    // panel 0 is committed, panel 1 stays dirty, and retry writes only panel 1.
    usabilityForeignLayoutWriteCalls=0;usabilityForeignLayoutFailWriteCall=2;
    testUpdateResult=true;testFlushResult=true;
    activateHud("全体を初期化");activateHud("保存");
    check(usabilityForeignLayoutWriteCalls==2&&hudLayoutTestDirty,
        "second LHolo panel failure retains the dirty draft");
    check(hudLayoutTestSaveStatus.find("材料")!=std::string::npos
        &&hudLayoutTestSaveStatus.find("保持")!=std::string::npos,
        "panel failure names Materials and preserved draft");
    usabilityForeignLayoutFailWriteCall=0;activateHud("保存");
    check(usabilityForeignLayoutWriteCalls==3&&!hudLayoutTestDirty,
        "retry writes only the failed LHolo panel");
    // A disk-only failure must not write either foreign panel. Memory may have
    // changed, but the local and foreign drafts remain retryable.
    usabilityForeignLayoutWriteCalls=0;testFlushResult=false;
    activateHud("全体を初期化");activateHud("保存");
    check(usabilityForeignLayoutWriteCalls==0&&hudLayoutTestDirty
        &&hudLayoutTestSaveStatus.find("ディスク保存に失敗")!=std::string::npos,
        "disk failure is distinct from memory apply and blocks foreign writes");
    testFlushResult=true;activateHud("保存");
    check(usabilityForeignLayoutWriteCalls==2&&!hudLayoutTestDirty,
        "disk failure retry saves local and both dirty foreign panels");
    usabilityForeignLayoutWriteCalls=0;
    activateHud("全体を初期化");++testProfile;activateHud("保存");
    check(hudLayoutTestDirty&&!usabilityForeignLayoutWriteCalls&&hudLayoutTestSaveStatus.find("プロファイル")!=std::string::npos,
        "different profile rejects stale draft even at the same revision");
    activateHud("読込み");activateHud("全体を初期化");++testRevision;activateHud("保存");
    check(hudLayoutTestDirty&&!usabilityForeignLayoutWriteCalls&&hudLayoutTestSaveStatus.find("読込み")!=std::string::npos,
        "same profile rejects obsolete draft revision");
    activateHud("読込み");
    // Revision/update rejection likewise leaves every foreign panel untouched.
    usabilityForeignLayoutWriteCalls=0;testUpdateResult=false;
    activateHud("全体を初期化");activateHud("保存");
    check(usabilityForeignLayoutWriteCalls==0&&hudLayoutTestDirty
        &&hudLayoutTestSaveStatus.find("拒否")!=std::string::npos,
        "Praxis revision rejection preserves local and foreign drafts");
    testUpdateResult=true;activateHud("保存");
    check(usabilityForeignLayoutWriteCalls==2&&!hudLayoutTestDirty,
        "accepted retry after revision rejection completes both panels");
    usabilityForeignLayoutWriteCalls=0;usabilityForeignLayoutFailWriteCall=0;
    unifiedHotkeyTestApi={};navigationFrame(context);
    hudLayoutTargetRequest=10;navigationFrame(context);
    check(hudLayoutTestSelectedTarget==10,"Boss Bar route works without LHolo");
    hudLayoutTargetRequest=8;navigationFrame(context);
    check(hudLayoutTestSelectedTarget==8,"Tab route works without LHolo");
    hudLayoutTargetRequest=9;navigationFrame(context);
    check(hudLayoutTestSelectedTarget==9&&hudLayoutTestTargetCount==9,"Action Bar route works without LHolo");
    content=activeWindow(context,"##praxis_content");ImGui::FocusWindow(content);
    ImGui::ActivateItemByID(content->GetID("位置を指定"));navigationFrame(context);
    ImGui::ActivateItemByID(content->GetID("保存"));navigationFrame(context);navigationFrame(context);
    check(testConfig.informationOptions.hudLayouts.tabTps[1].custom,"Action Bar custom transform saved via editor without LHolo");
    check(!testConfig.informationOptions.hudLayouts.tabTps[0].custom&&!testConfig.informationOptions.hudLayouts.tabTps[2].custom,"TabTPS placements independent");
    legacyGuiState.selected=-4;navigationFrame(context);
    for(auto const& row:unifiedHotkeyUiProbes)check(row.group!=0||row.id!=23,"actual key assignment page excludes retired23");
    check(testConfig.inventoryHud&&testConfig.keybinds[23]=='I'&&testConfig.keybindModifiers[23]==4&&testConfig.keybinds[31]=='Z',
        "product GUI leaves legacy enable and reserved/future bindings untouched");
    notifyPraxisGuiVisibility(false);notifyPraxisGuiVisibility(true);navigationFrame(context);
    check(legacyGuiState.selected==-1,"GUI reopen from HUD editing still opens the module list");
    std::printf("HUD organization: keyboard, small viewport, scrolling, Japanese/English search, editor, foreign panels, retired data and reopen PASS; Minecraft NOT_RUN\n");
    ImGui::DestroyContext(context);
}
