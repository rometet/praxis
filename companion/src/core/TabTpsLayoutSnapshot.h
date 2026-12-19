#pragma once
#include "core/HudLayoutPolicy.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace praxis::companion::tabtps {
// Value-only geometry published by the real foreground draw pass. Rect and
// viewport use absolute ImGui coordinates; requestedY is viewport-relative.
struct PanelSnapshot {
    bool valid{};
    std::uint64_t sequence{};
    std::uint64_t updatedMs{};
    std::uint64_t generation{};
    HudRect rect{};
    HudRect viewport{};
    float contentWidth{};
    float contentHeight{};
    float requestedY{};
    float anchorX{.5f};
    float anchorY{};
    HudTransform transform{};
    float fontSize{};
    float referenceScale{1.f};
    float referencePixelSize{};
    // Unclamped line widths at referencePixelSize, in actual draw order.
    std::array<float,2> lineWidths{};
    std::size_t lineCount{};
    bool boss{};
};
using PanelSnapshotSet=std::array<PanelSnapshot,3>;

inline bool freshPanel(PanelSnapshot const& panel,std::uint64_t generation,std::uint64_t now) noexcept {
    // Allow adjacent editor/draw frames, but never reuse a paused world's HUD.
    return generation&&panel.valid&&panel.sequence&&panel.generation==generation
        &&panel.updatedMs&&now>=panel.updatedMs&&now-panel.updatedMs<=250;
}

struct PanelLineGeometry {float width{},height{};};
inline std::array<PanelLineGeometry,2> measurePanelLines(
    PanelSnapshot const& snapshot,float pixelSize,float viewportWidth) noexcept {
    std::array<PanelLineGeometry,2> lines{};
    if(!(pixelSize>0.f)||!(snapshot.referencePixelSize>0.f))return lines;
    float const ratio=pixelSize/snapshot.referencePixelSize;
    float const limit=std::max(32.f,viewportWidth-24.f);
    auto const count=std::min<std::size_t>(snapshot.lineCount,lines.size());
    for(std::size_t i=0;i<count;++i){
        float width=snapshot.lineWidths[i]*ratio;
        float linePixelSize=pixelSize;
        if(width>limit&&width>0.f){
            linePixelSize*=limit/width;
            width=limit;
        }
        lines[i]={width,linePixelSize+3.f};
    }
    return lines;
}

// Mirror displayWindow's measurement, custom anchor and viewport clamps. When
// the draft is unchanged and the viewport matches, return the actual drawn
// rectangle exactly instead of reconstructing it.
inline HudRect previewPanelRect(PanelSnapshot const& snapshot,HudTransform const& draft,
    float viewportWidth,float viewportHeight) noexcept {
    if(!snapshot.valid||!(viewportWidth>0.f)||!(viewportHeight>0.f)||
        !(snapshot.viewport.width>0.f)||!(snapshot.viewport.height>0.f))return {};
    auto const actual=[&]()->HudRect {
        if(!(snapshot.rect.width>0.f)||!(snapshot.rect.height>0.f))return {};
        return {snapshot.rect.x-snapshot.viewport.x,snapshot.rect.y-snapshot.viewport.y,
            snapshot.rect.width,snapshot.rect.height};
    };
    if(snapshot.transform==draft&&
        std::abs(snapshot.viewport.width-viewportWidth)<.01f&&
        std::abs(snapshot.viewport.height-viewportHeight)<.01f)return actual();
    if(!(snapshot.fontSize>0.f)||!(snapshot.referencePixelSize>0.f)||
        !(snapshot.referenceScale>0.f))return actual();

    float const referenceCustom=snapshot.transform.custom&&validHudTransform(snapshot.transform)
        ?snapshot.transform.scale:1.f;
    float const baseScale=snapshot.referenceScale/referenceCustom;
    float const totalScale=baseScale*(draft.custom&&validHudTransform(draft)?draft.scale:1.f);
    float const pixelSize=snapshot.fontSize*std::clamp(totalScale,.325f,6.f);
    auto const lines=measurePanelLines(snapshot,pixelSize,viewportWidth);
    auto const count=std::min<std::size_t>(snapshot.lineCount,lines.size());
    float const limit=std::max(32.f,viewportWidth-24.f);
    float lineWidth{};
    float layoutHeight=snapshot.boss?10.f:0.f;
    for(std::size_t i=0;i<count;++i){
        lineWidth=std::max(lineWidth,lines[i].width);
        layoutHeight+=lines[i].height;
    }
    float width=lineWidth;
    if(snapshot.boss)width=std::min(std::max(190.f,width),limit);
    float centerX=viewportWidth*snapshot.anchorX;
    float currentY=snapshot.requestedY;
    if(draft.custom&&validHudTransform(draft)){
        auto const box=placeTabTps({viewportWidth*snapshot.anchorX-width*.5f,
            snapshot.requestedY,width,layoutHeight},draft,viewportWidth,viewportHeight);
        float const x=std::clamp(box.x,12.f,std::max(12.f,viewportWidth-12.f-box.width));
        centerX=x+box.width*.5f;
        currentY=std::clamp(box.y,0.f,std::max(0.f,viewportHeight-layoutHeight-4.f));
    }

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
    for(std::size_t i=0;i<count;++i){
        auto const& line=lines[i];
        float const x=std::clamp(centerX-line.width*.5f,12.f,
            std::max(12.f,viewportWidth-12.f-line.width));
        include(x,currentY,line.width,line.height);
        currentY+=line.height;
    }
    if(snapshot.boss){
        float const barWidth=std::min(std::max(190.f,lineWidth),limit);
        if(currentY+9.f<=viewportHeight-4.f)
            include(centerX-barWidth*.5f,currentY,barWidth,8.f);
    }
    if(!any)return {};
    return {minX,minY,maxX-minX,maxY-minY};
}
} // namespace praxis::companion::tabtps
