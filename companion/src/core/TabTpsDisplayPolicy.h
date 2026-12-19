#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace praxis::companion::tabtps::display {

inline constexpr float minFontScale=0.65f;
inline constexpr float maxFontScale=2.0f;
inline constexpr std::size_t separatorMaxBytes=16;
inline constexpr std::uint64_t saveDelayMs=350;

inline bool displaySaveDue(
    std::uint64_t now,std::uint64_t since,bool force) noexcept {
    return force||(now>=since&&now-since>=saveDelayMs);
}

inline bool validFontScale(float value) noexcept {
    return std::isfinite(value)&&value>=minFontScale&&value<=maxFontScale;
}

struct Utf8Codepoint {
    std::size_t length{};
    char32_t value{};
};

inline bool decodeUtf8(
    const unsigned char* input,std::size_t size,Utf8Codepoint& out) noexcept {
    if(!input||size==0)return false;
    auto const lead=input[0];
    if(lead<=0x7f){out={1,lead};return true;}

    std::size_t length{};
    char32_t value{};
    if(lead>=0xc2&&lead<=0xdf){length=2;value=lead&0x1f;}
    else if(lead>=0xe0&&lead<=0xef){length=3;value=lead&0x0f;}
    else if(lead>=0xf0&&lead<=0xf4){length=4;value=lead&0x07;}
    else return false;
    if(size<length)return false;
    for(std::size_t i=1;i<length;++i){
        if((input[i]&0xc0)!=0x80)return false;
        value=(value<<6)|(input[i]&0x3f);
    }
    if((length==3&&value<0x800)||(length==4&&value<0x10000)||
       (value>=0xd800&&value<=0xdfff)||value>0x10ffff)return false;
    out={length,value};
    return true;
}

inline bool validUtf8(std::string_view text) noexcept {
    std::size_t offset=0;
    while(offset<text.size()){
        auto const* input=reinterpret_cast<const unsigned char*>(text.data()+offset);
        Utf8Codepoint decoded{};
        if(!decodeUtf8(input,text.size()-offset,decoded))return false;
        offset+=decoded.length;
    }
    return true;
}

inline bool validSeparator(std::string_view value) noexcept {
    return value.size()<=separatorMaxBytes&&
           value.find('\0')==std::string_view::npos&&validUtf8(value);
}

}
