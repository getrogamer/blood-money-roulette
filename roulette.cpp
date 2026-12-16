#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d9.h>
#include <d3dx9core.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>
#include "MinHook.h"
#include "rules.hpp"
#include "names.hpp"
#include "weapon_type.hpp"
#include "actor_identity.hpp"
#include "disguise_identity.hpp"
#include "accident_type.hpp"
#include "weapon_pool.hpp"
#include "early_combat.hpp"
#include "native_damage.hpp"
#include "projectile_evidence.hpp"
#include "opera_damage.hpp"
#include "evidence_settlement.hpp"
#include "group_requirements.hpp"
#include "roguelike_state.hpp"
#include "roguelike_native.hpp"
#include "inventory_availability.hpp"
#include "sa_status.hpp"
#include "hud_layout.hpp"
#include "welcome.hpp"
#include "startup_status.hpp"

// Runtime integration for the Steam x86 build. All entry points are signature checked.
using U = uintptr_t;
using RefToPtr = void* (__cdecl*)(uint32_t);
using Method = void (__thiscall*)(void*);
using SceneFn = void (__thiscall*)(void*,const char*);
using KillFn = void (__thiscall*)(void*,uint32_t,uint32_t);
using FailFn = void (__thiscall*)(void*,const char*);
using SaveLoadFn = void (__thiscall*)(void*,void*,bool);
using SpecialRatingFn = int (__thiscall*)(void*,void*);
static HMODULE selfModule;
static CRITICAL_SECTION guard;
struct Lock { Lock(){EnterCriticalSection(&guard);} ~Lock(){LeaveCriticalSection(&guard);} };
static FILE* logFile;
static U gameDataGlobal, engineDbGlobal, engineClockGlobal;
static RefToPtr resolveRef;
static Method origFrame, origComplete;
static SceneFn origScene;
static KillFn origKill;
static roulette_native::CharacterKilledMethod origDeath;
static roulette_native::EarlyCombatDeathMethod origEarlyCombat;
static roulette_native::BulletDamageMethod origBulletDamage;
static roulette_native::BulletDamageMethod origOtherDamage;
static roulette_native::BulletDamageMethod origWeaponImpact;
static roulette_native::OperaDamageMethod origOperaDamage;
static bool operaHookAttempted=false;
static void EnsureOperaDamageHook();
static SaveLoadFn origSaveLoad;
static SpecialRatingFn origSpecialRating;
static FailFn failMission, origFail;
static std::wstring modDir;
static std::atomic<bool> showOverlay{true}, rerollRequested{false}, rogueRequested{false};
static std::string scene, lastMission, statusLine="Start a fresh mission. Normal mode: bring your Silverballer.";
static std::string failureText, currentOutfit="Waiting for mission";
static U activeLevel=0, activePlayer=0;
static bool ready=false, failed=false, failInvoked=false, locked=false;
static bool showWelcome=true;
static bool welcomeDisabled=false;
static std::string welcomeSaveError;
static bool completionPending=false;
static unsigned setupFrames=0;
static std::mt19937 randomEngine;
static roulette_rogue::RunState rogueRun;
static std::string rogueMessage="Ctrl+F9: start a roguelike run";
static std::string saMessage="Silent Assassin: waiting for mission";
static DWORD saColor=0xFFB8C4D4;
static bool nativeCompletionBusy=false, finalRatingKnown=false, finalSilentAssassin=false;
static bool completionFinished=false;
static bool nextMissionPending=false;
static DWORD nextMissionAt=0;
static bool missionQueueSubmitted=false, mainMissionQueued=false, queueDispatchBusy=false;
static DWORD missionQueueStartedAt=0;
static uint64_t sceneEpoch=0;
static void ProcessRogueControls();
static void CompleteVerifiedMission(void* level);

static void Log(const char* format,...) {
    Lock lock;
    if(!logFile) return;
    SYSTEMTIME st; GetLocalTime(&st);
    fprintf(logFile,"[%02d:%02d:%02d.%03d] ",st.wHour,st.wMinute,st.wSecond,st.wMilliseconds);
    va_list args; va_start(args,format); vfprintf(logFile,format,args); va_end(args);
    fputc('\n',logFile); fflush(logFile);
}
static uint32_t LoadBestScore() {
    FILE* file=_wfopen((modDir+L"roguelike-best.txt").c_str(),L"rb");
    if(!file)return 0;
    char buffer[128];
    const size_t count = fread(buffer, 1, sizeof(buffer), file);
    const bool complete = feof(file) && !ferror(file);
    fclose(file);
    return complete ? roulette_rogue::ParseBestScore({buffer, count}) : 0;
}
static void SaveBestScore() {
    const auto temporary=modDir+L"roguelike-best.tmp",destination=modDir+L"roguelike-best.txt";
    FILE* file=_wfopen(temporary.c_str(),L"wb");
    if(!file){Log("SCORE: could not open best-score file");return;}
    const bool wrote=fprintf(file,"%u\n",(unsigned)rogueRun.Best())>0;
    const int closed=fclose(file);
    if(!wrote || closed!=0 || !MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        Log("SCORE: best score could not be saved, Windows error=%lu",GetLastError());
}
static void EndRogueRun(const std::string& reason) {
    if(!rogueRun.Active())return;
    Log("ROGUELIKE END score=%u best=%u reason=%s",(unsigned)rogueRun.Score(),(unsigned)rogueRun.Best(),reason.c_str());
    rogueRun.Fail();nextMissionPending=false;missionQueueSubmitted=false;mainMissionQueued=false;
    rogueMessage="Run ended: "+reason+". Ctrl+F9: retry";
}
static bool Readable(U p,size_t n) {
    if(p<0x10000 || !n || p+n<p) return false;
    MEMORY_BASIC_INFORMATION m{};
    if(!VirtualQuery((void*)p,&m,sizeof(m)) || m.State!=MEM_COMMIT || (m.Protect&(PAGE_GUARD|PAGE_NOACCESS))) return false;
    return p+n<=(U)m.BaseAddress+m.RegionSize;
}
static bool Executable(U p) {
    MEMORY_BASIC_INFORMATION m{};
    return VirtualQuery((void*)p,&m,sizeof(m)) && m.State==MEM_COMMIT && !(m.Protect&PAGE_GUARD) && (m.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY));
}
template<typename T=U> static T Read(U p) { T v{}; if(Readable(p,sizeof(T))) memcpy(&v,(void*)p,sizeof(T)); return v; }
static U VFunc(U obj,unsigned slot) { U table=Read(obj); U fn=Read(table+slot*4); return Executable(fn)?fn:0; }
static std::string TextAt(U p) {
    std::string s;
    for(unsigned i=0;p && i<160;i++) { if(!Readable(p+i,1)) break; char c=Read<char>(p+i); if(!c)break; if((unsigned char)c<32)return {}; s+=c; }
    return s;
}
static std::string ObjectName(U obj) { return TextAt(Read(Read(obj+4)+0x6C)); }
static std::string Lower(std::string s) { for(char& c:s)c=(char)tolower((unsigned char)c); return s; }
static U Resolve(uint32_t ref) { return ref && resolveRef?(U)resolveRef(ref):0; }
static bool CopyRead(U address,void* destination,size_t bytes) {
    if(!Readable(address,bytes))return false;
    memcpy(destination,(void*)address,bytes);return true;
}
static RouletteSA::Stats ReadSAStats() {
    return RouletteSA::ReadStats(RouletteSA::StatsAddress,CopyRead);
}
static void UpdateSilentAssassin(U gd,U level,U player) {
    RouletteSA::LiveInputs live;
    live.difficulty=Readable(gd+0x6664,1)?Read<uint8_t>(gd+0x6664):-1;
    live.witnesses=RouletteSA::ReadLiveWitnesses(level,
        [](U p,uint32_t& value){return CopyRead(p,&value,sizeof(value));},
        [](U p,uint8_t& value){return CopyRead(p,&value,sizeof(value));},Resolve);
    U worn=Read(player+0xFD0),suit=Read(player+0xFD4);
    if(worn&&suit)live.suitLeft=worn==suit?0:1;
    const auto assessment=RouletteSA::AssessLive(ReadSAStats(),live);
    const char* state="CHECKING";saColor=0xFFB8C4D4;
    if(assessment.state==RouletteSA::State::Possible){state="POSSIBLE";saColor=0xFF73E6AA;}
    else if(assessment.state==RouletteSA::State::AtRisk){state="AT RISK";saColor=0xFFFFCC66;}
    else if(assessment.state==RouletteSA::State::Lost){state="LOST";saColor=0xFFFF7777;}
    saMessage=std::string("Silent Assassin: ")+state+" - "+assessment.reason;
}
static U Player() { U gd=Read(gameDataGlobal); return Read(gd+0xA40); }
static bool GameTick(uint32_t& tick) {
    // Engine ticks use 1024 units/second and freeze while the game is paused.
    const U engine=Read(engineClockGlobal);
    if(!engine || !Readable(engine+0x48,4))return false;
    tick=Read<uint32_t>(engine+0x48);return true;
}
static bool Dead(U actor) { U fn=VFunc(actor,247); return fn && ((bool(__thiscall*)(void*))fn)((void*)actor); }
static std::string OutfitKey(U player) {
    U worn=Read(player+0xFD0), suit=Read(player+0xFD4);
    if(worn && worn==suit) return "#suit";
    return RouletteDisguise::Inspect(worn,[](U p){return Read<uint32_t>(p);},TextAt).key;
}
static std::string OutfitLabel(const std::string& key) {
    if(key=="#suit")return "Starting suit";
    if(key.compare(0,15,"#outfit-object:")==0)return "Unknown disguise";
    return key;
}
static std::string WeaponLabel(int type);
static int CanonicalWeapon(int type) { return roulette_pool::CanonicalType(type); }

struct Event { int weapon=-1; std::string outfit; uint32_t weaponRef=0,victimRef=0; };
struct DeathEvent { std::string outfit; uint32_t victimRef=0; };
struct Target {
    U actor=0;
    std::string key,name,outfit;
    int weapon=38;
    roulette::Verdict verdict=roulette::Verdict::Pending;
    bool wasDead=false;
    bool checking=false;
    bool hasDeadTick=false;
    uint32_t firstDeadTick=0;
    bool gangMember=false;
    unsigned gangRule=0;
    roulette::Verdict groupSlotVerdict=roulette::Verdict::Pending;
    std::string groupMatchedDeath;
    bool hasAcceptedEvidence=false;
    roulette::Evidence acceptedEvidence;
};
struct Assignment { std::string outfit; int weapon=38; };
static std::vector<Target> targets;
static std::map<U,Event> killEvents;
static std::map<U,DeathEvent> deathEvents;
static std::map<U,roulette_native::OperaCommit> operaCommits;
static std::map<U,roulette_native::ProjectileCommit> projectileCommits;
struct BulletContext {
    U actor=0,level=0; uint64_t epoch=0;
    int weapon=-1; uint32_t weaponRef=0;
    bool nestedHit=false;
    BulletContext* parent=nullptr;
};
static thread_local BulletContext* currentBullet=nullptr;
static bool PendingProjectileValid(const roulette_native::ProjectileCommit& proof) {
    float hp=0; U lastWeapon=0;
    uint32_t now=0;const bool nowKnown=GameTick(now);
    const bool hpKnown=roulette_native::DamageRead(proof.actor+0x928u,hp);
    const bool sourceKnown=roulette_native::DamageRead(proof.actor+0x914u,lastWeapon);
    return proof.PendingValid(Dead(proof.actor),hpKnown,hp,sourceKnown,lastWeapon,nowKnown,now);
}
static void CancelPendingProjectile(U actor) {
    for(auto parent=currentBullet;parent;parent=parent->parent)
        if(parent->actor==actor)parent->nestedHit=true;
    const auto shot=projectileCommits.find(actor);
    if(shot!=projectileCommits.end() && !shot->second.deathObserved){
        Log("PROJECTILE CANCEL actor=%p: another damage action",(void*)actor);
        projectileCommits.erase(shot);
    }
}
static void ValidateProjectileCommits() {
    for(auto it=projectileCommits.begin();it!=projectileCommits.end();){
        if(!it->second.Matches(it->first,activeLevel,sceneEpoch) || !PendingProjectileValid(it->second)){
            Log("PROJECTILE COMMIT discarded actor=%p: scene, health or damage source changed",(void*)it->first);
            it=projectileCommits.erase(it);
        }else ++it;
    }
}
static void ValidateOperaCommits() {
    for(auto it=operaCommits.begin();it!=operaCommits.end();){
        const auto& commit=it->second;
        if(commit.epoch!=sceneEpoch || commit.level!=activeLevel ||
           (!commit.deathObserved && !commit.SameDeath(it->first,activeLevel,sceneEpoch,
               roulette_native::ReadOperaSnapshot(commit.script.context)))){
            Log("STAGE COMMIT discarded actor=%p: scene or script state changed",(void*)it->first);
            it=operaCommits.erase(it);
        }else ++it;
    }
}
static std::map<std::string,Assignment> assignments;
static std::vector<std::string> outfits;
static std::vector<roulette_pool::Method> methods;

static bool AllVerified() {
    return !targets.empty() && std::all_of(targets.begin(),targets.end(),[](const Target& t){return t.verdict==roulette::Verdict::Passed;});
}

static std::string WeaponLabel(int type) {
    for(const auto& method:methods)if(method.id==type)return method.label;
    if(type==38)return "Fiber Wire";
    if(type==2)return "Silverballer";
    if(type==roulette_pool::AccidentId)return "Accident";
    return "Weapon type "+std::to_string(type);
}

static void SetFailure(const std::string& text) {
    if(failed)return;
    failed=true; locked=true; failureText=text; statusLine="ROULETTE FAILED";
    EndRogueRun("mission failed");
    Log("FAIL: %s",text.c_str());
}
static bool IsMainScene() { auto s=Lower(scene); return s.find("_main")!=std::string::npos; }
static bool IsFinale() { return Lower(scene).find("m13")!=std::string::npos; }
static bool IsTutorial() { return Lower(scene).find("m00")!=std::string::npos; }
static bool RequestedMissionLoaded() {
    if(!missionQueueSubmitted || !mainMissionQueued)return false;
    const auto state=roulette_native::ReadNativeSceneState();
    const auto loaded=Lower(state.loadedScene);
    return state.known && !state.pending && state.scenePresent &&
        loaded.find("_main")!=std::string::npos &&
        roulette_pool::MissionIndex(loaded)==rogueRun.RequestedMission();
}
static void ProcessRogueControls() {
    Lock lock;
    const DWORD now=GetTickCount();
    if(rogueRequested.exchange(false)){
        if(rogueRun.Active())rogueMessage="Run active. Conditions are locked.";
        else {
            const int mission=rogueRun.Start(randomEngine());
            if(mission>=0){
                showWelcome=false;
                missionQueueSubmitted=false;mainMissionQueued=false;missionQueueStartedAt=now;
                rerollRequested=false;
                rogueMessage="Choosing a random mission...";
                Log("ROGUELIKE START requested=%d best=%u",mission,(unsigned)rogueRun.Best());
            }
        }
    }
    if(nextMissionPending && (int32_t)(now-nextMissionAt)>=0){
        nextMissionPending=false;
        const int mission=rogueRun.Next(randomEngine());
        if(mission>=0){
            missionQueueSubmitted=false;mainMissionQueued=false;missionQueueStartedAt=now;
            Log("ROGUELIKE NEXT requested=%d score=%u",mission,(unsigned)rogueRun.Score());
        }
    }
    if(rogueRun.GetPhase()!=roulette_rogue::Phase::Loading)return;
    if((DWORD)(now-missionQueueStartedAt)>120000){
        EndRogueRun("mission loading timed out");return;
    }
    const char* path=nullptr;
    for(const auto& candidate:roulette_native::NativeRegularMissions)
        if(roulette_pool::MissionIndex(candidate.id)==rogueRun.RequestedMission())path=candidate.mainScene;
    if(missionQueueSubmitted){
        if(mainMissionQueued)return;
        roulette_native::LoadoutDiagnostics diagnostics{};
        queueDispatchBusy=true;
        const auto advance=roulette_native::AdvanceQueuedMission(path,&diagnostics);
        queueDispatchBusy=false;
        if(advance==roulette_native::AdvanceMissionResult::MainQueued){
            mainMissionQueued=true;
            statusLine="Loading mission with your configured Silverballer...";
            rogueMessage="Loading a locked roulette roll...";
            Log("ROGUELIKE LOADOUT type=%d upgrades=%08X,%08X,%08X,%08X hashDwords=%u",diagnostics.selectedType,
                diagnostics.upgrades[0],diagnostics.upgrades[1],diagnostics.upgrades[2],diagnostics.upgrades[3],diagnostics.hashDwordCount);
            Log("ROGUELIKE MAIN QUEUED scene=%s",path);
        } else if(advance!=roulette_native::AdvanceMissionResult::Waiting &&
                  advance!=roulette_native::AdvanceMissionResult::NotReady){
            Log("ROGUELIKE LOADOUT FAILED result=%d reason=%s",(int)advance,diagnostics.failure?diagnostics.failure:"unknown");
            EndRogueRun("equipment preparation failed; see roulette.log");
        }
        return;
    }
    queueDispatchBusy=true;
    const auto result=roulette_native::QueueMission(path);
    queueDispatchBusy=false;
    if(result==roulette_native::QueueMissionResult::Queued){
        missionQueueSubmitted=true;
        // Each new run/mission gets exactly one fresh roll, even for the same map.
        assignments.clear();targets.clear();killEvents.clear();deathEvents.clear();operaCommits.clear();projectileCommits.clear();
        ready=false;activeLevel=0;activePlayer=0;setupFrames=0;rerollRequested=false;
        statusLine="Loading mission equipment...";
        rogueMessage="Preparing Silverballer with equipped upgrades...";
        Log("ROGUELIKE PREPARATION QUEUED for=%s",path);
    } else if(result==roulette_native::QueueMissionResult::ProfileNotReady){
        EndRogueRun("select your profile and difficulty first");
    } else if(result==roulette_native::QueueMissionResult::UnsupportedBuild ||
              result==roulette_native::QueueMissionResult::InvalidMission){
        EndRogueRun("mission loader could not validate this game");
    }
}
static std::string PlayingControls() {
    return "Match weapon AND disguise for each target.";
}
static Assignment NewAssignment() {
    Assignment a;
    a.outfit=outfits.empty()?"#suit":outfits[randomEngine()%outfits.size()];
    std::vector<int> eligible;
    for(const auto& method:methods){
        // Standard equipment includes two poison doses and one mine before upgrades.
        const unsigned limit=method.maxUses;
        unsigned used=0;
        for(const auto& entry:assignments)if(entry.second.weapon==method.id)++used;
        if(!limit || used<limit)eligible.push_back(method.id);
    }
    a.weapon=eligible.empty()?38:eligible[randomEngine()%eligible.size()];
    if(IsTutorial())a.weapon=38;
    if(IsFinale()){a.weapon=2;a.outfit="#suit";}
    return a;
}
static void AddTargets(U gd,U level) {
    unsigned count=Read<unsigned>(gd+8);
    if(!count||count>512)return;
    std::set<U> nativeTargets;
    for(int i=0;i<6;i++){U a=Resolve(Read<uint32_t>(level+0x1BC+i*4));if(a)nativeTargets.insert(a);}
    for(unsigned i=0;i<count;i++){
        U actor=Read(gd+12+i*4);
        if(!Readable(actor,0x908)||!VFunc(actor,247))continue;
        int role=Read<int>(actor+0x900);
        if(role!=3 && !nativeTargets.count(actor) && !IsFinale())continue;
        if(std::any_of(targets.begin(),targets.end(),[&](const Target&t){return t.actor==actor;}))continue;
        auto identity=RouletteActorIdentity::Inspect(actor,Read(engineDbGlobal),i,
            [](U p){return Read<uint32_t>(p);},[](U p){return Read<uint16_t>(p);},TextAt);
        Target t; t.actor=actor;t.key=identity.key;
        t.name=RouletteNames::Target(identity.rawName,scene,(int)targets.size());
        t.gangMember=roulette_pool::MissionIndex(scene)==8 &&
            RouletteNames::TargetToken(identity.rawName).find("boatgangmember")!=std::string::npos;
        if(t.gangMember)t.gangRule=1+(unsigned)std::count_if(targets.begin(),targets.end(),[](const Target& other){return other.gangMember;});
        auto it=assignments.find(t.key);
        if(it==assignments.end())it=assignments.emplace(t.key,NewAssignment()).first;
        t.weapon=it->second.weapon;t.outfit=it->second.outfit;
        Log("TARGET actor=%p key=%s ref=%08X raw=%s name=%s ancestry=%s role=%d weapon=%d outfit=%s",(void*)actor,t.key.c_str(),identity.reference,identity.rawName.c_str(),t.name.c_str(),identity.ancestry.c_str(),role,t.weapon,t.outfit.c_str());
        targets.push_back(std::move(t));
    }
}
static bool Setup(U gd,U level,U player) {
    if(!Readable(player,0xFD8))return false;
    unsigned count=Read<unsigned>(gd+8);if(!count||count>512)return false;
    if(!Read(player+0xFD0)||!Read(player+0xFD4))return false;
    std::set<std::string> available{"#suit"};
    std::set<U> nativeTargets;
    for(int i=0;i<6;i++){U a=Resolve(Read<uint32_t>(level+0x1BC+i*4));if(a)nativeTargets.insert(a);}
    for(unsigned i=0;i<count;i++){
        U actor=Read(gd+12+i*4);
        if(!Readable(actor,0x908)||!VFunc(actor,247))continue;
        int role=Read<int>(actor+0x900);
        // Do not require a unique outfit that is only obtainable by killing its target first.
        if(role==3 || role==6 || nativeTargets.count(actor) || Dead(actor) ||
           !RouletteDisguise::EligibleActor(actor,[](U p){return Read<uint8_t>(p);}))continue;
        U disguise=Resolve(Read<uint32_t>(actor+0x904));
        const auto identity=RouletteDisguise::Inspect(disguise,[](U p){return Read<uint32_t>(p);},TextAt);
        if(identity.known){
            available.insert(identity.key);
            Log("DISGUISE raw=%s label=%s",identity.rawName.c_str(),identity.label.c_str());
        }else if(disguise){
            Log("DISGUISE SKIP object=%p nativeType=%d raw=%s ancestry=%s",(void*)disguise,identity.nativeType,identity.rawName.c_str(),identity.ancestry.c_str());
        }
    }
    outfits.assign(available.begin(),available.end());
    methods=roulette_pool::ForScene(scene);
    if(rogueRun.Active()){
        // Automatic loading skips the loadout screen. Include standard gear
        // only when the fresh player's actual inventory contains it.
        const auto inventory=roulette_native::ReadPlayerInventory(player,resolveRef);
        Log("ROGUELIKE INVENTORY known=%d inspected=%u",inventory.known,(unsigned)inventory.inspected);
        for(int type:inventory.itemTypes)Log("INVENTORY type=%d",type);
        methods.erase(std::remove_if(methods.begin(),methods.end(),[&](const auto& method){
            if(method.source!=roulette_pool::Source::StandardEquipment)return false;
            const bool found=inventory.Has(method.id) || (method.id==2 && inventory.Has(3));
            if(!found)Log("POOL OMIT type=%d: starting inventory did not confirm item",method.id);
            return !found;
        }),methods.end());
    }
    for(const auto& method:methods)Log("POOL type=%d label=%s",method.id,method.label);
    AddTargets(gd,level);
    if(targets.empty())return false;
    ready=true;
    if(rogueRun.GetPhase()==roulette_rogue::Phase::Loading){
        if(rogueRun.MissionStarted(roulette_pool::MissionIndex(scene))){
            missionQueueSubmitted=false;mainMissionQueued=false;
            rogueMessage="Locked run: +1 clear / +5 SA. Restart ends run.";
        }else EndRogueRun("unexpected mission");
    }
    statusLine=PlayingControls();
    Log("SPIN scene=%s targets=%u outfits=%u methods=%u",scene.c_str(),(unsigned)targets.size(),(unsigned)outfits.size(),(unsigned)methods.size());
    return true;
}
static roulette::Evidence TargetEvidence(const Target& t) {
    if(t.hasAcceptedEvidence)return t.acceptedEvidence;
    const auto event=killEvents.find(t.actor);
    const auto death=deathEvents.find(t.actor);
    const auto accident=roulette_native::ReadAccidentFlag(t.actor);
    roulette::Evidence evidence;
    evidence.hasWeapon=event!=killEvents.end() && event->second.weapon>=0;
    evidence.weapon=evidence.hasWeapon?CanonicalWeapon(event->second.weapon):-1;
    evidence.weaponOutfit=evidence.hasWeapon?event->second.outfit:"";
    evidence.hasDeath=death!=deathEvents.end();
    evidence.deathOutfit=evidence.hasDeath?death->second.outfit:"";
    evidence.accidentKnown=accident.known;evidence.accident=accident.marked;
    const auto shot=projectileCommits.find(t.actor);
    if(!evidence.hasWeapon && evidence.hasDeath && shot!=projectileCommits.end() &&
       shot->second.Usable(t.actor,activeLevel,sceneEpoch,Dead(t.actor),accident.known,accident.marked)){
        evidence.hasWeapon=true;evidence.weapon=CanonicalWeapon(shot->second.weapon);
        evidence.weaponOutfit=evidence.deathOutfit;
    }
    const auto staged=operaCommits.find(t.actor);
    if(!evidence.hasWeapon && evidence.hasDeath && staged!=operaCommits.end() &&
       staged->second.Usable(t.actor,activeLevel,sceneEpoch,Dead(t.actor),accident.known,accident.marked)){
        evidence.hasWeapon=true;evidence.weapon=CanonicalWeapon(staged->second.weapon);
        evidence.weaponOutfit=evidence.deathOutfit;
    }
    return evidence;
}
static void EvaluateGangRequirements(bool clockKnown,uint32_t now) {
    std::vector<size_t> members;
    std::vector<roulette_group::Requirement> requirements;
    std::vector<roulette_group::ObservedDeath> observations;
    std::vector<std::string> previous;
    for(size_t i=0;i<targets.size();++i){
        const auto& target=targets[i];
        if(!target.gangMember)continue;
        members.push_back(i);
        requirements.push_back({target.weapon,target.weapon==roulette_pool::AccidentId,target.outfit});
        const uint64_t ageMs=clockKnown&&target.hasDeadTick?uint64_t(uint32_t(now-target.firstDeadTick))*1000u/1024u:0;
        observations.push_back({target.key,target.wasDead,TargetEvidence(target),ageMs});
        previous.push_back(target.groupMatchedDeath);
    }
    if(members.empty())return;
    const auto result=roulette_group::Match(requirements,observations,previous);
    for(size_t i=0;i<members.size() && i<result.slots.size();++i){
        auto& target=targets[members[i]];
        if(target.groupMatchedDeath!=result.slots[i].deathKey && !result.slots[i].deathKey.empty())
            Log("GANG RULE %u matched death=%s method=%s outfit=%s",target.gangRule,result.slots[i].deathKey.c_str(),WeaponLabel(target.weapon).c_str(),target.outfit.c_str());
        target.groupMatchedDeath=result.slots[i].deathKey;
        target.groupSlotVerdict=result.slots[i].verdict;
    }
    for(const auto& death:result.deaths){
        const auto found=std::find_if(members.begin(),members.end(),[&](size_t i){return targets[i].key==death.key;});
        if(found==members.end())continue;
        auto& target=targets[*found];
        const auto previousVerdict=target.verdict;
        target.verdict=death.verdict;
        const bool checking=target.wasDead && death.verdict==roulette::Verdict::Pending;
        if(checking && !target.checking)Log("VERIFY_PENDING gang member=%s",target.name.c_str());
        target.checking=checking;
        if(death.verdict==roulette::Verdict::Passed && !target.hasAcceptedEvidence){
            target.acceptedEvidence=TargetEvidence(target);target.hasAcceptedEvidence=true;
        }
        if(previousVerdict!=death.verdict)Log("GANG VERDICT member=%s slot=%d result=%d",target.name.c_str(),death.slot,(int)death.verdict);
    }
    if(result.failure!=roulette_group::Failure::None){
        Log("GANG FAILURE reason=%d death=%s",(int)result.failure,result.failureDeathKey.c_str());
        switch(result.failure){
            case roulette_group::Failure::WrongWeapon:SetFailure("Gang kill: no remaining requirement allows that method.");break;
            case roulette_group::Failure::WrongDisguise:SetFailure("Gang kill: wrong disguise for the remaining requirements.");break;
            case roulette_group::Failure::Unattributed:SetFailure("Gang kill could not be verified. See roulette.log.");break;
            case roulette_group::Failure::NoRemainingMatch:SetFailure("Gang kill does not match a remaining requirement. Use each row once.");break;
            default:SetFailure("Gang requirements could not be validated. Start fresh.");break;
        }
    }
}
static void EvaluateTargets() {
    if(failed)return;
    const bool wasChecking=std::any_of(targets.begin(),targets.end(),[](const Target&t){return t.checking;});
    uint32_t now=0;
    const bool clockKnown=GameTick(now);
    bool anyDead=false,anyChecking=false;
    for(auto& t:targets){
        bool dead=Dead(t.actor);
        anyDead|=dead;
        if(!dead && t.wasDead){
            // Save/restart may reuse object addresses. Revived targets must be earned again.
            killEvents.erase(t.actor);deathEvents.erase(t.actor);operaCommits.erase(t.actor);projectileCommits.erase(t.actor);t.verdict=roulette::Verdict::Pending;
            t.checking=false;t.hasDeadTick=false;completionPending=false;
            t.hasAcceptedEvidence=false;t.groupMatchedDeath.clear();t.groupSlotVerdict=roulette::Verdict::Pending;
            failed=false;failInvoked=false;failureText.clear();
            statusLine="Save restored. Roulette conditions retained.";
        }
        if(dead && clockKnown && (!t.hasDeadTick || uint32_t(now-t.firstDeadTick)>0x7FFFFFFFu)){
            t.firstDeadTick=now;t.hasDeadTick=true;
        }
        t.wasDead=dead;
        if(t.gangMember)continue;
        if(!dead || t.verdict==roulette::Verdict::Passed)continue;
        const auto evidence=TargetEvidence(t);
        const auto immediate=roulette::EvaluateKill(dead,evidence,t.weapon,t.weapon==roulette_pool::AccidentId,t.outfit);
        const uint64_t ageMs=clockKnown&&t.hasDeadTick?uint64_t(uint32_t(now-t.firstDeadTick))*1000u/1024u:0;
        t.verdict=roulette::Settle(immediate,ageMs);
        if(t.verdict==roulette::Verdict::Pending){
            if(!t.checking)Log("VERIFY_PENDING target=%s: awaiting animation's lethal-weapon event",t.name.c_str());
            t.checking=true;anyChecking=true;
            continue;
        }
        t.checking=false;
        Log("VERDICT target=%s required=%d actual=%d death=%d accidentKnown=%d accident=%d outfit=%s result=%d",t.name.c_str(),t.weapon,evidence.weapon,evidence.hasDeath,evidence.accidentKnown,evidence.accident,(evidence.hasDeath?evidence.deathOutfit:evidence.weaponOutfit).c_str(),(int)t.verdict);
        switch(t.verdict){
            case roulette::Verdict::Passed:
                t.acceptedEvidence=evidence;t.hasAcceptedEvidence=true;
                Log("PASS target=%s method=%s outfit=%s",t.name.c_str(),WeaponLabel(t.weapon).c_str(),t.outfit.c_str());break;
            case roulette::Verdict::WrongWeapon:
                SetFailure(t.name+": required "+WeaponLabel(t.weapon)+". Wrong kill method.");break;
            case roulette::Verdict::WrongDisguise:
                SetFailure(t.name+": required "+OutfitLabel(t.outfit)+". Wrong disguise.");break;
            case roulette::Verdict::Unattributed:
                SetFailure(t.name+": killing method could not be verified. See roulette.log.");break;
            default:break;
        }
    }
    if(!failed)EvaluateGangRequirements(clockKnown,now);
    anyChecking=anyChecking || std::any_of(targets.begin(),targets.end(),[](const Target&t){return t.checking;});
    locked=anyDead||failed;
    if(!failed && anyChecking)statusLine="Verifying kill: let the animation finish.";
    else if(!failed && AllVerified())
        statusLine="Targets complete. Finish other objectives and exit.";
    else if(!failed && wasChecking)statusLine=PlayingControls();
}
static void __fastcall OnFrame(void* level,void*) {
    {Lock lock;ValidateOperaCommits();ValidateProjectileCommits();}
    origFrame(level);
    Lock lock;
    U gd=Read(gameDataGlobal),player=Player();
    if(!gd||!player||Read(gd+0xA48)!=(U)level||!IsMainScene())return;
    if(roulette_pool::MissionIndex(scene)==3)EnsureOperaDamageHook();
    ValidateOperaCommits();
    ValidateProjectileCommits();
    if(rogueRun.GetPhase()==roulette_rogue::Phase::Loading && !RequestedMissionLoaded())return;
    if(rogueRun.GetPhase()==roulette_rogue::Phase::AwaitingNext)return;
    const bool playerDead=Dead(player);
    if(playerDead && rogueRun.GetPhase()==roulette_rogue::Phase::Playing && activeLevel==(U)level)
        EndRogueRun("47 died");
    if(activeLevel!=(U)level||activePlayer!=player){
        rerollRequested=false;
        activeLevel=(U)level;activePlayer=player;ready=false;setupFrames=0;
        completionFinished=false;
        targets.clear();killEvents.clear();deathEvents.clear();operaCommits.clear();projectileCommits.clear();failed=false;failInvoked=false;locked=false;completionPending=false;
    }
    currentOutfit=OutfitLabel(OutfitKey(player));
    if(!ready){
        if(++setupFrames<15)return;
        if(!Setup(gd,(U)level,player)){statusLine="Waiting for mission targets...";return;}
    }
    if(rerollRequested.exchange(false)){
        if(!rogueRun.CanReroll())statusLine="Reroll blocked: roguelike conditions are locked.";
        else if(!locked && std::none_of(targets.begin(),targets.end(),[](const Target&t){return Dead(t.actor);})){
            assignments.clear();killEvents.clear();deathEvents.clear();operaCommits.clear();projectileCommits.clear();
            for(auto&t:targets){auto a=NewAssignment();assignments[t.key]=a;t.weapon=a.weapon;t.outfit=a.outfit;t.verdict=roulette::Verdict::Pending;t.hasAcceptedEvidence=false;t.groupSlotVerdict=roulette::Verdict::Pending;t.groupMatchedDeath.clear();Log("REROLL target=%s key=%s weapon=%d outfit=%s",t.name.c_str(),t.key.c_str(),t.weapon,t.outfit.c_str());}
            statusLine="New roll. Match weapon AND disguise.";Log("REROLL");
        }else statusLine="Reroll blocked: target already dead. Restart first.";
    }
    if((setupFrames++%60)==0)AddTargets(gd,(U)level);
    if(!completionFinished && !playerDead && (setupFrames%15)==0)UpdateSilentAssassin(gd,(U)level,player);
    if(playerDead){saMessage="Silent Assassin: 47 died";saColor=0xFFFF7777;}
    EvaluateTargets();
    if(completionPending && !failed && !AllVerified() &&
       std::none_of(targets.begin(),targets.end(),[](const Target&t){return t.checking;}))
        SetFailure("A roulette target was not completed.");
    if(failed && !failInvoked){
        failInvoked=true;
        // A valid existing localization key is used by the native failure menu.
        // The overlay preserves the exact roulette reason.
        failMission(level,roulette_native::MissionFailedLocalizationKey);
    }
    if(completionPending && !failed && AllVerified()){
        completionPending=false;
        Log("COMPLETE: deferred exit released after kill verification");
        CompleteVerifiedMission(level);
    }
}
static void __fastcall OnScene(void* object,void*,const char* name) {
    {
        Lock lock;
        scene=name?name:"";
        ++sceneEpoch;
        rerollRequested=false;
        if(rogueRun.GetPhase()==roulette_rogue::Phase::Playing && !nativeCompletionBusy)
            EndRogueRun("mission restarted or abandoned");
        if(rogueRun.GetPhase()==roulette_rogue::Phase::Loading && missionQueueSubmitted && !queueDispatchBusy)
            EndRogueRun("mission loading was interrupted");
        showWelcome=!welcomeDisabled && !IsMainScene() && !rogueRun.Active();
        if(IsMainScene()){
            if(!roulette_native::NativeScenePathMatches(lastMission.c_str(),scene.c_str()))assignments.clear();
            lastMission=scene;
        }
        targets.clear();killEvents.clear();deathEvents.clear();operaCommits.clear();projectileCommits.clear();outfits.clear();methods.clear();
        ready=false;failed=false;failInvoked=false;locked=false;completionPending=false;completionFinished=false;activeLevel=0;activePlayer=0;setupFrames=0;
        failureText.clear();currentOutfit="Waiting for mission";
        saMessage="Silent Assassin: waiting for mission";saColor=0xFFB8C4D4;
        statusLine="Pool: level weapons + accidents. Normal mode: bring Silverballer.";
        Log("SCENE %s",scene.c_str());
    }
    origScene(object,name);
}
static void __fastcall OnKill(void* level,void*,uint32_t weaponRef,uint32_t victimRef) {
    {
        Lock lock;
        U actor=Resolve(victimRef),player=Player();
        if(actor&&player){
            Event e;e.weaponRef=weaponRef;e.victimRef=victimRef;e.outfit=OutfitKey(player);
            auto type=roulette_native::ClassifyWeaponRef(weaponRef,resolveRef);
            e.weapon=type.known?type.itemType:-1;
            killEvents[actor]=e;
            Log("KILL victim=%08X actor=%p raw=%s weaponRef=%08X type=%d outfit=%s",victimRef,(void*)actor,ObjectName(actor).c_str(),weaponRef,e.weapon,e.outfit.c_str());
        }
    }
    origKill(level,weaponRef,victimRef);
}
static void __fastcall OnDeath(void* level,void*,uint32_t victimRef) {
    {
        Lock lock;
        U actor=Resolve(victimRef),player=Player();
        if(actor && actor==player && rogueRun.GetPhase()==roulette_rogue::Phase::Playing && activeLevel==(U)level)
            EndRogueRun("47 died");
        if(actor&&player&&IsMainScene()){
            auto inserted=deathEvents.emplace(actor,DeathEvent{OutfitKey(player),victimRef});
            if(inserted.second){
                auto accident=roulette_native::ReadAccidentFlag(actor);
                Log("DEATH victim=%08X actor=%p outfit=%s accidentKnown=%d accident=%d hp=%.3f damageWeapon=%p",victimRef,(void*)actor,inserted.first->second.outfit.c_str(),accident.known,accident.marked,(double)Read<float>(actor+0x928),(void*)Read<U>(actor+0x914));
                auto shot=projectileCommits.find(actor);
                if(shot!=projectileCommits.end()){
                    auto& proof=shot->second;
                    if(proof.Matches(actor,(U)level,sceneEpoch) && PendingProjectileValid(proof)){
                        proof.deathObserved=true;
                        Log("PROJECTILE COMMITTED DEATH victim=%08X weaponRef=%08X type=%d outfit=%s",victimRef,proof.weaponRef,proof.weapon,inserted.first->second.outfit.c_str());
                    }else projectileCommits.erase(shot);
                }
                auto committed=operaCommits.find(actor);
                if(committed!=operaCommits.end()){
                    auto& proof=committed->second;
                    if(proof.SameDeath(actor,(U)level,sceneEpoch,roulette_native::ReadOperaSnapshot(proof.script.context)) &&
                       proof.script.actorRef==victimRef){
                        proof.deathObserved=true;
                        Log("STAGE COMMITTED DEATH victim=%08X weaponRef=%08X type=%d outfit=%s",victimRef,proof.weaponRef,proof.weapon,inserted.first->second.outfit.c_str());
                    }else operaCommits.erase(committed);
                }
            }
        }
    }
    origDeath(level,victimRef);
}
static void __fastcall OnEarlyCombat(void* movement,void*) {
    // This native action owns its victim and weapon. Inventory/held items are
    // deliberately insufficient: they can be unrelated to a nearby death.
    roulette_native::EarlyCombatSnapshot action;
    bool candidate=false;
    uint32_t weaponRef=0;
    int weaponType=-1;
    U level=0;
    uint64_t epoch=0;
    {
        Lock lock;
        if(IsMainScene()){
            action=roulette_native::ReadEarlyCombatSnapshot((U)movement);
            if(action.known && action.eligibleLethalRequest)CancelPendingProjectile(action.victim);
            if(action.known && action.eligibleLethalRequest && action.attacker==Player() &&
               !deathEvents.count(action.victim) && !Dead(action.victim)){
                auto weapon=roulette_native::ClassifyWeaponRef(action.weaponRef,resolveRef);
                candidate=weapon.known;
                weaponType=weapon.known?weapon.itemType:-1;
                weaponRef=action.weaponRef;
                level=activeLevel;epoch=sceneEpoch;
            }
        }
    }
    origEarlyCombat(movement);
    if(!candidate)return;
    Lock lock;
    if(sceneEpoch!=epoch || activeLevel!=level || !IsMainScene())return;
    auto death=deathEvents.find(action.victim);
    const auto existing=killEvents.find(action.victim);
    if(death==deathEvents.end() ||
       (existing!=killEvents.end() && existing->second.weapon>=0))return;
    Event event;
    event.weapon=weaponType;event.weaponRef=weaponRef;
    event.victimRef=death->second.victimRef;event.outfit=death->second.outfit;
    killEvents[action.victim]=event;
    Log("EARLY_COMBAT_KILL victim=%08X actor=%p weaponRef=%08X type=%d outfit=%s: exact action caused observed death",event.victimRef,(void*)action.victim,event.weaponRef,event.weapon,event.outfit.c_str());
}
static void __cdecl OnOperaDamage(void* script,uint32_t command,void* payload) {
    const auto before=roulette_native::ReadOperaSnapshot((U)script);
    const auto context=currentBullet?*currentBullet:BulletContext{};
    {Lock lock;ValidateOperaCommits();}
    origOperaDamage(script,command,payload);
    const auto after=roulette_native::ReadOperaSnapshot((U)script);
    Lock lock;
    ValidateOperaCommits();
    if(command!=0x921 || !context.actor || context.epoch!=sceneEpoch ||
       context.level!=activeLevel || Resolve(before.actorRef)!=context.actor ||
       !roulette_native::OperaFatalTransition(before,after))return;
    roulette_native::OperaCommit proof;
    proof.script=after;proof.actor=context.actor;proof.level=context.level;proof.epoch=context.epoch;
    proof.weapon=context.weapon;proof.weaponRef=context.weaponRef;
    // Death may be synchronous, or occur after the script's fatal animation.
    proof.deathObserved=deathEvents.count(context.actor)!=0;
    operaCommits[context.actor]=proof;
    Log("STAGE FATAL COMMIT actor=%p weaponRef=%08X type=%d script=%p",(void*)context.actor,context.weaponRef,context.weapon,script);
}
static void __fastcall OnOtherDamage(void* victim,void*,void* impact) {
    {Lock lock;CancelPendingProjectile((U)victim);}
    origOtherDamage(victim,impact);
}
static void ObserveWeaponDamage(void* victim,void* impact,
                               roulette_native::BulletDamageMethod original,bool projectile) {
    roulette_native::BulletDamageSnapshot hit;
    bool candidate=false;
    int weaponType=-1;
    U level=0;
    U weaponObject=0;
    uint32_t hitTick=0;bool clockKnown=false;
    uint64_t epoch=0;
    {
        Lock lock;
        const bool rouletteTarget=ready && IsMainScene() &&
            std::any_of(targets.begin(),targets.end(),[&](const Target& t){
                return t.actor==(U)victim;
            });
        if(rouletteTarget){
            // Even a competing NPC or unclassified projectile invalidates a
            // queued source. A postmortem hit cannot rewrite an observed death.
            CancelPendingProjectile((U)victim);
            hit=projectile?roulette_native::ReadBulletDamageSnapshot((U)victim,(U)impact):
                roulette_native::ReadWeaponImpactSnapshot((U)victim,(U)impact);
            if(hit.known && hit.eligible && Resolve(hit.attackerRef)==Player() &&
               !deathEvents.count((U)victim) && !Dead((U)victim)){
                const auto weapon=roulette_native::ClassifyWeaponRef(hit.weaponRef,resolveRef);
                candidate=weapon.known;weaponType=weapon.known?weapon.itemType:-1;
                weaponObject=Resolve(hit.weaponRef);
                level=activeLevel;epoch=sceneEpoch;
                clockKnown=GameTick(hitTick);
                Log("TARGET HIT path=%s actor=%p weaponRef=%08X type=%d hp=%.3f life=%u eligible=%d kind=%u",projectile?"projectile":"weapon-impact",victim,hit.weaponRef,weaponType,(double)hit.hitpoints,(unsigned)hit.lifeState,candidate,hit.damageKind);
            }
        }
    }
    // A nested hit on this victim owns its own result, even when fired by an
    // NPC. The outer projectile must not claim that nested hit's death.
    for(auto parent=currentBullet;parent;parent=parent->parent)
        if(parent->actor==(U)victim)parent->nestedHit=true;
    BulletContext context{candidate?(U)victim:0,level,epoch,weaponType,hit.weaponRef,false,currentBullet};
    const auto previous=currentBullet;currentBullet=&context;
    original(victim,impact);
    currentBullet=previous;
    if(!candidate)return;
    Lock lock;
    if(sceneEpoch!=epoch || activeLevel!=level || !IsMainScene())return;
    const auto death=deathEvents.find((U)victim);
    const bool dead=Dead((U)victim);
    Log("TARGET HIT RESULT actor=%p hp=%.3f life=%u newDeath=%d dead=%d damageWeapon=%p expectedWeapon=%p",victim,(double)Read<float>((U)victim+0x928),
        (unsigned)Read<uint8_t>((U)victim+0x5E2),death!=deathEvents.end(),dead,(void*)Read<U>((U)victim+0x914),(void*)weaponObject);
    // Preserve both notification/life-flag orders. A depleted-health commit
    // remains provisional until the real death arrives with the same source.
    const auto existing=killEvents.find((U)victim);
    if(existing!=killEvents.end() && existing->second.weapon>=0)return;
    float afterHp=0;
    if(!roulette_native::DamageRead((U)victim+0x928u,afterHp))afterHp=hit.hitpoints;
    const auto cause=roulette_native::ProjectileResult(candidate,context.nestedHit,
        death!=deathEvents.end(),dead,hit.hitpoints,afterHp);
    if(cause==roulette_native::ProjectileCause::None)return;
    roulette_native::ProjectileCommit proof;
    proof.actor=(U)victim;proof.level=level;proof.epoch=epoch;
    proof.weapon=weaponType;proof.weaponRef=hit.weaponRef;proof.weaponObject=weaponObject;
    proof.cause=cause;proof.deathObserved=death!=deathEvents.end();
    proof.hitTick=hitTick;proof.clockKnown=clockKnown;proof.hitHp=afterHp;
    if(!PendingProjectileValid(proof))return;
    projectileCommits[(U)victim]=proof;
    Log("PROJECTILE COMMIT actor=%p weaponRef=%08X type=%d cause=%d death=%d",victim,proof.weaponRef,proof.weapon,(int)cause,proof.deathObserved);
}
static void __fastcall OnBulletDamage(void* victim,void*,void* impact) {
    ObserveWeaponDamage(victim,impact,origBulletDamage,true);
}
static void __fastcall OnWeaponImpact(void* victim,void*,void* impact) {
    ObserveWeaponDamage(victim,impact,origWeaponImpact,false);
}
static void __fastcall OnComplete(void* level,void*) {
    {
        Lock lock;
        if(completionFinished || nativeCompletionBusy || rogueRun.GetPhase()==roulette_rogue::Phase::Loading ||
           rogueRun.GetPhase()==roulette_rogue::Phase::AwaitingNext)return;
        if(rogueRun.GetPhase()==roulette_rogue::Phase::Playing && activeLevel!=(U)level)return;
        if(IsMainScene() && !ready){
            SetFailure("Roulette has not validated this run. Start the mission fresh.");
            if(!failInvoked){failInvoked=true;failMission(level,roulette_native::MissionFailedLocalizationKey);}
            return;
        }
        if(ready){
            EvaluateTargets();
            if(!failed && std::any_of(targets.begin(),targets.end(),[](const Target&t){return t.checking;})){
                if(!completionPending)Log("COMPLETE: waiting for pending lethal-weapon evidence");
                completionPending=true;
                return;
            }
            if(!failed && std::any_of(targets.begin(),targets.end(),[](const Target&t){return t.verdict!=roulette::Verdict::Passed;}))
                SetFailure("A roulette target was not completed.");
            if(failed){if(!failInvoked){failInvoked=true;failMission(level,roulette_native::MissionFailedLocalizationKey);}return;}
        }
    }
    CompleteVerifiedMission(level);
}
static int __fastcall OnSpecialRating(void* manager,void*,void* stats) {
    const int special=origSpecialRating(manager,stats);
    Lock lock;
    if(nativeCompletionBusy && (U)stats==RouletteSA::StatsAddress){
        const auto result=RouletteSA::Final(ReadSAStats(),true,special);
        finalRatingKnown=result.known;finalSilentAssassin=result.silentAssassin;
        Log("FINAL RATING known=%d silentAssassin=%d special=%d",finalRatingKnown,finalSilentAssassin,special);
    }
    return special;
}
static void CompleteVerifiedMission(void* level) {
    Lock lock;
    if(completionFinished || nativeCompletionBusy)return;
    // Duplicate native completion calls must not replay scoring or results.
    if(rogueRun.GetPhase()==roulette_rogue::Phase::AwaitingNext ||
       rogueRun.GetPhase()==roulette_rogue::Phase::Loading)return;
    const bool scoredRun=rogueRun.GetPhase()==roulette_rogue::Phase::Playing;
    const int completedMission=roulette_pool::MissionIndex(scene);
    const uint64_t serial=rogueRun.MissionSerial();
    finalRatingKnown=false;finalSilentAssassin=false;nativeCompletionBusy=true;
    const auto completedEpoch = sceneEpoch;
    completionPending = false;
    origComplete(level);
    nativeCompletionBusy=false;
    completionFinished = sceneEpoch == completedEpoch;
    if(completionFinished && finalRatingKnown){
        saMessage=finalSilentAssassin?"Silent Assassin: ACHIEVED":"Silent Assassin: NOT ACHIEVED";
        saColor=finalSilentAssassin?0xFF73E6AA:0xFFFF7777;
    }
    if(scoredRun && rogueRun.Active()){
        if(!finalRatingKnown){
            EndRogueRun("final mission rating could not be read");
            Log("ROGUELIKE: no points awarded without native completion rating");
            return;
        }
        const auto award=rogueRun.Complete(completedMission,finalSilentAssassin,serial);
        if(award.accepted){
            SaveBestScore();
            rogueMessage="Clear: +"+std::to_string(award.points)+(finalSilentAssassin?" (SA)":"")+". Loading next mission...";
            nextMissionPending=true;nextMissionAt=GetTickCount()+2500;
            Log("ROGUELIKE AWARD mission=%d points=%u score=%u best=%u",completedMission,award.points,(unsigned)award.score,(unsigned)award.best);
        }
    }
}
static void __fastcall OnNativeFailure(void* level,void*,const char* reason) {
    {Lock lock;
        if(rogueRun.GetPhase()==roulette_rogue::Phase::Playing && activeLevel==(U)level)EndRogueRun("mission failed");
        saMessage="Silent Assassin: mission failed";saColor=0xFFFF7777;
    }
    origFail(level,reason);
}
static void __fastcall OnSaveLoad(void* level,void*,void* stream,bool saving) {
    if(!saving){
        Lock lock;
        ++sceneEpoch;
        rerollRequested=false;
        const auto nativeScene=roulette_native::ReadNativeSceneState();
        // Fresh scene deserialization also calls this method. DB+5 is set only
        // when the engine is restoring a saved stream, including during loading.
        if(nativeScene.known && Read<uint8_t>(nativeScene.engineDb+5))EndRogueRun("a save was loaded");
        // A save carries no roulette evidence. Never borrow proof from a different run.
        // Actor inspection waits until frame updates resume after deserialization.
        targets.clear();killEvents.clear();deathEvents.clear();operaCommits.clear();projectileCommits.clear();outfits.clear();ready=false;setupFrames=0;
        failed=false;failInvoked=false;locked=false;completionPending=false;completionFinished=false;failureText.clear();
        statusLine="Save loaded: dead targets cannot be verified. Start fresh.";
        Log("LOAD: cleared all kill evidence; retaining only roulette assignments.");
    }
    origSaveLoad(level,stream,saving);
}

using EndSceneFn=HRESULT(WINAPI*)(IDirect3DDevice9*);
using ResetFn=HRESULT(WINAPI*)(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
static EndSceneFn origEndScene;
static ResetFn origReset;
static ID3DXFont* font;
static IDirect3DDevice9* fontDevice;
static int fontHeight;
static bool panelKeyDown=false,rerollKeyDown=false,rogueKeyDown=false,welcomeKeyDown=false,disableWelcomeKeyDown=false;
using CreateFontFn=HRESULT(WINAPI*)(IDirect3DDevice9*,INT,UINT,UINT,UINT,BOOL,DWORD,DWORD,DWORD,DWORD,LPCSTR,ID3DXFont**);
static CreateFontFn createFont;
struct HudLine { std::string text; D3DCOLOR color; };
static int LineHeight(const HudLine& line,int width,int minimum) {
    RECT measure{0,0,width,0};
    return std::max(minimum,font->DrawTextA(nullptr,line.text.c_str(),-1,&measure,
        RouletteHud::TextFlags|DT_CALCRECT,line.color))+2;
}
static bool EnsureFont(IDirect3DDevice9* dev,int size) {
    if(font && fontDevice==dev && fontHeight==size)return true;
    if(font)font->Release();
    font=nullptr;fontDevice=dev;fontHeight=size;
    return SUCCEEDED(createFont(dev,size,0,FW_SEMIBOLD,1,FALSE,DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,"Segoe UI",&font));
}
static void DrawPanel(IDirect3DDevice9* dev) {
    Lock lock;
    D3DDEVICE_CREATION_PARAMETERS cp{};dev->GetCreationParameters(&cp);
    if(GetForegroundWindow()==cp.hFocusWindow){
        bool ctrl=(GetAsyncKeyState(VK_CONTROL)&0x8000)!=0;
        bool a=ctrl&&(GetAsyncKeyState(VK_F10)&0x8000)!=0,b=ctrl&&(GetAsyncKeyState(VK_F11)&0x8000)!=0,c=ctrl&&(GetAsyncKeyState(VK_F9)&0x8000)!=0;
        bool d=ctrl&&(GetAsyncKeyState(VK_F8)&0x8000)!=0;
        if(d&&!welcomeKeyDown)showWelcome=!showWelcome;
        bool e=ctrl&&(GetAsyncKeyState(VK_F7)&0x8000)!=0;
        if(e&&!disableWelcomeKeyDown){
            if(WritePrivateProfileStringW(L"Welcome",L"Disabled",L"1",(modDir+L"roulette.ini").c_str())){
                welcomeDisabled=true;showWelcome=false;welcomeSaveError.clear();
                Log("WELCOME: disabled for future launches; Ctrl+F8 still opens help manually.");
            } else {
                welcomeSaveError="Could not save preference. Check write access to the mod folder.";
                showWelcome=true;
                Log("WELCOME: preference save failed error=%lu",GetLastError());
            }
        }
        if(a&&!panelKeyDown)showOverlay=!showOverlay.load();
        if(b && !rerollKeyDown && ready && !failed && !completionFinished && !completionPending)
            rerollRequested=true;
        if(c&&!rogueKeyDown){rogueRequested=true;showOverlay=true;showWelcome=false;}
        panelKeyDown=a;rerollKeyDown=b;rogueKeyDown=c;welcomeKeyDown=d;disableWelcomeKeyDown=e;
    }
    const bool welcome=showWelcome && !failed;
    if(!welcome && !showOverlay && !failed)return;
    D3DVIEWPORT9 vp{};if(FAILED(dev->GetViewport(&vp)))return;
    // Leave the upper-left interaction list clear. Measure the actual wrapped
    // text so large target lists remain inside a compact, fitted background.
    int size=std::max(13,std::min(18,(int)vp.Height/65));
    int x=16,y=welcome?16:(int)vp.Height*28/100;
    const int maxWidth=welcome?std::min(720,(int)vp.Width-32):(int)vp.Width-32;
    if(maxWidth<100 || vp.Height<160)return;
    std::vector<HudLine> lines;
    if(welcome){
        for(const auto& line:RouletteWelcome::Lines)lines.push_back({line.text,line.color});
        if(!welcomeSaveError.empty())lines.push_back({welcomeSaveError,0xFFFF7777});
    } else {
    lines.push_back({std::string("ROULETTE 0.3.11 | ")+(failed?"FAILED":rogueRun.Active()?"ROGUELIKE":"NORMAL"),failed?0xFFFF6767u:0xFFFFCC66u});
    lines.push_back({RouletteNames::Mission(scene)+"  |  Score "+std::to_string(rogueRun.Score())+"  |  Best "+std::to_string(rogueRun.Best()),0xFFFFCC66});
    lines.push_back({saMessage,saColor});
    if(ready){
        lines.push_back({"Target: weapon / disguise",0xFFB8C4D4});
        if(std::any_of(targets.begin(),targets.end(),[](const Target& t){return t.gangMember;}))
            lines.push_back({"Gang rules: any member, one kill per row. Skip is separate.",0xFFB8C4D4});
        for(const auto&t:targets){
            const auto verdict=t.gangMember?t.groupSlotVerdict:t.verdict;
            const bool pass=verdict==roulette::Verdict::Passed;
            const D3DCOLOR color=pass?0xFF73E6AA:(verdict!=roulette::Verdict::Pending?0xFFFF7777:0xFFF4F6FA);
            const auto label=t.gangMember?"Gang rule "+std::to_string(t.gangRule):t.name;
            lines.push_back({std::string(pass?"[OK] ":!t.gangMember&&t.checking?"[...] ":"[ ] ")+label+": "+WeaponLabel(t.weapon)+" / "+OutfitLabel(t.outfit),color});
        }
        lines.push_back({"Wearing: "+currentOutfit,0xFF89BEF5});
    }
    if(failed)lines.push_back({failureText,0xFFFF7777});
    if(statusLine!=PlayingControls() && !failed)lines.push_back({statusLine,0xFFD3DAE5});
    if(rogueMessage!="Ctrl+F9: start a roguelike run")lines.push_back({rogueMessage,0xFFB8C4D4});
    lines.push_back({rogueRun.Active()?"Ctrl+F10 HUD | Reroll locked":"Ctrl+F9 Run | Ctrl+F10 HUD | Ctrl+F11 Reroll (before kills)",0xFFB8C4D4});
    }
    int h=0,w=0,textWidth=0;
    for(;;){
        if(!EnsureFont(dev,size))return;
        // Fit the current strings every frame, including changed SA reasons,
        // target statuses and scores. Wrap only at the viewport's safe edge.
        int widest=0;
        for(const auto& line:lines){
            widest=std::max(widest,RouletteHud::LineWidth(font,line.text,maxWidth-20));
        }
        w=std::min(maxWidth,std::max(120,widest+22));
        textWidth=w-20;
        h=16;
        for(const auto& line:lines)h+=LineHeight(line,textWidth,size+1);
        if(h<=(int)vp.Height-y-16 || size<=11)break;
        --size;
    }
    if(welcome){x=((int)vp.Width-w)/2;y=std::max(16,((int)vp.Height-h)/2);}
    IDirect3DStateBlock9* state=nullptr;
    if(FAILED(dev->CreateStateBlock(D3DSBT_ALL,&state)))return;
    if(FAILED(state->Capture())){state->Release();return;}
    struct Vertex{float x,y,z,rhw;DWORD color;};
    const DWORD panelColor=welcome?0xED10151C:0x7010151C; // Welcome contrast; compact gameplay HUD stays translucent.
    Vertex quad[]={{(float)x,(float)y,0,1,panelColor},{(float)(x+w),(float)y,0,1,panelColor},{(float)x,(float)(y+h),0,1,panelColor},{(float)(x+w),(float)(y+h),0,1,panelColor}};
    dev->SetTexture(0,nullptr);dev->SetPixelShader(nullptr);dev->SetVertexShader(nullptr);
    dev->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
    dev->SetRenderState(D3DRS_ZENABLE,FALSE);dev->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);dev->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);dev->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    dev->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);dev->SetRenderState(D3DRS_LIGHTING,FALSE);dev->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    dev->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);dev->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    dev->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);dev->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex));
    int textY=y+8;
    bool drewText = false;
    for(const auto& line:lines){
        const int height=LineHeight(line,textWidth,size+1);
        RECT rectangle{x+10,textY,x+10+textWidth,textY+height};
        for(const auto& offset:std::initializer_list<POINT>{{-1,-1},{1,-1},{-1,1},{1,1}}){
            RECT outline=rectangle;OffsetRect(&outline,offset.x,offset.y);
            font->DrawTextA(nullptr,line.text.c_str(),-1,&outline,RouletteHud::TextFlags,0xFF05070A);
        }
        if (font->DrawTextA(nullptr,line.text.c_str(),-1,&rectangle,RouletteHud::TextFlags,line.color) > 0)
            drewText = true;
        textY+=height;
    }
    state->Apply();state->Release();
    static bool loggedDisplay = false;
    if (drewText && !loggedDisplay) {
        IDirect3DSwapChain9* chain = nullptr;
        if (SUCCEEDED(dev->GetSwapChain(0, &chain))) {
            D3DPRESENT_PARAMETERS display{};
            if (SUCCEEDED(chain->GetPresentParameters(&display))) {
                Log("HUD: panel drawn, %s %ux%u", display.Windowed ? "windowed" : "fullscreen",
                    display.BackBufferWidth, display.BackBufferHeight);
                loggedDisplay = true;
            }
            chain->Release();
        }
    }
}
static HRESULT WINAPI OnEndScene(IDirect3DDevice9* dev) {
    if(createFont)DrawPanel(dev);
    const HRESULT result=origEndScene(dev);
    ProcessRogueControls();
    return result;
}
static HRESULT WINAPI OnReset(IDirect3DDevice9* dev,D3DPRESENT_PARAMETERS* p) {
    if(font && fontDevice==dev){font->Release();font=nullptr;}
    return origReset(dev,p);
}
static U Find(const char* pattern) {
    const char* originalPattern=pattern;
    std::vector<int> p;
    while(*pattern){if(*pattern==' '){++pattern;continue;}if(*pattern=='?'){p.push_back(-1);while(*pattern=='?')++pattern;}else{char* end;long b=strtol(pattern,&end,16);if(end==pattern)break;p.push_back((int)b);pattern=end;}}
    U base=(U)GetModuleHandleW(nullptr);auto dos=(IMAGE_DOS_HEADER*)base;auto nt=(IMAGE_NT_HEADERS*)(base+dos->e_lfanew);
    auto sec=IMAGE_FIRST_SECTION(nt);U found=0;unsigned matches=0;
    for(unsigned i=0;i<nt->FileHeader.NumberOfSections;i++){
        if(!(sec[i].Characteristics&IMAGE_SCN_MEM_EXECUTE))continue;
        U start=base+sec[i].VirtualAddress,size=sec[i].Misc.VirtualSize;
        for(U pos=start;pos<start+size;){
            MEMORY_BASIC_INFORMATION region{};if(!VirtualQuery((void*)pos,&region,sizeof(region)))break;
            U end=std::min<U>(start+size,(U)region.BaseAddress+(U)region.RegionSize);
            if(region.State==MEM_COMMIT && !(region.Protect&(PAGE_GUARD|PAGE_NOACCESS))){
                auto bytes=(const unsigned char*)pos;
                for(U off=0;off+p.size()<=end-pos;off++){
                    if(p[0]>=0 && bytes[off]!=p[0])continue;
                    bool match=true;for(unsigned j=1;j<p.size();j++)if(p[j]>=0&&bytes[off+j]!=p[j]){match=false;break;}
                    if(match){found=pos+off;matches++;}
                }
            }
            if(end<=pos)break;
            pos=end;
        }
    }
    Log("SIGNATURE matches=%u address=%p pattern=%s",matches,(void*)found,originalPattern);
    return matches==1?found:0;
}
template<size_t N> static U FindBytes(const uint8_t (&bytes)[N]) {
    std::string pattern;char part[4]{};
    for(uint8_t byte:bytes){snprintf(part,sizeof(part),"%02X ",byte);pattern+=part;}
    return Find(pattern.c_str());
}
static bool Hook(U address,void* detour,void** original) {return address && MH_CreateHook((void*)address,detour,original)==MH_OK;}
static void EnsureOperaDamageHook() {
    if(operaHookAttempted)return;
    const auto module=GetModuleHandleW(L"M03.dll");
    if(!module)return;
    operaHookAttempted=true;
    if(!roulette_native::OperaBuildSupported((U)module)){
        Log("STAGE SCRIPT: unsupported M03.dll; only synchronous projectile proof available");return;
    }
    // Keep the hooked code mapped across mission changes; no files are changed.
    HMODULE pinned=nullptr;
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        (LPCWSTR)module,&pinned)){Log("STAGE SCRIPT: could not retain mission module");return;}
    const U address=(U)module+roulette_native::OperaDamageRva;
    if(!Hook(address,(void*)OnOperaDamage,(void**)&origOperaDamage)){
        Log("STAGE SCRIPT: damage hook creation failed");return;
    }
    if(MH_EnableHook((void*)address)!=MH_OK){
        MH_RemoveHook((void*)address);origOperaDamage=nullptr;
        Log("STAGE SCRIPT: damage hook activation failed");return;
    }
    Log("STAGE SCRIPT READY: fatal animation transition tracking enabled");
}
template<class Fn> static Fn Procedure(HMODULE module,const char* name) {FARPROC raw=GetProcAddress(module,name);Fn fn=nullptr;static_assert(sizeof(fn)==sizeof(raw));memcpy(&fn,&raw,sizeof(fn));return fn;}
static bool HookGraphics() {
    // Glacier's Steam x86 renderer owns the texture manager and its device.
    // Use the game device even when it already holds exclusive fullscreen.
    constexpr U renderGlobal = 0x008ABA30;
    constexpr U deviceWrapperTable = 0x0076319C;
    for (unsigned attempt = 0; attempt < 300; ++attempt) {
        const U renderer = Read(renderGlobal);
        const U textures = renderer ? Read(renderer + 0x14) : 0;
        const U wrapper = textures ? Read(textures + 0x22004) : 0;
        if (Read(wrapper) == deviceWrapperTable) {
            const U device = Read(wrapper + 4);
            const U endScene = VFunc(device, 42);
            const U reset = VFunc(device, 16);
            if (endScene && reset) {
                Log("GRAPHICS: using the game's active Direct3D 9 device");
                if (Hook(endScene, (void*)OnEndScene, (void**)&origEndScene)
                    && Hook(reset, (void*)OnReset, (void**)&origReset)) return true;
                Log("GRAPHICS: could not initialize EndScene or Reset for the game device");
                return false;
            }
        }
        Sleep(100);
    }
    Log("GRAPHICS: the supported game renderer did not expose a device within 30 seconds");
    return false;
}
static DWORD WINAPI Initialize(void*) {
    static RouletteStartupStatus startup(GetCurrentProcessId());
    wchar_t path[MAX_PATH];GetModuleFileNameW(selfModule,path,MAX_PATH);
    modDir=path;modDir=modDir.substr(0,modDir.find_last_of(L"\\/")+1);
    logFile=_wfopen((modDir+L"roulette.log").c_str(),L"a");
    Log("Hitman Roulette 0.3.11 initializing pid=%lu",GetCurrentProcessId());
    welcomeDisabled=GetPrivateProfileIntW(L"Welcome",L"Disabled",0,(modDir+L"roulette.ini").c_str())!=0;
    showWelcome=!welcomeDisabled;
    Log("WELCOME: automatic display %s",welcomeDisabled?"disabled":"enabled");
    rogueRun=roulette_rogue::RunState(LoadBestScore());
    LARGE_INTEGER counter;QueryPerformanceCounter(&counter);randomEngine.seed((uint32_t)(counter.QuadPart^GetTickCount()));
    U dataSig=Find("A1 ?? ?? ?? ?? 85 C0 56 74");
    U ref=Find("A1 ?? ?? ?? ?? 85 C0 75 ?? ?? 8B 44 24 04 8B 0D ?? ?? ?? ?? 50 E8 ?? ?? ?? ?? C3 ?? ?? ?? ?? ?? 8A 41 0C");
    U frame=Find("64 A1 ?? ?? ?? ?? 6A ?? 68 ?? ?? ?? ?? 50 64 89 25 ?? ?? ?? ?? 81 EC ?? ?? ?? ?? 56 57 8B F1 E8 ?? ?? ?? ?? D9 46 30");
    U load=Find("56 8B 74 24 08 8B C6 57 C6 01");
    U kill=Find("8B 54 24 08 56 57 8B F9 33 C0 8D 8F BC 01 00 00 39 11 74 0B");
    U fail=Find("C7 41 30 00 00 00 00 A1 ?? ?? ?? ?? 8B 88 74 69 00 00");
    U complete=Find("55 8B EC 83 E4 ?? 6A ?? 68 ?? ?? ?? ?? 64 A1 ?? ?? ?? ?? 50 64 89 25 ?? ?? ?? ?? 81 EC ?? ?? ?? ?? A1 ?? ?? ?? ?? 53 55 56 8B F1");
    U saveLoad=Find("8B 44 24 08 8B 0D 3C F8 81 00 8B 89 54 0A 00 00 56");
    U death=Find("51 8B 44 24 08 53 55 56 57 50 8B E9 E8 BF 76 E3 FF");
    U earlyCombat=Find("56 8B F1 8A 86 D5 04 00 00 84 C0 75 6E 8A 86 03 05 00 00 84 C0 74 64");
    U clockSig=Find("8B 15 ?? ?? ?? ?? 8B 92 B8 00 00 00 8A 9A BC 00 00 00 84 DB 74 15 8D 56 54");
    U statsReset=FindBytes(RouletteSA::StatsResetSignature);
    U rating=FindBytes(RouletteSA::RatingSignature);
    U specialRating=FindBytes(RouletteSA::SpecialRatingSignature);
    U bulletDamage=FindBytes(roulette_native::BulletDamageSignature);
    U otherDamage=FindBytes(roulette_native::OtherDamageSignature);
    U weaponImpact=FindBytes(roulette_native::WeaponImpactSignature);
    if(!dataSig||!ref||!frame||!load||!kill||!fail||!complete||!saveLoad||!death||!earlyCombat||!clockSig||!statsReset||!rating||!specialRating||!bulletDamage)goto error;
    // The type-registry globals below are specific to this verified Steam build.
    if(dataSig!=0x448E91 || ref!=0x4E5110 || load!=0x4668C0 || kill!=0x6ADC00 || fail!=0x6ABF00 || saveLoad!=0x6ABE00 || death!=roulette_native::CharacterKilledAddress || earlyCombat!=roulette_native::EarlyCombatDeathAddress || clockSig!=0x443295)goto error;
    if(statsReset!=RouletteSA::StatsResetSignatureAddress || rating!=RouletteSA::RatingAddress || specialRating!=RouletteSA::SpecialRatingAddress)goto error;
    if(bulletDamage!=roulette_native::BulletDamageAddress || otherDamage!=roulette_native::OtherDamageAddress || weaponImpact!=roulette_native::WeaponImpactAddress)goto error;
    for(size_t i=0;i<RouletteDisguise::kHmAsClassGetterBytes.size();++i)
        if(Read<uint8_t>(RouletteDisguise::kHmAsClassGetter+i)!=RouletteDisguise::kHmAsClassGetterBytes[i])goto error;
    for(size_t i=0;i<RouletteDisguise::kIsWearingClothesBytes.size();++i)
        if(Read<uint8_t>(RouletteDisguise::kIsWearingClothes+i)!=RouletteDisguise::kIsWearingClothesBytes[i])goto error;
    if(Read<uint32_t>(RouletteDisguise::kHmAsVtable+13*4)!=RouletteDisguise::kHmAsClassGetter)goto error;
    if(!roulette_native::TransitionBuildSupported() || !roulette_native::LoadoutBuildSupported() ||
       !roulette_native::InventoryBuildSupported())goto error;
    gameDataGlobal=Read(dataSig+1);engineDbGlobal=Read(ref+1);engineClockGlobal=Read(clockSig+2);resolveRef=(RefToPtr)ref;failMission=(FailFn)fail;
    if(!Readable(gameDataGlobal,4)||!Readable(engineDbGlobal,4)||!Readable(engineClockGlobal,4)||engineClockGlobal!=0x81F820)goto error;
    {
        wchar_t gamePath[MAX_PATH];GetModuleFileNameW(nullptr,gamePath,MAX_PATH);std::wstring dir=gamePath;dir=dir.substr(0,dir.find_last_of(L"\\/")+1);
        HMODULE dx=LoadLibraryW((dir+L"d3dx9_27.dll").c_str());if(!dx)goto error;
        createFont=Procedure<CreateFontFn>(dx,"D3DXCreateFontA");if(!createFont)goto error;
    }
    if(MH_Initialize()!=MH_OK)goto error;
    if(!Hook(frame,(void*)OnFrame,(void**)&origFrame)||!Hook(load,(void*)OnScene,(void**)&origScene)||!Hook(kill,(void*)OnKill,(void**)&origKill)||!Hook(death,(void*)OnDeath,(void**)&origDeath)||!Hook(earlyCombat,(void*)OnEarlyCombat,(void**)&origEarlyCombat)||!Hook(bulletDamage,(void*)OnBulletDamage,(void**)&origBulletDamage)||!Hook(otherDamage,(void*)OnOtherDamage,(void**)&origOtherDamage)||!Hook(weaponImpact,(void*)OnWeaponImpact,(void**)&origWeaponImpact)||!Hook(complete,(void*)OnComplete,(void**)&origComplete)||!Hook(fail,(void*)OnNativeFailure,(void**)&origFail)||!Hook(specialRating,(void*)OnSpecialRating,(void**)&origSpecialRating)||!Hook(saveLoad,(void*)OnSaveLoad,(void**)&origSaveLoad)||!HookGraphics())goto hookError;
    if(MH_EnableHook(MH_ALL_HOOKS)!=MH_OK)goto hookError;
    Log("READY: all hooks enabled. Ctrl+F9 roguelike; Ctrl+F10 panel; Ctrl+F11 normal-mode reroll.");
    SetEvent(startup.ready);
    return 0;
hookError:
    MH_DisableHook(MH_ALL_HOOKS);MH_Uninitialize();
error:
    Log("ERROR: compatibility or hook initialization failed; roulette is NOT active.");
    SetEvent(startup.failed);
    return 1;
}
BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){selfModule=module;InitializeCriticalSection(&guard);DisableThreadLibraryCalls(module);HANDLE thread=CreateThread(nullptr,0,Initialize,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
