#pragma once
#include "core/LegacyPlayScreenPolicy.h"
#include <Windows.h>
#include <bcrypt.h>
#include <atomic>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
namespace praxis::companion {
inline constexpr std::string_view legacyOreUiOriginalSha256=
    "5522C1CE9A4D53702CC3906A7C080F50C78D9C83F1E5207839A03DE9B209630C";
inline constexpr std::string_view legacyOreUiPatchedSha256=
    "B3B3809BD7A352BBECC1308C56E9323806675401F8B38DBFC4AEB48865745703";
struct LegacyOreUiBundleIdentity {
    std::string originalSha256{legacyOreUiOriginalSha256};
    std::string patchedSha256{legacyOreUiPatchedSha256};
};
enum class LegacyOreUiFileState { Unknown, Missing, Original, Patched, Unsupported, ReadError, TooLarge };
enum class LegacyOreUiApplyResult { Applied, AlreadyInRequestedState, Unsupported, IoError, ReplacedUnverified };
#ifdef PRAXIS_CONFIG_STORAGE_TEST
inline void (*legacyOreAfterReplace)(){};
inline void (*legacyOreBeforeInspect)(){};
#endif
struct LegacyOreUiFileSnapshot {
    LegacyOreUiFileState state{LegacyOreUiFileState::ReadError};
    std::string sha256;
    std::string error;
};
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
inline std::filesystem::path legacyOreUiPathFromModule() {
    std::array<wchar_t,32768> exe{};
    auto len=GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
    if(!len||len>=exe.size())return {};
    return std::filesystem::path(exe.data()).parent_path()/
        L"data/gui/dist/hbui/index-018f0e6740b840233f22.js";
}
inline bool readLegacyOreUiFile(std::filesystem::path const& path,std::string& bytes,std::string& error) {
    bytes.clear();error.clear();
    std::error_code ec;
    if(!std::filesystem::is_regular_file(path,ec)||ec){error="bundle is not a regular file";return false;}
    auto const size=std::filesystem::file_size(path,ec);
    if(ec){error="bundle size is unavailable";return false;}
    if(size>3000000){error="bundle exceeds the 3000000-byte limit";return false;}
    std::ifstream in(path,std::ios::binary);
    if(!in){error="bundle open failed";return false;}
    bytes=std::string(std::istreambuf_iterator<char>(in),{});
    if(in.bad() || bytes.size()!=size){bytes.clear();error="bundle read failed";return false;}
    return true;
}
inline LegacyOreUiFileSnapshot inspectLegacyOreUiFile(
    std::filesystem::path const& path,LegacyOreUiBundleIdentity const& identity={}) {
    LegacyOreUiFileSnapshot result;
    std::string bytes;
    if(!readLegacyOreUiFile(path,bytes,result.error)) {
        // The STL can also classify ERROR_INVALID_NAME as not_found.
        auto const attrs=GetFileAttributesW(path.c_str());
        auto const code=attrs==INVALID_FILE_ATTRIBUTES?GetLastError():ERROR_SUCCESS;
        if(code==ERROR_FILE_NOT_FOUND||code==ERROR_PATH_NOT_FOUND)result.state=LegacyOreUiFileState::Missing;
        else if(result.error.find("limit")!=std::string::npos)result.state=LegacyOreUiFileState::TooLarge;
        else result.state=LegacyOreUiFileState::ReadError;
        return result;
    }
    result.sha256=oreUiDigest(bytes);
    if(result.sha256.empty()){result.state=LegacyOreUiFileState::ReadError;result.error="SHA-256 failed";return result;}
    if(result.sha256==identity.originalSha256)result.state=LegacyOreUiFileState::Original;
    else if(result.sha256==identity.patchedSha256)result.state=LegacyOreUiFileState::Patched;
    else {result.state=LegacyOreUiFileState::Unsupported;result.error="unknown bundle SHA-256";}
    return result;
}
inline LegacyOreUiApplyResult syncLegacyOreUiFile(
    std::filesystem::path const& path,bool enabled,
    LegacyOreUiBundleIdentity const& identity={},std::string* errorOut=nullptr) noexcept {
    std::string error;
    bool replaced=false;
    auto fail=[&](LegacyOreUiApplyResult result,std::string message) {
        if(errorOut)*errorOut=std::move(message);
        return result;
    };
    try {
        std::string bytes;
        if(!readLegacyOreUiFile(path,bytes,error)) {
            auto const state=inspectLegacyOreUiFile(path,identity).state;
            return fail(state==LegacyOreUiFileState::Unsupported
                ?LegacyOreUiApplyResult::Unsupported:LegacyOreUiApplyResult::IoError,error);
        }
        auto const before=oreUiDigest(bytes);
        auto const& target=enabled?identity.patchedSha256:identity.originalSha256;
        auto const& source=enabled?identity.originalSha256:identity.patchedSha256;
        if(before==target)return LegacyOreUiApplyResult::AlreadyInRequestedState;
        if(before.empty()||before!=source)
            return fail(LegacyOreUiApplyResult::Unsupported,"unknown bundle SHA-256: "+before);
        auto const attributes=GetFileAttributesW(path.c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES)
            return fail(LegacyOreUiApplyResult::IoError,"bundle attributes are unavailable");
        if(attributes&FILE_ATTRIBUTE_READONLY)
            return fail(LegacyOreUiApplyResult::IoError,"bundle is read-only");
        if(!transformLegacyOreUi(bytes,enabled)||oreUiDigest(bytes)!=target)
            return fail(LegacyOreUiApplyResult::Unsupported,"bundle transform or target hash mismatch");
        static std::atomic<std::uint64_t> sequence{};
        auto temp=path;
        temp+=L".praxis-"+std::to_wstring(GetCurrentProcessId())+L"-"
            +std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(++sequence);
        if(std::filesystem::exists(temp))return fail(LegacyOreUiApplyResult::IoError,"temporary file already exists");
        struct Cleanup {std::filesystem::path p;~Cleanup(){std::error_code ec;std::filesystem::remove(p,ec);}} cleanup{temp};
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out)return fail(LegacyOreUiApplyResult::IoError,"temporary open failed");
        out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        out.flush();out.close();
        if(!out)return fail(LegacyOreUiApplyResult::IoError,"temporary write/close failed");
        std::string written,readError;
        if(!readLegacyOreUiFile(temp,written,readError)||oreUiDigest(written)!=target)
            return fail(LegacyOreUiApplyResult::IoError,"temporary hash verification failed: "+readError);
        // Exclude writers and renames during the final hash check. MoveFileExW
        // is path-based, so a rename after CloseHandle remains possible.
        struct Guard {
            HANDLE handle;
            void close(){if(handle!=INVALID_HANDLE_VALUE){CloseHandle(handle);handle=INVALID_HANDLE_VALUE;}}
            ~Guard(){close();}
        } guard{CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr)};
        if(guard.handle==INVALID_HANDLE_VALUE)
            return fail(LegacyOreUiApplyResult::IoError,"cannot guard bundle verification");
        std::string current;
        if(!readLegacyOreUiFile(path,current,readError)||oreUiDigest(current)!=before)
            return fail(LegacyOreUiApplyResult::IoError,"bundle changed before replacement");
        auto const currentAttributes=GetFileAttributesW(path.c_str());
        if(currentAttributes==INVALID_FILE_ATTRIBUTES||(currentAttributes&FILE_ATTRIBUTE_READONLY))
            return fail(LegacyOreUiApplyResult::IoError,"bundle became read-only or unavailable before replacement");
        guard.close();
        if(!MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            return fail(LegacyOreUiApplyResult::IoError,"MoveFileExW failed: "+std::to_string(GetLastError()));
        replaced=true;
#ifdef PRAXIS_CONFIG_STORAGE_TEST
        if(legacyOreAfterReplace)legacyOreAfterReplace();
#endif
        auto const after=inspectLegacyOreUiFile(path,identity);
        auto const expected=enabled?LegacyOreUiFileState::Patched:LegacyOreUiFileState::Original;
        if(after.state!=expected)
            return fail(LegacyOreUiApplyResult::ReplacedUnverified,"post-replace hash verification failed: "+after.error);
        if(errorOut)errorOut->clear();
        return LegacyOreUiApplyResult::Applied;
    } catch (...) {
        if(errorOut)errorOut->clear();
        return replaced?LegacyOreUiApplyResult::ReplacedUnverified:LegacyOreUiApplyResult::IoError;
    }
}
// Compatibility wrapper for older callers. New runtime code passes an explicit
// path and identity so tests never touch the real Minecraft installation.
inline bool syncLegacyOreUi(bool enabled) noexcept {
    auto const path=legacyOreUiPathFromModule();
    if(path.empty())return false;
    auto const result=syncLegacyOreUiFile(path,enabled);
    return result==LegacyOreUiApplyResult::Applied
        ||result==LegacyOreUiApplyResult::AlreadyInRequestedState;
}
}
