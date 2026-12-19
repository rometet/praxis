#pragma once
#include <Windows.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>

namespace praxis::companion::tabtps::display {

enum class DisplayStorageResult { Saved, WriteFailed, ReplaceFailed };

// Optional process-local fault injection for standalone tests. Production uses
// the default writer and MoveFileExW replacement when hooks are null.
struct DisplayStorageHooks {
    void* context{};
    bool (*write)(void*,std::filesystem::path const&,std::string_view){};
    bool (*replace)(void*,std::filesystem::path const&,std::filesystem::path const&){};
};

namespace detail {
inline bool writeDisplayBytes(std::filesystem::path const& path,std::string_view content) {
    if(content.size()>static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()))return false;
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    if(!out)return false;
    out.write(content.data(),static_cast<std::streamsize>(content.size()));
    out.flush();
    out.close();
    return static_cast<bool>(out);
}
inline bool replaceDisplayFile(
    std::filesystem::path const& temporary,std::filesystem::path const& destination) {
    return MoveFileExW(temporary.c_str(),destination.c_str(),
        MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
}
} // namespace detail

inline DisplayStorageResult writeDisplaySettings(
    std::filesystem::path const& destination,std::string_view content,
    DisplayStorageHooks const* hooks=nullptr) noexcept {
    std::filesystem::path temporary;
    bool writing=false;
    try {
        if(destination.empty())return DisplayStorageResult::WriteFailed;
        auto const parent=destination.parent_path();
        if(!parent.empty())std::filesystem::create_directories(parent);
        static std::atomic<std::uint64_t> sequence{};
        temporary=destination;
        temporary+=L".pending-"+std::to_wstring(GetCurrentProcessId())+L"-"+
            std::to_wstring(++sequence);
        struct Cleanup {
            std::filesystem::path path;
            ~Cleanup(){if(!path.empty()){std::error_code ec;std::filesystem::remove(path,ec);}}
        } cleanup{temporary};

        writing=true;
        bool const written=hooks&&hooks->write
            ?hooks->write(hooks->context,temporary,content)
            :detail::writeDisplayBytes(temporary,content);
        writing=false;
        if(!written)return DisplayStorageResult::WriteFailed;
        bool const replaced=hooks&&hooks->replace
            ?hooks->replace(hooks->context,temporary,destination)
            :detail::replaceDisplayFile(temporary,destination);
        if(!replaced)return DisplayStorageResult::ReplaceFailed;
        cleanup.path.clear();
        return DisplayStorageResult::Saved;
    } catch(...) {
        return writing?DisplayStorageResult::WriteFailed:DisplayStorageResult::ReplaceFailed;
    }
}

} // namespace praxis::companion::tabtps::display
