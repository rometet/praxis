#include "core/TabTpsLayoutSnapshot.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace praxis::companion;
using namespace praxis::companion::tabtps;

namespace {
PanelSnapshot fixture() {
    PanelSnapshot s{};
    s.valid=true;
    s.viewport={10.f,20.f,800.f,600.f};
    s.rect={110.f,120.f,200.f,56.f};
    s.contentWidth=200.f;s.contentHeight=56.f;
    s.requestedY=50.f;s.anchorX=.5f;s.anchorY=0.f;
    s.fontSize=20.f;s.referenceScale=1.25f;s.referencePixelSize=25.f;
    s.lineWidths={200.f,100.f};s.lineCount=2;
    return s;
}
bool near(float a,float b) {return std::abs(a-b)<.02f;}
bool near(HudRect const& a,HudRect const& b) {
    return near(a.x,b.x)&&near(a.y,b.y)&&near(a.width,b.width)&&near(a.height,b.height);
}
}

int main() {
    unsigned n{};
    auto check=[&](bool value,char const* label){++n;if(!value){std::cerr<<"FAIL: "<<label<<"\n";throw std::runtime_error(label);}};
    auto s=fixture();
    s.generation=2;s.updatedMs=100;s.sequence=1;
    check(freshPanel(s,2,350)&&!freshPanel(s,2,351)&&!freshPanel(s,3,100)&&!freshPanel(s,2,99),
        "freshness is bounded and generation-specific");
    check(near(previewPanelRect(s,{},800.f,600.f),{100.f,100.f,200.f,56.f}),
        "unchanged transform returns exact actual rectangle relative to viewport");
    auto shifted=fixture();shifted.viewport={-40.f,75.f,800.f,600.f};shifted.rect={60.f,175.f,200.f,56.f};
    check(near(previewPanelRect(shifted,{},800.f,600.f),{100.f,100.f,200.f,56.f}),
        "viewport origin is removed exactly once");

    float const expectedX[]={12.f,300.f,588.f};
    float const expectedY[]={0.f,272.f,540.f};
    for(int anchor=0;anchor<9;++anchor){
        HudTransform draft{};draft.custom=true;draft.anchor=anchor;
        auto const rect=previewPanelRect(s,draft,800.f,600.f);
        check(near(rect,{expectedX[anchor%3],expectedY[anchor/3],200.f,56.f}),
            "all nine anchors share real draw safety clamps");
    }
    HudTransform doubleScale{};doubleScale.custom=true;doubleScale.scale=2.f;doubleScale.anchor=4;
    check(near(previewPanelRect(s,doubleScale,800.f,600.f),{200.f,247.f,400.f,106.f}),
        "draft scale remeasures unclamped line widths and line heights");
    check(near(previewPanelRect(s,doubleScale,320.f,240.f),{12.f,73.5f,296.f,93.f}),
        "compact viewport clamps wide glyphs with the real per-line scale rule");

    auto tab=fixture();tab.transform.custom=true;tab.requestedY=387.f;
    check(near(previewPanelRect(tab,{},800.f,600.f),{300.f,387.f,200.f,56.f}),
        "Tab release preview retains the last requested Tab Y");
    auto jade=fixture();jade.transform.custom=true;jade.lineCount=1;jade.lineWidths={100.f,0.f};jade.requestedY=180.f;
    check(near(previewPanelRect(jade,{},800.f,600.f),{350.f,180.f,100.f,28.f}),
        "Jade stacking Y is snapshot data rather than a fixed preview offset");

    auto boss=fixture();boss.transform.custom=true;boss.lineCount=1;boss.lineWidths={100.f,0.f};
    boss.boss=true;boss.requestedY=180.f;
    HudTransform bottom{};bottom.custom=true;bottom.anchor=8;
    check(near(previewPanelRect(boss,bottom,800.f,600.f),{598.f,558.f,190.f,36.f}),
        "boss preview unions telemetry and the actual 8px bar");
    PanelSnapshot suppressed{};
    check(near(previewPanelRect(suppressed,bottom,800.f,600.f),{}),
        "suppressed or never drawn panel has no fabricated snapshot rectangle");
    check(near(previewPanelRect(s,doubleScale,0.f,600.f),{}),
        "invalid viewport fails closed");

    std::cout<<"TabTPS layout-snapshot acceptance checks: "<<n<<" PASS\n";
}
