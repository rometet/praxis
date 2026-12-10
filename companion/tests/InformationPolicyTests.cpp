#include "core/InformationPolicy.h"
#include "core/UiLayoutPolicy.h"
#include "core/BlockInfoPanelPolicy.h"
#include "core/JadeVisibilityPolicy.h"
#include "core/TopHudLayout.h"
#include "core/Utf8TextFit.h"
#include "render/BlockInfoOverlay.h"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace praxis::companion;
int main() {
    unsigned checks=0;auto require=[&](bool value,char const* label){++checks;if(!value)throw std::runtime_error(label);};
    try {
        InformationOptions options;require(validInformationOptions(options),"default options");
        require(!options.infoHud&&!options.durabilityHud&&!options.bundlePreview&&!options.durabilityInformation,"all features default OFF");
        for(float bad:{0.1f,3.1f,std::numeric_limits<float>::quiet_NaN()}) {auto o=options;o.scale=bad;require(!validInformationOptions(o),"bad scale");}
        for(int bad:{-1,3}) {auto o=options;o.durabilityMode=bad;require(!validInformationOptions(o),"bad display mode");}
        auto d=durabilityValue("Tool",3,10);require(d&&d->remaining==7&&d->ratio==0.7f,"remaining fraction");
        require(durabilityText(*d)=="7 / 10 (70%)","durability text");
        require(!durabilityValue("Unknown",0,0)&&!durabilityValue("Bad",-1,10),"non damageable and bad damage");
        auto broken=durabilityValue("Broken",100,10);require(broken&&broken->remaining==0,"damage clamp");
        InformationSnapshot sample;sample.valid=true;sample.generation=9;sample.observedMs=100;
        require(informationCurrent(sample,9,1100),"fresh boundary");
        require(!informationCurrent(sample,9,1101)&&!informationCurrent(sample,8,100)&&!informationCurrent(sample,9,99),"stale generation and clock");
        require(formatInformationLines(sample,options).empty(),"unknown values not fake zero");
        options.lines.fill(false);options.lines[0]=options.lines[13]=options.lines[15]=true;
        options.showUnavailable=true;auto unavailable=formatInformationLines(sample,options);
        require(unavailable==std::vector<std::string>{"Coordinates: Unavailable","Rotation: Unavailable","Chunk: Unavailable"},"unavailable selected rows in configured order");
        sample.durability[2]=*d;sample.durability[4]=*durabilityValue("Full",0,10);
        require(selectDurabilityRows(sample,options).size()==2,"equipment order");
        options.durabilityShowFull=false;auto rows=selectDurabilityRows(sample,options);
        require(rows.size()==1&&rows[0].first==2,"hide full equipment");
        for(auto [coordinate,expected]:std::array<std::pair<double,int>,5>{{{-0.1,-1},{-16.1,-17},{0,0},{15.9,15},{16,16}}})
            require(informationBlock(coordinate)==expected,"floor coordinates");
        require(informationChunk(-1)==-1&&informationChunk(-16)==-1&&informationChunk(-17)==-2,"negative chunks");
        require(!informationBlock(std::numeric_limits<double>::infinity())&&!informationBlock(2147483648.0),"integer bounds");
        require(dimensionCoordinateScale(0)==0.125&&dimensionCoordinateScale(1)==8.0&&!dimensionCoordinateScale(2),"cross dimension scale");
        require(informationLineNames.size()==23,"all audited information fields");
        auto layout=durabilityHudLayout(6,1920,1080,options);
        require(layout.x>=0&&layout.y>=0&&layout.x+layout.width<=1920&&layout.y+layout.height<=1080,"equipment panel viewport");
        auto tiny=durabilityHudLayout(99,320,180,options);
        require(tiny.x>=0&&tiny.y>=0&&tiny.x+tiny.width<=320&&tiny.y+tiny.height<=180,"bounded equipment rows and small viewport");
        auto smaller=durabilityHudLayout(6,10,10,options);
        require(smaller.x+smaller.width<=10&&smaller.y+smaller.height<=10,"tiny viewport does not overflow");
        require(durabilityHudLayout(6,0,10,options).scale==0&&durabilityHudLayout(6,std::numeric_limits<float>::infinity(),10,options).scale==0,"invalid viewport rejects draw");
        auto bad=options;bad.durabilityX=std::numeric_limits<float>::infinity();
        require(!validInformationOptions(bad),"invalid equipment anchor");
        for(float ly:{0.125f,0.25f,0.5f,1.0f})for(float user:{0.5f,1.f,2.f,3.f}) {
            float fontScale=nativeTextScale(14*user,ly,9);
            require(std::abs(9*fontScale/ly-14*user)<0.001f,"native text physical size invariant under GUI scale");
            require(9*fontScale/ly<15*user,"native text fits before next equipment line");
        }
        require(nativeTextScale(14,0,9)==0&&nativeTextScale(14,0.25f,0)==0,"reject invalid native font metrics");
        std::array<HudRect,2> reserved{paperDollBounds(.25f,.25f),HudRect{12,300,316,268}};
        auto info=placeHud({12,80,430,450},2048,1152,reserved);
        require(!hudIntersects(info,reserved[0])&&!hudIntersects(info,reserved[1]),"Info HUD avoids paper doll and equipment");
        require(info.x+info.width<=2048&&info.y+info.height<=1152,"measured Info HUD fits viewport");
        auto doll=paperDollBounds(.25f,.25f);
        auto native=placeHud({12,300,316,268},2048,1152,{&doll,1});
        std::array occupied{doll,native};
        auto measuredInfo=placeHud({12,80,430,450},2048,1152,occupied);
        std::array allOccupied{doll,native,measuredInfo};
        auto chunks=placeHud({10,300,270,126},2048,1152,allOccupied);
        require(!hudIntersects(native,measuredInfo)&&!hudIntersects(native,chunks)&&!hudIntersects(measuredInfo,chunks),"placed Info equipment and Chunk panels do not intersect");
        require(!hudIntersects(native,doll)&&!hudIntersects(measuredInfo,doll)&&!hudIntersects(chunks,doll),"all HUDs avoid paper doll");
        auto requested=placeHud({500,100,300,200},2048,1152,reserved);
        require(requested.x==500&&requested.y==100,"free configured anchor preserved");
        require(currentPreviewDraw(9,3,9,3,100,320),"native preview foreground receipt boundary");
        require(!currentPreviewDraw(8,3,9,3,100,110)&&!currentPreviewDraw(9,4,9,3,100,110)
            &&!currentPreviewDraw(9,3,9,3,100,321)&&!currentPreviewDraw(9,3,9,3,100,99),"stale world revision and clock receipts rejected");
        auto panel=blockInfoPanelLayout(1920,1080,300,48,1.0f,0,0);
        require(panel.valid&&std::abs((panel.x+panel.width*0.5f)-960.f)<0.01f,"Jade panel is top-centre");
        require(panel.y==6.f,"Jade panel keeps a compact physical top margin");
        auto compact=blockInfoPanelLayout(320,200,480,180,2.0f,0,0);
        require(compact.valid&&compact.x>=0&&compact.y>=0
            &&compact.x+compact.width<=320&&compact.y+compact.height<=200,
            "Jade panel fits a compact viewport");
        auto shifted=blockInfoPanelLayout(1920,1080,300,48,1.0f,5000,5000);
        require(shifted.valid&&shifted.x+shifted.width<=1920&&shifted.y+shifted.height<=1080,
            "Jade offset is clamped to the viewport");
        require(!blockInfoPanelLayout(0,1080,300,48,1,0,0).valid
            &&!blockInfoPanelLayout(1920,1080,300,48,0,0,0).valid,
            "invalid Jade geometry fails closed");
        // Jade / TabTPS top-centre stacking: TabTPS stays at the very top while
        // no Jade panel was actually rendered this frame, and moves below the
        // real panel rectangle only while it is visible.
        for (auto const& viewport : {std::pair<float,float>{1920.f,1080.f},
                {2560.f,1440.f},{1280.f,720.f},{854.f,480.f}}) {
            for (float scale : {0.5f, 1.0f, 1.5f, 2.0f, 2.5f}) {
                auto const jade = blockInfoPanelLayout(viewport.first, viewport.second,
                    300.f, 64.f, scale, 0.f, 0.f);
                require(jade.valid, "Jade panel layout for the stack");
                auto const stack = topHudStack(viewport.second, true, jade.y,
                    jade.y + jade.height, 22.f);
                require(stack.tabBossY >= jade.y + jade.height + kTopHudGap - 0.01f,
                    "TabTPS boss bar sits below the actual Jade rectangle");
                if (stack.tabBossVisible)
                    require(stack.tabBossY + 22.f <= viewport.second + 0.01f,
                        "visible TabTPS boss bar stays inside the viewport");
            }
        }
        auto const noJade = topHudStack(1080.f, false, 0.f, 0.f, 22.f);
        require(noJade.tabBossVisible && noJade.tabBossY == kTabBossBarTop
            && !noJade.stacked, "without a visible Jade panel TabTPS stays at the very top");
        auto const staleJade = topHudStack(1080.f, false, 120.f, 184.f, 22.f);
        require(staleJade.tabBossY == kTabBossBarTop && !staleJade.stacked,
            "a hidden/stale Jade rectangle cannot reserve space");
        auto const shiftedJade = topHudStack(1080.f, true, 120.f, 184.f, 22.f);
        require(shiftedJade.stacked && shiftedJade.tabBossY >= 188.f,
            "a user Jade Y offset moves TabTPS below the actual panel");
        auto const topTiny = topHudStack(40.f, true, 8.f, 80.f, 22.f);
        require(!topTiny.tabBossVisible, "no-space fallback suppresses the TabTPS bar");
        auto const noBoss = topHudStack(1080.f, true, 8.f, 80.f, 0.f);
        require(!noBoss.tabBossVisible, "a zero-height TabTPS bar is not drawn");
        auto const invalidJade = topHudStack(1080.f, true, 80.f, 40.f, 22.f);
        require(invalidJade.tabBossY == kTabBossBarTop && !invalidJade.stacked,
            "an inverted invalid Jade rect fails closed to the top position");
        require(!topHudStack(-1.f, true, 8.f, 80.f, 22.f).tabBossVisible,
            "invalid viewport fails the stack closed");
        // Long labels only change Jade's width, not the vertical reservation.
        auto const longLabel = blockInfoPanelLayout(854, 480, 5000, 90, 1.f, 0, 0);
        require(longLabel.valid && longLabel.x >= 0 && longLabel.width <= 846.f,
            "long Jade labels are width-clamped without moving the TabTPS stack");
        // Round-7 Jade panel metrics: one shared source for the published
        // rectangle, tab stacking, icon resolution, physical ImGui text lines
        // and text columns. Sizes are physical pixels at the user's panel scale;
        // the Minecraft GUI scale is not multiplied in again (round 5 did that
        // and the panel became huge). The 18/16/14 px hierarchy is the minimum
        // the shared 18 px Japanese font can render without the round-6
        // native-logical-glyph crush.
        // Regression: the text column used to be reconstructed by subtracting
        // the icon/padding from the panel width. At fractional font widths the
        // float round-trip returned a value a hair below the measured text
        // width, so the fit loop removed the final glyph ("minecraft:observe").
        // The column is now exactly the measured width when the viewport does
        // not clamp the panel.
        for (auto const& viewport : {std::pair<float,float>{2560.f,1440.f},
                {1920.f,1080.f},{1280.f,720.f},{854.f,480.f}}) {
            for (float scale : {0.5f, 0.75f, 1.f, 1.5f, 2.f, 2.5f}) {
                for (float measured : {47.02f, 100.02f, 137.31f, 157.53f, 199.99f, 240.07f}) {
                    auto const style = blockInfoPanelStyle(scale, true, 2, true, measured);
                    auto const panel = blockInfoPanelLayoutAt(viewport.first, viewport.second,
                        style.contentWidth, style.contentHeight, style.topMargin, 0.f, 0.f);
                    auto const text = blockInfoTextLayoutAt(panel.x, panel.y, panel.width,
                        panel.height, style, 2, true);
                    require(panel.valid && text.valid,
                        "Jade fractional text column layout is valid at every scale/viewport");
                    require(text.availableWidth == measured,
                        "Jade text column is exactly the measured width, never a round-trip shrink");
                }
            }
        }
        // Long names must truncate at a UTF-8 code-point boundary and show an
        // ellipsis instead of silently losing the last glyph. The width here is
        // a synthetic monospace metric: ASCII 7 px, multi-byte 18 px, ellipsis
        // 18 px. This mirrors the "minecraft:observe" report at a narrower
        // column than the full identifier.
        {
            auto const measured = [](std::string_view value) {
                float width = 0.0f;
                for (std::size_t i = 0; i < value.size();) {
                    unsigned char const lead = static_cast<unsigned char>(value[i]);
                    std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2
                        : (lead >> 4) == 0xe ? 3 : 4;
                    if (i + length > value.size()) length = 1;
                    width += length == 1 ? 7.0f : 18.0f;
                    i += length;
                }
                return width;
            };
            auto const validUtf8 = [](std::string_view value) {
                for (std::size_t i = 0; i < value.size();) {
                    unsigned char const lead = static_cast<unsigned char>(value[i]);
                    std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2
                        : (lead >> 4) == 0xe ? 3 : (lead >> 3) == 0x1e ? 4 : 0;
                    if (!length || i + length > value.size()) return false;
                    for (std::size_t n = 1; n < length; ++n)
                        if ((static_cast<unsigned char>(value[i + n]) & 0xc0) != 0x80) return false;
                    i += length;
                }
                return true;
            };
            require(fitUtf8Text("minecraft:observer", 255, 1000.0f, measured) == "minecraft:observer",
                "a short ordinary title is never touched by the fit pass");
            // "minecraft:observer" is 18 ASCII cells; 120 px is 17 cells, i.e.
            // exactly the reported truncated width.
            auto const shortened = fitUtf8Text("minecraft:observer", 255, 120.0f, measured);
            require(shortened != "minecraft:observer" && shortened.ends_with(utf8Ellipsis)
                && validUtf8(shortened),
                "an overlong title gets a visible UTF-8 ellipsis instead of a silent missing glyph");
            auto const japanese = fitUtf8Text("\xe8\xa6\xb3\xe5\xaf\x9f\xe8\x80\x85"
                "\xe3\x83\x96\xe3\x83\xad\xe3\x83\x83\xe3\x82\xaf", 255, 80.0f, measured);
            require(japanese.ends_with(utf8Ellipsis) && validUtf8(japanese),
                "Japanese truncation keeps whole multi-byte code points");
            auto const bounded = fitUtf8Text("abcdefghijklmno", 10, 1000.0f, measured);
            require(bounded == "abcdefghij" && validUtf8(bounded),
                "the fixed frame byte budget truncates on a UTF-8 boundary");
            require(fitUtf8Text("abc", 255, 0.0f, measured).empty(),
                "an unusable column fits nothing rather than inventing text");
        }
        auto const defaultStyle = blockInfoPanelStyle(1.f, true, 3, true, 240.f);
        require(defaultStyle.valid, "Jade default style is valid");
        require(std::abs(defaultStyle.titlePixels - 18.f) < 0.001f
            && std::abs(defaultStyle.detailPixels - 16.f) < 0.001f
            && std::abs(defaultStyle.attributionPixels - 14.f) < 0.001f
            && std::abs(defaultStyle.pad - 4.f) < 0.001f
            && std::abs(defaultStyle.topMargin - 6.f) < 0.001f
            && std::abs(defaultStyle.lineGap - 1.f) < 0.001f,
            "round-7 Jade typography is readable physical pixels");
        require(std::abs(defaultStyle.iconPixels - 32.f) < 0.001f
            && defaultStyle.iconMultiple == 2.f,
            "default Jade icon is a crisp 2x native 16 px canvas");
        require(defaultStyle.contentHeight < 100.f,
            "default Jade panel stays unobtrusive (under 100 px tall)");
        // The extra round-8 detail rows must not turn the panel into a wall of
        // text: even the full five rows stay clearly below a quarter viewport.
        auto const fullStyle = blockInfoPanelStyle(1.f, true, 5, true, 240.f);
        require(fullStyle.valid && fullStyle.contentHeight < 130.f,
            "full round-8 Jade panel stays compact");
        for (float scale : {0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 2.5f}) {
            for (std::size_t details : {0u, 1u, 2u, 3u, 5u}) {
                for (bool icon : {false, true}) {
                    auto const style = blockInfoPanelStyle(scale, icon, details, true, 240.f);
                    require(style.valid, "Jade style is valid at every supported scale");
                    require(style.iconMultiple >= 1.f
                        && style.iconMultiple == std::round(style.iconMultiple)
                        && style.iconPixels >= 16.f && style.iconPixels <= 64.f,
                        "Jade icon is an integer 16-unit canvas of at most 64 px");
                    require(std::abs(style.iconPixels - style.iconMultiple * 16.f) < 0.001f,
                        "Jade icon keeps a square native-canvas size in physical pixels");
                    if (!icon) require(style.contentWidth < blockInfoPanelStyle(
                            scale, true, details, true, 240.f).contentWidth,
                        "a hidden icon does not reserve icon width");
                    require(std::abs(style.titlePixels - 18.f * scale) < 0.001f
                        && std::abs(style.detailPixels - 16.f * scale) < 0.001f
                        && std::abs(style.attributionPixels - 14.f * scale) < 0.001f,
                        "Jade text scales only with the user panel setting");
                    require(style.titlePixels >= 9.f && style.detailPixels >= 8.f,
                        "Jade text never falls below the shared font's readable range");
                    require(style.titlePixels > style.detailPixels
                        && style.detailPixels > style.attributionPixels,
                        "Jade title/detail/attribution hierarchy is preserved");
                    float const expectedWidth = style.pad
                        + (icon ? style.iconPixels + style.gap : 0.f) + 240.f + style.pad;
                    require(std::abs(style.contentWidth - expectedWidth) < 0.01f,
                        "Jade panel width derives from the icon and enough padding");
                    float const expectedHeight =
                        std::max(icon ? style.iconPixels : 0.f, style.bodyHeight) + 2.f * style.pad;
                    require(std::abs(style.contentHeight - expectedHeight) < 0.01f,
                        "Jade panel height surrounds the tallest content row");
                }
            }
        }
        // The icon renderer takes GUI units on a 16-unit canvas. The physical
        // square must round-trip exactly once at GUI scale 1/2/3/4; the old
        // round-5 formula could apply both lx and the GUI scale.
        for (float guiScale : {1.f, 2.f, 3.f, 4.f}) {
            float const lx = 1.f / guiScale, ly = 1.f / guiScale;
            for (float scale : {0.5f, 1.f, 1.5f, 2.f, 2.5f}) {
                auto const style = blockInfoPanelStyle(scale, true, 2, true, 200.f);
                float const logical = blockInfoIconLogicalScale(style.iconPixels, lx, ly);
                require(logical > 0.f, "Jade icon has a valid logical scale");
                float const physical = 16.f * logical / std::min(lx, ly);
                require(std::abs(physical - style.iconPixels) < 0.01f,
                    "Jade icon physical size is converted exactly once");
                require(physical <= 64.5f && physical >= 15.9f,
                    "Jade icon stays at its configured physical size across GUI scales");
            }
        }
        require(std::abs(blockInfoIconLogicalScale(defaultStyle.iconPixels, 1.f / 3.f, 1.f / 3.f)
                - defaultStyle.iconPixels / (16.f * 3.f)) < 0.0001f,
            "Jade icon divides the GUI scale exactly once");
        require(blockInfoIconLogicalScale(8.f, .5f, .5f) == 0.f
            && blockInfoIconLogicalScale(80.f, .5f, .5f) == 0.f
            && blockInfoIconLogicalScale(32.f, 0.f, .5f) == 0.f
            && blockInfoIconLogicalScale(32.f, .5f, std::numeric_limits<float>::infinity()) == 0.f,
            "invalid Jade icon conversion fails closed");
        // Round-7 targeted geometry at the GUI scales the user actually runs
        // (1/2/3/5) and several window sizes. This locks the one-and-only
        // physical -> logical icon transform and the physical ImGui text line
        // positions. The old round-6 formula rounded the already-logical value
        // and divided by lx again: at GUI scale 5 it submitted the icon at five
        // times its logical position while the log still said submitted=1.
        for (auto const& viewport : {std::pair<float,float>{2560.f,1440.f},
                {1920.f,1080.f},{1280.f,720.f},{854.f,480.f}}) {
            for (float gui : {1.f, 2.f, 3.f, 5.f}) {
                float const lx = 1.f / gui, ly = 1.f / gui;
                auto const style = blockInfoPanelStyle(1.f, true, 3, true,
                    std::min(240.f, blockInfoTextColumnLimit(viewport.first, 1.f)));
                auto const panel = blockInfoPanelLayoutAt(viewport.first, viewport.second,
                    style.contentWidth, style.contentHeight, style.topMargin, 0.f, 0.f);
                require(panel.valid, "round-7 Jade panel layout at every GUI scale");
                auto const text = blockInfoTextLayoutAt(panel.x, panel.y, panel.width,
                    panel.height, style, 3, true);
                require(text.valid, "round-7 physical text layout at every GUI scale");
                require(text.titleY >= panel.y - 0.01f
                    && text.attributionY + style.attributionPixels
                        <= panel.y + panel.height + 0.01f,
                    "round-7 title/detail/attribution lines stay inside the panel");
                require(text.textX >= panel.x + style.pad
                    && text.textX + text.availableWidth <= panel.x + panel.width - style.pad + 0.01f,
                    "round-7 text column stays right of the icon and inside the panel");
                require(style.titlePixels >= 18.f && style.detailPixels >= 16.f
                    && style.attributionPixels >= 14.f,
                    "round-7 default typography is physical-pixel readable");
                auto const icon = blockInfoIconPlacement(panel.x + style.pad,
                    panel.y + style.pad, style.iconPixels, lx, ly);
                require(icon.valid, "round-7 Jade icon placement is valid");
                require(std::abs(icon.x / lx - std::round(panel.x + style.pad)) < 0.001f
                    && std::abs(icon.y / ly - std::round(panel.y + style.pad)) < 0.001f,
                    "round-7 icon physical origin round-trips through lx/ly exactly once");
                require(icon.x >= 0.f && icon.y >= 0.f
                    && icon.x < viewport.first * lx && icon.y < viewport.second * ly,
                    "round-7 icon origin stays inside the logical viewport at GUI scale 5");
                require(icon.x + 16.f * icon.scale <= viewport.first * lx + 0.01f
                    && icon.y + 16.f * icon.scale <= viewport.second * ly + 0.01f,
                    "round-7 icon square stays inside the logical viewport");
                require(std::abs(16.f * icon.scale / lx - style.iconPixels) < 0.01f,
                    "round-7 icon physical square is exact at GUI scale 1/2/3/5");
                BlockInfoOverlayFrame frame{};
                frame.x = panel.x;
                frame.y = panel.y;
                frame.width = panel.width;
                frame.height = panel.height;
                frame.textX = text.textX;
                frame.textWidth = text.availableWidth;
                frame.lineCount = 3;
                frame.lines[0] = {text.titleY, style.titlePixels, 0, "Iron Block"};
                frame.lines[1] = {text.firstDetailY, style.detailPixels, 1, "Mineable with pickaxe"};
                frame.lines[2] = {text.attributionY, style.attributionPixels, 2,
                    "minecraft:iron_block"};
                frame.publishedAt = 1;
                require(frame.valid(), "round-7 overlay frame accepts physical text geometry");
                frame.lines[2].y = panel.y + panel.height;
                require(!frame.valid(), "round-7 overlay frame rejects text below the panel");
            }
        }
        require(!blockInfoIconPlacement(-1.f, 10.f, 32.f, .2f, .2f).valid
            && !blockInfoIconPlacement(10.f, std::numeric_limits<float>::infinity(), 32.f, .2f, .2f).valid
            && !blockInfoIconPlacement(10.f, 10.f, 8.f, .2f, .2f).valid
            && !blockInfoIconPlacement(10.f, 10.f, 32.f, 0.f, .2f).valid,
            "round-7 invalid icon placement fails closed");
        // Icon placement: the reserved square and the text column must stay
        // inside the compact panel at the default size.
        auto const placedStyle = blockInfoPanelStyle(1.f, true, 3, true, 200.f);
        auto const placed = blockInfoPanelLayoutAt(1920.f, 1080.f, placedStyle.contentWidth,
            placedStyle.contentHeight, placedStyle.topMargin, 0.f, 0.f);
        require(placed.valid && placed.width <= 320.f && placed.height <= 100.f,
            "default Jade layout is compact");
        float const iconX = placed.x + placedStyle.pad;
        float const iconY = placed.y + placedStyle.pad;
        float const iconRight = iconX + placedStyle.iconPixels;
        float const iconBottom = iconY + placedStyle.iconPixels;
        float const textStart = iconRight + placedStyle.gap;
        require(iconX >= placed.x && iconRight <= placed.x + placed.width
            && iconY >= placed.y && iconBottom <= placed.y + placed.height,
            "Jade icon slot stays inside the panel");
        require(textStart > iconRight
            && textStart + 200.f <= placed.x + placed.width - placedStyle.pad + 0.01f,
            "Jade text column starts after the icon and fits");
        // Round 8: the upstream Jade tooltip needs the harvest row, the tool
        // row, the registry id and the distance, so the audited capacity is
        // five detail lines. Six is still out of range and must fail closed.
        require(blockInfoPanelStyle(1.f, true, 5, true, 200.f).valid,
            "Jade accepts the round-8 five detail lines");
        require(blockInfoStateBudget(1, false, true) == 3
            && blockInfoStateBudget(1, true, true) == 2
            && blockInfoStateBudget(5, true, true) == 0,
            "Jade optional debug states cannot hide registry id or distance");
        require(blockInfoPanelStyle(1.f, true, 6, true, 200.f).valid == false,
            "Jade rejects more than five detail lines");
        require(blockInfoPanelStyle(std::numeric_limits<float>::infinity(), true, 1, false, 200.f).valid == false
            && blockInfoPanelStyle(1.f, true, 1, false, -1.f).valid == false
            && blockInfoPanelStyle(1.f, true, 1, false, std::numeric_limits<float>::quiet_NaN()).valid == false,
            "invalid Jade style inputs fail closed");
        auto const smallIcon = blockInfoPanelStyle(0.5f, true, 2, true, 100.f);
        auto const largeIcon = blockInfoPanelStyle(2.5f, true, 2, true, 100.f);
        require(largeIcon.iconPixels > smallIcon.iconPixels
            && largeIcon.contentHeight > smallIcon.contentHeight,
            "Jade icon and panel scale together with the user setting");
        require(blockInfoTextColumnLimit(1920.f, 1.f) > 0.f
            && blockInfoTextColumnLimit(1920.f, 1.f) <= 260.5f
            && blockInfoTextColumnLimit(854.f, 1.f) <= 260.5f
            && blockInfoTextColumnLimit(1920.f, 2.f) <= 520.5f,
            "long Jade labels are capped to a compact physical column");
        require(blockInfoTextColumnLimit(0.f, 1.f) == 0.f
            && blockInfoTextColumnLimit(1920.f, 0.f) == 0.f,
            "invalid Jade text-column inputs fail closed");
        auto const cappedStyle = blockInfoPanelStyle(1.f, true, 1, false,
            blockInfoTextColumnLimit(1920.f, 1.f));
        auto const cappedLayout = blockInfoPanelLayoutAt(1920.f, 1080.f,
            cappedStyle.contentWidth, cappedStyle.contentHeight, cappedStyle.topMargin, 0.f, 0.f);
        require(cappedLayout.valid && cappedLayout.width <= 320.f,
            "a long label cannot stretch the Jade panel across the viewport");
        for (auto const& viewport : {std::pair<float,float>{1920.f,1080.f},
                {2560.f,1440.f},{1280.f,720.f},{854.f,480.f}}) {
            for (float scale : {0.5f, 1.0f, 1.5f, 2.0f, 2.5f}) {
                auto const style = blockInfoPanelStyle(scale, true, 3, true,
                    std::min(240.f, blockInfoTextColumnLimit(viewport.first, scale)));
                auto const jade = blockInfoPanelLayoutAt(viewport.first, viewport.second,
                    style.contentWidth, style.contentHeight, style.topMargin, 0.f, 0.f);
                require(jade.valid, "Jade style produces a layout for the TabTPS stack");
                require(jade.y >= style.topMargin - 0.01f || jade.y == 0.f,
                    "Jade keeps the physical top margin");
                require(jade.x >= 0.f && jade.y >= 0.f
                    && jade.x + jade.width <= viewport.first + 0.01f
                    && jade.y + jade.height <= viewport.second + 0.01f,
                    "Jade panel fits the viewport at every GUI-independent scale");
                float const bossHeight = 24.f;
                auto const stack = topHudStack(viewport.second, true, jade.y,
                    jade.y + jade.height, bossHeight);
                if (stack.tabBossVisible) {
                    require(stack.tabBossY >= jade.y + jade.height + kTopHudGap - 0.01f,
                        "visible TabTPS boss bar sits below the actual full-height Jade panel");
                    require(stack.tabBossY + bossHeight <= viewport.second + 0.01f,
                        "visible TabTPS boss bar stays inside the viewport");
                }
            }
        }
        // Jade rectangle freshness: the published rect is valid only for the
        // current/slow frame and fails closed for stale, future or torn values.
        HudRect jadeRect{120.f, 8.f, 240.f, 64.f};
        require(jadeRectUsable(jadeRect, 1000, 1000), "fresh Jade rectangle is usable");
        require(jadeRectUsable(jadeRect, 1000, 1000 + kJadeRectMaxAgeMs),
            "Jade rectangle survives the exact freshness boundary");
        require(!jadeRectUsable(jadeRect, 1000, 1001 + kJadeRectMaxAgeMs),
            "an expired Jade rectangle cannot reserve TabTPS space");
        require(!jadeRectUsable(jadeRect, 0, 1000) && !jadeRectUsable(jadeRect, 1001, 1000),
            "unpublished and future Jade receipts fail closed");
        require(!jadeRectUsable({120, 8, -1, 64}, 1000, 1000)
            && !jadeRectUsable({120, 8, 0, 64}, 1000, 1000)
            && !jadeRectUsable({std::numeric_limits<float>::quiet_NaN(), 8, 240, 64}, 1000, 1000),
            "invalid Jade rectangles fail closed");
        std::cout<<"Information policy checks: "<<checks<<" PASS\n";return 0;
    }catch(std::exception const& error){std::cerr<<error.what()<<'\n';return 1;}
}
