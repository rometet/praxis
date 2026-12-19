#include "runtime/LegacyOreUiService.h"
#include "runtime/ConfigStorage.h"
#include <Windows.h>
#include <chrono>
#include <condition_variable>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <thread>
#include <utility>
namespace praxis::companion {
namespace {
struct Request {
    bool requested{};
    std::uint64_t revision{};
    bool saveQueued{true};
};
struct State {
    std::filesystem::path configFile;
    std::filesystem::path bundleFile;
    std::filesystem::path recordFile;
    LegacyOreUiBundleIdentity identity;
    Request request;
    LegacyOreUiStatusSnapshot status;
    std::uint64_t generation{};
    std::uint64_t handled{};
    bool running{};
    bool stopping{};
};
// Process-lifetime storage avoids CRT module-detach hazards if a native detour
// pins this DLL after disable(), matching ConfigStorage's ownership model.
State& state=*new State;
std::mutex& mutex=*new std::mutex;
std::condition_variable& changed=*new std::condition_variable;
std::thread& worker=*new std::thread;
std::atomic<std::uint64_t> recordSequence{};

char const* phaseName(LegacyOreUiApplyPhase phase) {
    switch(phase) {
    case LegacyOreUiApplyPhase::Disabled:return "disabled";
    case LegacyOreUiApplyPhase::Inspecting:return "inspecting";
    case LegacyOreUiApplyPhase::WaitingForConfigSave:return "waiting_for_config_save";
    case LegacyOreUiApplyPhase::Applying:return "applying";
    case LegacyOreUiApplyPhase::Applied:return "applied";
    case LegacyOreUiApplyPhase::Failed:return "failed";
    }
    return "unknown";
}
bool writeRecoveryRecord(std::filesystem::path const& path,LegacyOreUiStatusSnapshot const& status,
    LegacyOreUiBundleIdentity const& identity) {
    try {
        if(path.empty())return false;
        std::filesystem::create_directories(path.parent_path());
        auto temporary=path;
        temporary+=L".pending-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++recordSequence);
        struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove(path,ec);}} cleanup{temporary};
        std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
        out<<"version=1\n"
           <<"target="<<std::quoted(status.bundlePath.string())<<"\n"
           <<"original_sha256="<<identity.originalSha256<<"\n"
           <<"patched_sha256="<<identity.patchedSha256<<"\n"
           <<"requested="<<(status.requested?1:0)<<"\n"
           <<"revision="<<status.revision<<"\n"
           <<"phase="<<phaseName(status.phase)<<"\n"
           <<"actual_state="<<static_cast<int>(status.actual)<<"\n"
           <<"actual_sha256="<<status.actualSha256<<"\n"
           <<"message="<<std::quoted(status.message)<<"\n";
        out.flush();out.close();
        if(!out)return false;
        return MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    } catch (...) {return false;}
}
bool publishRecord() noexcept {
    try {
        std::filesystem::path path;
        LegacyOreUiStatusSnapshot status;
        LegacyOreUiBundleIdentity identity;
        std::uint64_t generation;
        {
            std::lock_guard lock(mutex);
            generation=state.generation;
            path=state.recordFile;status=state.status;identity=state.identity;
        }
        if(writeRecoveryRecord(path,status,identity))return true;
        std::lock_guard lock(mutex);
        if(generation==state.generation) {
            state.status.recoveryRecordFailed=true;
            state.status.message+=" 復元記録を書き込めませんでした。";
        }
    } catch (...) {
        // Even a failure copying the record must not prevent restoration.
        try {std::lock_guard lock(mutex);state.status.recoveryRecordFailed=true;}catch (...) {}
    }
    return false;
}
LegacyOreUiFileSnapshot inspectBundle() {
#ifdef PRAXIS_CONFIG_STORAGE_TEST
    if(legacyOreBeforeInspect)legacyOreBeforeInspect();
#endif
    std::filesystem::path path;
    LegacyOreUiBundleIdentity identity;
    {
        std::lock_guard lock(mutex);
        path=state.bundleFile;identity=state.identity;
    }
    return inspectLegacyOreUiFile(path,identity);
}
void publishInspection(LegacyOreUiFileSnapshot const& inspection) {
    std::lock_guard lock(mutex);
    state.status.actual=inspection.state;
    state.status.actualSha256=inspection.sha256;
}
bool cancelled(std::uint64_t generation) {
    std::lock_guard lock(mutex);
    return state.stopping||state.generation!=generation;
}
void failRequest(std::uint64_t generation,std::string const& message) {
    {
        std::lock_guard lock(mutex);
        if(state.generation!=generation||state.stopping)return;
        state.status.phase=LegacyOreUiApplyPhase::Failed;
        state.status.applying=false;
        state.status.message=message;
    }
    publishRecord();
}
void processRequest(Request const& request,std::uint64_t generation) {
    {
        std::lock_guard lock(mutex);
        if(state.stopping||state.generation!=generation)return;
        state.status.applying=true;
        state.status.recoveryRecordFailed=false;
        state.status.phase=request.revision
            ?LegacyOreUiApplyPhase::WaitingForConfigSave:LegacyOreUiApplyPhase::Inspecting;
        state.status.message=request.revision
            ?"設定のディスク保存完了を待っています。HBUIはまだ変更していません。"
            :"HBUIの実ファイル状態を検査しています。";
    }
    publishRecord();
    publishInspection(inspectBundle());
    if(request.revision) {
        std::filesystem::path configFile;
        {
            std::lock_guard lock(mutex);
            configFile=state.configFile;
        }
        unsigned unknownPolls{};
        for(;;) {
            if(cancelled(generation))return;
            auto const save=configSaveState(configFile,request.revision);
            if(save==ConfigSaveState::Saved)break;
            if(save==ConfigSaveState::Superseded)return;
            if(request.saveQueued&&save==ConfigSaveState::Unknown&&++unknownPolls>=100) {
                failRequest(generation,"設定保存状態を確認できないため、HBUIを変更していません。");
                return;
            }
            {
                std::lock_guard lock(mutex);
                if(state.stopping||state.generation!=generation)return;
                state.status.phase=LegacyOreUiApplyPhase::WaitingForConfigSave;
                state.status.applying=true;
                state.status.message=save==ConfigSaveState::Failed
                    ?"設定保存に失敗しました。ストレージの再試行を待っています。HBUIは変更していません。"
                    :(!request.saveQueued
                        ?"設定保存のキュー追加を再試行しています。HBUIは変更していません。"
                        :"設定のディスク保存完了を待っています。HBUIはまだ変更していません。");
            }
            std::unique_lock lock(mutex);
            changed.wait_for(lock,std::chrono::milliseconds(100));
        }
    }
    if(cancelled(generation))return;
    auto const current=inspectBundle();
    publishInspection(current);
    auto const desired=request.requested?LegacyOreUiFileState::Patched:LegacyOreUiFileState::Original;
    auto const source=request.requested?LegacyOreUiFileState::Original:LegacyOreUiFileState::Patched;
    if(current.state==desired) {
        {
            std::lock_guard lock(mutex);
            if(state.generation!=generation||state.stopping)return;
            state.status.phase=LegacyOreUiApplyPhase::Applied;
            state.status.applying=false;
            state.status.restartPending=false;
            state.status.message="HBUIの実ファイルは要求状態と一致しています。";
        }
        publishRecord();
        return;
    }
    if(current.state!=source) {
        failRequest(generation,"不明・欠落・読込不能なHBUIのため、ファイルを変更していません。: "+current.error);
        return;
    }
    {
        std::lock_guard lock(mutex);
        if(state.generation!=generation||state.stopping)return;
        state.status.phase=LegacyOreUiApplyPhase::Applying;
        state.status.applying=true;
        state.status.message="設定保存を確認しました。HBUIをアトミックに更新しています。";
    }
    // A crash after this record leaves enough identity information to inspect
    // and recover the exact original/patch pair on the next start.
    if(!publishRecord()) {
        failRequest(generation,"復元記録を作成できないためHBUIの変更を中止しました。");
        return;
    }
    if(cancelled(generation))return;
    std::string error;
    std::filesystem::path bundle;
    LegacyOreUiBundleIdentity identity;
    {
        std::lock_guard lock(mutex);
        bundle=state.bundleFile;identity=state.identity;
    }
    auto const result=syncLegacyOreUiFile(bundle,request.requested,identity,&error);
    auto const after=inspectBundle();
    {
        std::lock_guard lock(mutex);
        if(state.generation!=generation||state.stopping)return;
        state.status.actual=after.state;
        state.status.actualSha256=after.sha256;
        state.status.applying=false;
        if(result==LegacyOreUiApplyResult::ReplacedUnverified||
            (result==LegacyOreUiApplyResult::Applied&&after.state!=desired)) {
            state.status.phase=LegacyOreUiApplyPhase::Failed;
            state.status.restartPending=true;
            state.status.message="HBUI置換後の検証に失敗しました。実ファイルを確認してください。 "+error+after.error;
        } else if(result==LegacyOreUiApplyResult::Applied) {
            state.status.phase=LegacyOreUiApplyPhase::Applied;
            state.status.restartPending=true;
            state.status.message="HBUIを更新しました。Minecraftの再起動で反映されます。";
        } else if(result==LegacyOreUiApplyResult::AlreadyInRequestedState&&after.state==desired) {
            state.status.phase=LegacyOreUiApplyPhase::Applied;
            state.status.restartPending=false;
            state.status.message="HBUIの実ファイルは要求状態と一致しています。";
        } else {
            state.status.phase=LegacyOreUiApplyPhase::Failed;
            state.status.message="HBUIの適用に失敗しました。実ファイルを確認してください。: "+error;
        }
    }
    publishRecord();
}
void restoreOriginal() {
    auto const current=inspectBundle();
    publishInspection(current);
    bool ok=true;
    std::string message;
    if(current.state==LegacyOreUiFileState::Patched) {
        {
            std::lock_guard lock(mutex);
            state.status.phase=LegacyOreUiApplyPhase::Applying;
            state.status.applying=true;
            state.status.message="Praxis無効化のため、検証済みの元のHBUIへ復元しています。";
        }
        bool const recorded=publishRecord();
        std::string error;
        std::filesystem::path bundle;
        LegacyOreUiBundleIdentity identity;
        {
            std::lock_guard lock(mutex);
            bundle=state.bundleFile;identity=state.identity;
        }
        auto const result=syncLegacyOreUiFile(bundle,false,identity,&error);
        ok=result==LegacyOreUiApplyResult::Applied||result==LegacyOreUiApplyResult::AlreadyInRequestedState;
        message=ok?"元のHBUIへ復元しました。":
            (result==LegacyOreUiApplyResult::ReplacedUnverified?"HBUI復元置換後の検証に失敗しました。":"HBUIの復元に失敗しました。")+error;
        if(!recorded)message+=" 復元開始時の記録に失敗しました。";
    } else if(current.state==LegacyOreUiFileState::Original||current.state==LegacyOreUiFileState::Missing) {
        message="復元対象のHBUI変更は残っていません。";
    } else {
        ok=false;
        message="不明・読込不能なHBUIのため自動復元できません。復元記録を確認してください。: "+current.error;
    }
    auto const after=inspectBundle();
    if(ok&&after.state!=(current.state==LegacyOreUiFileState::Missing
        ?LegacyOreUiFileState::Missing:LegacyOreUiFileState::Original)) {
        ok=false;
        message="HBUI復元の最終確認に失敗しました。 "+after.error;
    }
    {
        std::lock_guard lock(mutex);
        state.status.actual=after.state;
        state.status.actualSha256=after.sha256;
        state.status.applying=false;
        state.status.restartPending=false;
        state.status.restoreFailed=!ok;
        state.status.phase=ok?LegacyOreUiApplyPhase::Disabled:LegacyOreUiApplyPhase::Failed;
        state.status.message=message;
    }
    publishRecord();
}
void workerFailure(bool stopping,std::uint64_t generation=0) noexcept {
    try {
        std::lock_guard lock(mutex);
        if(!stopping&&generation!=state.generation)return;
        state.status.restoreFailed=stopping;
        state.status.applying=false;
        state.status.actual=LegacyOreUiFileState::Unknown;
        state.status.actualSha256.clear();
        state.status.phase=LegacyOreUiApplyPhase::Failed;
        state.status.message.clear();
        state.status.message=stopping?"HBUI復元中に例外が発生しました。":"HBUI処理中に例外が発生しました。実ファイルを確認してください。";
    } catch (...) {}
    publishRecord();
}
void run() noexcept {
    try {
        std::unique_lock lock(mutex);
        for(;;) {
            changed.wait(lock,[]{return state.stopping||state.generation!=state.handled;});
            if(state.stopping)break;
            auto const request=state.request;
            auto const generation=state.generation;
            state.handled=generation;
            lock.unlock();
            try {processRequest(request,generation);}
            catch (...) {workerFailure(false,generation);}
            lock.lock();
        }
    } catch (...) {workerFailure(true);}
    try {restoreOriginal();}
    catch (...) {workerFailure(true);}
    try {
        std::lock_guard lock(mutex);
        state.running=false;
        changed.notify_all();
    } catch (...) {workerFailure(true);}
}
} // namespace

bool startLegacyOreUiService(std::filesystem::path const& configFile,
    std::filesystem::path const& bundlePath,bool requested,
    LegacyOreUiBundleIdentity const& identity) {
    std::unique_lock lock(mutex);
    try {
        if(worker.joinable())return state.running&&!state.stopping;
        if(configFile.empty()||bundlePath.empty())return false;
        state.configFile=std::filesystem::absolute(configFile);
        state.bundleFile=std::filesystem::absolute(bundlePath);
        state.recordFile=state.configFile.parent_path()/"legacy-ore-ui-recovery.txt";
        state.identity=identity;
        state.request={requested,0,true};
        state.status={};
        state.status.requested=requested;
        state.status.applying=true;
        state.status.phase=LegacyOreUiApplyPhase::Inspecting;
        state.status.bundlePath=state.bundleFile;
        state.status.recoveryRecordPath=state.recordFile;
        state.status.message="HBUIの実ファイル状態を検査しています。";
        state.generation=1;state.handled=0;
        state.running=true;state.stopping=false;
        worker=std::thread(run);
        changed.notify_all();
        return true;
    } catch (...) {
        state.running=false;state.stopping=true;
        return false;
    }
}
void requestLegacyOreUiApplication(bool requested,std::uint64_t configRevision,bool configSaveQueued) {
    {
        std::lock_guard lock(mutex);
        if(!state.running||state.stopping)return;
        state.request={requested,configRevision,configSaveQueued};
        ++state.generation;
        state.status.requested=requested;
        state.status.revision=configRevision;
        state.status.applying=true;
        state.status.restartPending=false;
        state.status.phase=configRevision
            ?LegacyOreUiApplyPhase::WaitingForConfigSave:LegacyOreUiApplyPhase::Inspecting;
        state.status.message="新しいHBUI要求を受け付けました。";
    }
    changed.notify_all();
}
void notifyLegacyOreUiConfigSave(std::uint64_t configRevision,bool configSaveQueued) {
    {
        std::lock_guard lock(mutex);
        if(!state.running||state.stopping||!configRevision||!state.request.revision)return;
        if(state.status.phase!=LegacyOreUiApplyPhase::WaitingForConfigSave
            &&state.status.phase!=LegacyOreUiApplyPhase::Failed)return;
        if(state.status.phase==LegacyOreUiApplyPhase::WaitingForConfigSave
            &&state.request.revision==configRevision
            &&state.request.saveQueued==configSaveQueued)return;
        state.request.revision=configRevision;
        state.request.saveQueued=configSaveQueued;
        ++state.generation;
        state.status.revision=configRevision;
        state.status.applying=true;
        state.status.restartPending=false;
        state.status.phase=LegacyOreUiApplyPhase::WaitingForConfigSave;
        state.status.message=configSaveQueued
            ?"新しい設定revisionのディスク保存完了を待っています。"
            :"設定保存のキュー追加を再試行しています。HBUIは変更していません。";
    }
    changed.notify_all();
}
LegacyOreUiStatusSnapshot legacyOreUiStatus() {
    std::lock_guard lock(mutex);
    return state.status;
}
bool stopLegacyOreUiService() noexcept {
    try {
        {
            std::lock_guard lock(mutex);
            if(!worker.joinable())return !state.status.restoreFailed;
            state.stopping=true;
            ++state.generation;
            changed.notify_all();
        }
        if(worker.joinable())worker.join();
        std::lock_guard lock(mutex);
        return !state.status.restoreFailed;
    } catch (...) {return false;}
}
std::filesystem::path legacyOreUiRecoveryRecordPath() {
    std::lock_guard lock(mutex);
    return state.recordFile;
}
} // namespace praxis::companion
