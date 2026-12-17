#pragma once
#include "core/LegacyPlayScreenPolicy.h"
#include <Windows.h>
#include <bcrypt.h>
#include <filesystem>
#include <fstream>
#include <iterator>
namespace praxis::companion {
// Changes take effect on the next game start. Only the two verified complete
// file states are accepted; no patching arbitrary or partially modified files.
inline std::string oreUiDigest(std::string const& bytes) {
    std::array<unsigned char,32> digest{};
    BCRYPT_ALG_HANDLE algorithm{};
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return {};
    auto result=BCryptHash(algorithm,nullptr,0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),static_cast<ULONG>(bytes.size()),
        digest.data(),static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm,0);
    if(result<0)return {};
    std::string hex;hex.reserve(64);
    for(auto v:digest){hex+="0123456789ABCDEF"[v>>4];hex+="0123456789ABCDEF"[v&15];}
    return hex;
}
inline bool syncLegacyOreUi(bool enabled) noexcept {
    try {
        std::array<wchar_t,32768> exe{};
        auto len=GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
        if(!len||len>=exe.size())return false;
        auto path=std::filesystem::path(exe.data()).parent_path()/
            L"data/gui/dist/hbui/index-018f0e6740b840233f22.js";
        constexpr std::string_view original="5522C1CE9A4D53702CC3906A7C080F50C78D9C83F1E5207839A03DE9B209630C";
        constexpr std::string_view patched="B3B3809BD7A352BBECC1308C56E9323806675401F8B38DBFC4AEB48865745703";
        auto target=enabled?patched:original;
        if(!std::filesystem::is_regular_file(path)||std::filesystem::file_size(path)>3000000)return false;
        auto read=[&](){std::ifstream in(path,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});};
        auto bytes=read();auto before=oreUiDigest(bytes);
        if(before==target)return true;
        if(before!=(enabled?original:patched))return false;
        if(!transformLegacyOreUi(bytes,enabled)||oreUiDigest(bytes)!=target)return false;
        auto temp=path;temp+=L".praxis-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
        if(std::filesystem::exists(temp))return false;
        struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove(p,ec);}} cleanup{temp};
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));out.close();
        if(!out||oreUiDigest(read())!=before)return false;
        return MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    } catch (...) {return false;}
}
}
