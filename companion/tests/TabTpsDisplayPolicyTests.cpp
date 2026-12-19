#include "core/TabTpsDisplayPolicy.h"
#include "core/TabTpsDisplayStorage.h"

#include <algorithm>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace praxis::companion::tabtps::display;

namespace {
void writeBytes(std::filesystem::path const& path,std::string const& bytes) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    out.close();
    if(!out)throw std::runtime_error("fixture write failed");
}
std::string readBytes(std::filesystem::path const& path) {
    std::ifstream in(path,std::ios::binary);
    std::ostringstream out;out<<in.rdbuf();return out.str();
}
bool failWrite(void*,std::filesystem::path const& path,std::string_view content) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(content.data(),static_cast<std::streamsize>(std::min<std::size_t>(4,content.size())));
    out.close();
    return false;
}
bool failReplace(void*,std::filesystem::path const&,std::filesystem::path const&) {
    return false;
}
} // namespace

int main(){
    unsigned n{};
    auto check=[&](bool value,char const* label){
        ++n;if(!value)throw std::runtime_error(label);
    };
    auto roundtrip=[](float value){
        std::ostringstream out;out<<value;
        return std::stof(out.str());
    };
    for(float value:{0.65f,0.66f,1.0f,1.25f,2.0f}){
        auto const loaded=roundtrip(value);
        check(validFontScale(loaded),"serialized font scale remains valid");
        check(loaded==value,"font scale roundtrip preserves float value");
    }
    check(!validFontScale(0.64f),"below minimum rejected");
    check(!validFontScale(2.01f),"above maximum rejected");
    check(!validFontScale(std::numeric_limits<float>::quiet_NaN()),"NaN rejected");
    check(!validFontScale(std::numeric_limits<float>::infinity()),"infinity rejected");
    check(!displaySaveDue(1000,1000,false),"delayed save is not due immediately");
    check(!displaySaveDue(1349,1000,false),"delayed save waits through 349 ms");
    check(displaySaveDue(1350,1000,false),"delayed save is due at 350 ms");
    check(displaySaveDue(1000,1000,true),"forced save bypasses delay");
    check(!displaySaveDue(999,1000,false),"clock regression does not flush early");

    struct GlyphCase { char const* text; std::size_t bytes; char32_t value; std::size_t length; };
    for(auto const& item:{
        GlyphCase{"A",1,U'A',1},
        GlyphCase{"\xce\xb1",2,0x03b1,2},
        GlyphCase{"\xe3\x83\xbb",3,0x30fb,3},
        GlyphCase{"\xef\xbd\x9c",3,0xff5c,3},
        GlyphCase{"\xf0\x9f\x98\x80",4,0x1f600,4}}){
        Utf8Codepoint decoded{};
        auto const* bytes=reinterpret_cast<const unsigned char*>(item.text);
        check(decodeUtf8(bytes,item.bytes,decoded),"UTF-8 codepoint decoded");
        check(decoded.value==item.value&&decoded.length==item.length,
              "UTF-8 codepoint value and length");
    }
    check(validSeparator(""),"empty separator accepted");
    check(validSeparator(" | "),"ASCII separator accepted");
    check(validSeparator("\xe3\x83\xbb"),"Japanese separator accepted");
    check(validSeparator(std::string(16,'x')),"16-byte separator accepted");
    check(!validSeparator(std::string(17,'x')),"17-byte separator rejected");
    std::string fiveJapanese;
    for(int i=0;i<5;++i)fiveJapanese+="\xe3\x83\xbb";
    check(validSeparator(fiveJapanese),"15-byte Japanese separator accepted");
    check(!validSeparator(fiveJapanese+"\xe3\x83\xbb"),"18-byte Japanese separator rejected");
    check(!validSeparator(std::string("\xe3\x83",2)),"truncated UTF-8 rejected");
    check(!validSeparator(std::string("\xc0\xaf",2)),"overlong UTF-8 rejected");
    check(!validSeparator(std::string("\xed\xa0\x80",3)),"surrogate rejected");
    check(!validSeparator(std::string("a\0b",3)),"embedded NUL rejected");

    std::filesystem::path const root=std::filesystem::temp_directory_path()/(
        "PraxisTabTpsStorageTests-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    struct RootCleanup {
        std::filesystem::path path;
        ~RootCleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}
    } cleanup{root};
    check(std::filesystem::create_directory(root),"isolated storage fixture");
    auto const destination=root/"tabtps-display-v2.ini";
    writeBytes(destination,"original\n");
    check(writeDisplaySettings(destination,"updated\n")==DisplayStorageResult::Saved,
        "atomic storage save succeeds");
    check(readBytes(destination)=="updated\n","successful save replaces exact bytes");

    DisplayStorageHooks writeFailure{};writeFailure.write=&failWrite;
    check(writeDisplaySettings(destination,"partial\n",&writeFailure)==DisplayStorageResult::WriteFailed,
        "injected write/close failure is reported");
    check(readBytes(destination)=="updated\n","write failure preserves previous settings");

    DisplayStorageHooks replaceFailure{};replaceFailure.replace=&failReplace;
    check(writeDisplaySettings(destination,"replacement\n",&replaceFailure)==DisplayStorageResult::ReplaceFailed,
        "injected replacement failure is reported");
    check(readBytes(destination)=="updated\n","replacement failure preserves previous settings");

    HANDLE locked=CreateFileW(destination.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(locked!=INVALID_HANDLE_VALUE,"real replace-blocking file lock acquired");
    if(locked!=INVALID_HANDLE_VALUE) {
        auto const result=writeDisplaySettings(destination,"locked\n");
        CloseHandle(locked);
        check(result==DisplayStorageResult::ReplaceFailed,"real file lock rejects replacement");
        check(readBytes(destination)=="updated\n","locked replacement preserves previous settings");
    }
    bool continuous=true;
    for(unsigned i=0;i<20;++i) {
        auto const expected="revision-"+std::to_string(i)+"\n";
        if(writeDisplaySettings(destination,expected)!=DisplayStorageResult::Saved||
            readBytes(destination)!=expected)continuous=false;
    }
    check(continuous,"twenty consecutive saves retain the latest complete revision");
    bool noPending=true;
    for(auto const& entry:std::filesystem::directory_iterator(root))
        if(entry.path().filename().string().find(".pending-")!=std::string::npos)noPending=false;
    check(noPending,"failed and successful saves clean temporary files");

    std::cout<<"TabTPS display-policy acceptance checks: "<<n<<" PASS\n";
}
