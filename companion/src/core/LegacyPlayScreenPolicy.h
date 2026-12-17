#pragma once
#include <array>
#include <string>
#include <string_view>
#include <utility>
namespace praxis::companion {
// Exact 26.60.05 HBUI bundle. The original server component is still present.
// Keep native account, networking and other screen selection unchanged.
inline constexpr std::array<std::pair<std::string_view,std::string_view>,4> legacyOreUiEdits{{
    {R"JS(Ede=()=>{const e=z0("mc-servers-tab-v2");return t.createElement(Po,{data:e},e=>e?t.createElement(wie,null):t.createElement(Noe,null))})JS",R"JS(Ede=()=>t.createElement(Noe,null))JS"},
    {R"JS(O=k((e,t,n)=>xle([e,t,n],0),[],[P,T,R]),N=k((e,t,n)=>xle([e,t,n],1),[],[P,T,R]),A=k((e,t,n)=>xle([e,t,n],2),[],[P,T,R]))JS",R"JS(O=k((e,t,n)=>xle([e,t,n],1),[],[R,P,T]),N=k((e,t,n)=>xle([e,t,n],2),[],[R,P,T]),A=k((e,t,n)=>xle([e,t,n],0),[],[R,P,T]))JS"},
    {R"JS(t.createElement(re,{when:P},t.createElement(of,{text:L},t.createElement(XJ.Divider,{label:t.createElement("fast-text",{text:C})}),t.createElement(XJ.ItemList,{items:y,renderItem:b}))),t.createElement(re,{when:T},t.createElement(of,{text:M},t.createElement(XJ.Divider,{label:t.createElement("fast-text",{text:w})}),t.createElement(XJ.ItemList,{items:S,renderItem:h}))),t.createElement(re,{when:R},t.createElement(of,{text:F},t.createElement(XJ.Divider,{label:t.createElement("fast-text",{text:x})}),t.createElement(XJ.ItemList,{items:I,renderItem:v}))))JS",R"JS(t.createElement(re,{when:R},t.createElement(of,{text:F},t.createElement(XJ.Divider,{label:t.createElement("fast-text",{text:x})}),t.createElement(XJ.ItemList,{items:I,renderItem:v}))),t.createElement(re,{when:P},t.createElement(of,{text:L},t.createElement(XJ.Divider,{label:t.createElement("fast-text",{text:C})}),t.createElement(XJ.ItemList,{items:y,renderItem:b}))),t.createElement(re,{when:T},t.createElement(of,{text:M},t.createElement(XJ.Divider,{label:t.createElement("fast-text",{text:w})}),t.createElement(XJ.ItemList,{items:S,renderItem:h}))))JS"},
    {R"JS(S=T((e,t,n)=>t===kD.External&&!n.some(t=>t.id===e),[],[E,b,v]);return ee((e,t,n,a)=>{null==t||null==n||a?h(e,kD.ThirdParty):h(t,n)},[h],[y,E,b,S]))JS",R"JS(S=T((e,t,n)=>t===kD.External&&!n.some(t=>t.id===e),[],[E,b,v]),praxisFirstExternal=k(e=>e.length>0?e[0].id:"",[],[v]);return ee((e,t,n,a,r)=>{null==t||null==n||a?r?h(r,kD.External):h(e,kD.ThirdParty):h(t,n)},[h],[y,E,b,S,praxisFirstExternal]))JS"}
}};
inline bool transformLegacyOreUi(std::string& bytes,bool enabled) {
    auto candidate=bytes;
    for(auto const& [original,patched]:legacyOreUiEdits){
        auto from=enabled?original:patched;auto to=enabled?patched:original;
        auto pos=candidate.find(from);
        if(pos==std::string::npos||candidate.find(from,pos+from.size())!=std::string::npos)return false;
        candidate.replace(pos,from.size(),to);
    }
    bytes.swap(candidate);return true;
}
}
