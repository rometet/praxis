#include "runtime/LegacyOreUiService.h"
#include "runtime/ConfigStorage.h"
#include <Windows.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <thread>

using namespace praxis::companion;
namespace {
unsigned checks{};
unsigned failures{};
std::filesystem::path root;

void check(bool ok,char const* name) {
    ++checks;
    if(!ok) {++failures;std::cerr<<"FAIL: "<<name<<'\n';}
}
void require(bool ok,char const* name) {
    check(ok,name);
    if(!ok)throw std::runtime_error(name);
}
template<typename Predicate>
bool waitFor(Predicate&& predicate,std::chrono::milliseconds timeout=std::chrono::seconds(10)) {
    auto const deadline=std::chrono::steady_clock::now()+timeout;
    while(!predicate()) {
        if(std::chrono::steady_clock::now()>=deadline)return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
}
void writeBytes(std::filesystem::path const& path,std::string const& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    out.close();
    if(!out)throw std::runtime_error("fixture write failed");
}
std::string readBytes(std::filesystem::path const& path) {
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
} // namespace

int main() {
    try {
        root=std::filesystem::temp_directory_path()/("PraxisLegacyOreUiTests-"+
            std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
        require(std::filesystem::create_directory(root),"isolated temporary fixture");
        auto const bundle=root/"hbui"/"index.js";
        std::string original="synthetic-prefix;";
        for(auto const& edit:legacyOreUiEdits)original+=edit.first;
        original+=";synthetic-suffix";
        auto patched=original;
        require(transformLegacyOreUi(patched,true),"synthetic bundle transforms");
        LegacyOreUiBundleIdentity identity{oreUiDigest(original),oreUiDigest(patched)};
        require(identity.originalSha256.size()==64&&identity.patchedSha256.size()==64&&
            identity.originalSha256!=identity.patchedSha256,"synthetic bundle identities");

        writeBytes(bundle,original);
        check(inspectLegacyOreUiFile(bundle,identity).state==LegacyOreUiFileState::Original,
            "original hash identified");
        std::string error;
        check(syncLegacyOreUiFile(bundle,true,identity,&error)==LegacyOreUiApplyResult::Applied,
            "original to patched atomic apply");
        check(readBytes(bundle)==patched&&inspectLegacyOreUiFile(bundle,identity).state==LegacyOreUiFileState::Patched,
            "patched bytes and hash verified");
        check(syncLegacyOreUiFile(bundle,true,identity,&error)==LegacyOreUiApplyResult::AlreadyInRequestedState,
            "already patched is idempotent");
        check(syncLegacyOreUiFile(bundle,false,identity,&error)==LegacyOreUiApplyResult::Applied&&readBytes(bundle)==original,
            "patched to original atomic restore");

        writeBytes(bundle,"unknown-content");
        check(syncLegacyOreUiFile(bundle,true,identity,&error)==LegacyOreUiApplyResult::Unsupported&&
            readBytes(bundle)=="unknown-content","unknown content refused without overwrite");
        writeBytes(bundle,original);
        auto wrongIdentity=identity;
        wrongIdentity.patchedSha256=std::string(64,'0');
        check(syncLegacyOreUiFile(bundle,true,wrongIdentity,&error)==LegacyOreUiApplyResult::Unsupported&&
            readBytes(bundle)==original,"target hash mismatch refused before replacement");

        writeBytes(bundle,original);
        require(SetFileAttributesW(bundle.c_str(),FILE_ATTRIBUTE_READONLY)!=0,"read-only fixture attribute");
        auto const readOnlyResult=syncLegacyOreUiFile(bundle,true,identity,&error);
        (void)SetFileAttributesW(bundle.c_str(),FILE_ATTRIBUTE_NORMAL);
        check(readOnlyResult==LegacyOreUiApplyResult::IoError&&readBytes(bundle)==original,
            "read-only bundle refused without overwrite");

        writeBytes(bundle,original);
        HANDLE locked=CreateFileW(bundle.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,
            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        require(locked!=INVALID_HANDLE_VALUE,"replace-blocking fixture handle");
        auto const lockedResult=syncLegacyOreUiFile(bundle,true,identity,&error);
        CloseHandle(locked);
        check(lockedResult==LegacyOreUiApplyResult::IoError&&readBytes(bundle)==original,
            "replace sharing failure preserves original and cleans temporary file");

        auto const missing=root/"missing"/"index.js";
        check(syncLegacyOreUiFile(missing,true,identity,&error)==LegacyOreUiApplyResult::IoError&&
            !std::filesystem::exists(missing),"missing bundle is not created");
        check(inspectLegacyOreUiFile(missing,identity).state==LegacyOreUiFileState::Missing,"confirmed missing");
        check(inspectLegacyOreUiFile(root/L"bad*name",identity).state==LegacyOreUiFileState::ReadError,"invalid path is not missing");
        legacyOreAfterReplace=[] {throw std::runtime_error("verification");};
        check(syncLegacyOreUiFile(bundle,true,identity,&error)==LegacyOreUiApplyResult::ReplacedUnverified
            &&readBytes(bundle)==patched,"post-rename exception preserves replacement outcome");
        legacyOreAfterReplace=nullptr;
        auto const large=root/"large.js";
        writeBytes(large,std::string(3000001,'x'));
        check(inspectLegacyOreUiFile(large,identity).state==LegacyOreUiFileState::TooLarge&&
            std::filesystem::file_size(large)==3000001,"oversized bundle refused");

        // The production service and production config queue run together, but
        // every path and hash belongs to this synthetic temporary fixture.
        writeBytes(bundle,original);
        auto const configFile=root/"service"/"config.json";
        std::filesystem::create_directories(configFile.parent_path());
        RuntimeConfig config;
        require(startConfigStorage(configFile),"service test config worker start");
        require(startLegacyOreUiService(configFile,bundle,false,identity),"service start");
        check(waitFor([&]{auto const s=legacyOreUiStatus();return s.phase==LegacyOreUiApplyPhase::Applied&&
            s.actual==LegacyOreUiFileState::Original;}),"initial original state inspected");

        requestLegacyOreUiApplication(true,101,false);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        check(legacyOreUiStatus().phase==LegacyOreUiApplyPhase::WaitingForConfigSave&&readBytes(bundle)==original,
            "unqueued config save leaves HBUI untouched while retry is pending");

        // A directory at the destination forces the real config writer to fail.
        require(std::filesystem::create_directory(configFile),"config save failure fixture");
        require(queueConfigSave(config,configFile,{}, {},101),"revisioned config save admitted");
        notifyLegacyOreUiConfigSave(101,true);
        check(waitFor([&]{return configSaveState(configFile,101)==ConfigSaveState::Failed;}),
            "config disk failure observed");
        check(readBytes(bundle)==original&&legacyOreUiStatus().phase==LegacyOreUiApplyPhase::WaitingForConfigSave,
            "failed config save never applies HBUI and remains retryable");
        require(std::filesystem::remove(configFile),"config failure fixture removed");
        check(waitFor([&]{auto const s=legacyOreUiStatus();return configSaveState(configFile,101)==ConfigSaveState::Saved&&
            s.phase==LegacyOreUiApplyPhase::Applied&&s.actual==LegacyOreUiFileState::Patched;}),
            "background config retry gates successful HBUI apply");
        check(readBytes(bundle)==patched&&legacyOreUiStatus().restartPending,
            "service applies exact patched bytes only after disk save");
        check(std::filesystem::is_regular_file(configFile)&&std::filesystem::file_size(configFile)>0,
            "config destination exists before HBUI completion");
        auto const record=readBytes(legacyOreUiRecoveryRecordPath());
        check(record.find(identity.originalSha256)!=std::string::npos&&
            record.find(identity.patchedSha256)!=std::string::npos&&
            record.find("revision=101")!=std::string::npos,
            "recovery record contains injected identities and revision");
        check(stopLegacyOreUiService()&&readBytes(bundle)==original&&!legacyOreUiStatus().restoreFailed,
            "service stop restores verified original");
        check(stopConfigStorage(),"service test config worker drains");

        auto const recordPath=legacyOreUiRecoveryRecordPath();
        std::filesystem::remove(recordPath);
        std::filesystem::create_directory(recordPath);
        require(startLegacyOreUiService(configFile,bundle,true,identity),"record failure start");
        check(waitFor([]{return legacyOreUiStatus().phase==LegacyOreUiApplyPhase::Failed;})
            &&readBytes(bundle)==original,"missing recovery record blocks apply");
        check(legacyOreUiStatus().recoveryRecordFailed,"record failure reported independently");
        check(stopLegacyOreUiService(),"unchanged original confirmed");
        writeBytes(bundle,patched);
        require(startLegacyOreUiService(configFile,bundle,true,identity),"restore without writable record");
        check(stopLegacyOreUiService()&&readBytes(bundle)==original&&legacyOreUiStatus().recoveryRecordFailed,
            "record failure does not prevent verified restoration");
        std::filesystem::remove(recordPath);
        legacyOreBeforeInspect=[] {throw std::runtime_error("inspect");};
        require(startLegacyOreUiService(configFile,bundle,true,identity),"exception fixture start");
        check(waitFor([]{return legacyOreUiStatus().phase==LegacyOreUiApplyPhase::Failed;}),"request exception caught");
        check(!stopLegacyOreUiService()&&legacyOreUiStatus().restoreFailed,"restore exception caught");
        legacyOreBeforeInspect=nullptr;
        legacyOreAfterReplace=[] {throw std::runtime_error("verification");};
        require(startLegacyOreUiService(configFile,bundle,true,identity),"failed verification start");
        check(waitFor([]{auto s=legacyOreUiStatus();return s.phase==LegacyOreUiApplyPhase::Failed
            &&s.actual==LegacyOreUiFileState::Patched&&s.message.find("置換後")!=std::string::npos;}),
            "worker distinguishes completed replacement from preflight failure");
        legacyOreAfterReplace=nullptr;
        check(stopLegacyOreUiService()&&readBytes(bundle)==original,"unverified replacement can be restored");
        legacyOreBeforeInspect=[] {
            static unsigned inspections{};
            if(++inspections==4)writeBytes(root/"hbui"/"index.js","changed before final restore check");
        };
        require(startLegacyOreUiService(configFile,bundle,false,identity),"restore recheck fixture");
        require(waitFor([]{return legacyOreUiStatus().phase==LegacyOreUiApplyPhase::Applied;}),"original verified before stop");
        check(!stopLegacyOreUiService()&&legacyOreUiStatus().restoreFailed,"unexpected final state fails stop");
        legacyOreBeforeInspect=nullptr;
        writeBytes(bundle,"unknown-service-content");
        require(startLegacyOreUiService(configFile,bundle,true,identity),"unknown-content service start");
        check(waitFor([&]{return legacyOreUiStatus().phase==LegacyOreUiApplyPhase::Failed;})&&
            readBytes(bundle)=="unknown-service-content","service refuses unknown content");
        check(!stopLegacyOreUiService()&&legacyOreUiStatus().restoreFailed&&
            readBytes(bundle)=="unknown-service-content","unknown restore failure is explicit and non-destructive");
    } catch(std::exception const& error) {
        ++failures;
        std::cerr<<"FATAL: "<<error.what()<<'\n';
    } catch (...) {
        ++failures;
        std::cerr<<"FATAL: unknown test exception\n";
    }
    (void)stopLegacyOreUiService();
    (void)stopConfigStorage();
    if(!root.empty()) {std::error_code ec;std::filesystem::remove_all(root,ec);}
    std::cout<<"LegacyOreUi patch/service temporary-fixture tests: "<<checks<<" checks "
        <<(failures?"FAIL":"PASS")<<'\n';
    return failures?1:0;
}
