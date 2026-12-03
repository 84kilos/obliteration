#pragma once
#include <atomic>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

// Optional aggregate CPU timings, never one log line per mesh. Player logic
// updates are explicitly not presentation frames or a GPU/FPS measurement.
namespace RenderProfile {
enum Stage {Prepare,Native,Extras,ShadowPrepare,ShadowNative,ActorTotal,ActorNative,FamilyGate,
    LookupTotal,WorldTotal,WorldNative,ModelTotal,ModelNative,PoseTotal,RootTotal,
    WoundedTerrain,WoundedContact,WoundedSpawn,GrappleEntry,CutCommit,CapBuild,
    EffectsUpdate,EffectsDraw,EffectsSetup,EffectsHook,BodyBinding,BodyRetire,AudioPlayback,CapGpuBuffer,
    BodyNativeDispatch,LogAppend,CapWarmup,CutPrepare,CutNativeSpawn,CutNativeHide,CutEquipment,CutEffects,
    CutFragmentLink,CutReport,CutFragmentMemory,BodyOwnerCheck,BodyCatalog,BodyBindingNative,
    BodyCatalogRead,BodyCatalogBytes,ActorPlayerWork,ActorWoundUpdate,ActorWoundDecision,BodyAdmission,
    CutFragmentQuery,BodyCatalogQuery,
    PairEvent,PairPose,PairModel,PairWorld,PairWorldNative,
    PairSpatial,PairCamera,PairImpact,PairRelease,PairEntry,PairCut,Count};
inline constexpr unsigned TimingOnlyMode=2;
inline bool enabled=false, intervalEnabled=false;
inline bool detailedMode(unsigned mode){return mode!=0&&mode!=TimingOnlyMode;}
inline LONGLONG frequency=0,windowStart=0;
inline LONGLONG lastGameplayUpdate=0,peakUpdateGap=0;
struct PairSample { uint16_t pose=0; float frame=0; };
inline PairSample previousPair{},peakPair{};
inline LONGLONG peakPairGap=0;
inline bool peakPairEntry=false;
inline std::array<std::atomic<unsigned long long>,Count-PairEvent> pairedUpdatePeak{};
inline std::array<unsigned long long,Count-PairEvent> slowPairedUpdate{};
inline unsigned updates=0;
inline void(*logger)(const char*)=nullptr;
inline std::array<std::atomic<unsigned long long>,Count> ticks{},calls{};
inline std::array<std::atomic<unsigned long long>,Count> peakTicks{};
inline constexpr std::array<Stage,33> intervalStages{
    ActorTotal,ActorNative,CutCommit,CapBuild,WoundedSpawn,BodyNativeDispatch,BodyBinding,
    BodyRetire,WoundedContact,GrappleEntry,EffectsUpdate,AudioPlayback,PairEntry,
    CutPrepare,CutNativeSpawn,CutNativeHide,CutEquipment,CutEffects,CutFragmentLink,CutReport,CutFragmentMemory,
    BodyOwnerCheck,BodyCatalog,BodyBindingNative,BodyCatalogRead,BodyCatalogBytes,
    ActorPlayerWork,ActorWoundUpdate,ActorWoundDecision,BodyAdmission,LogAppend,
    CutFragmentQuery,BodyCatalogQuery
};
// These are inclusive scope times on the gameplay thread. Asynchronous
// render work belongs to the aggregate profile, not this measured interval.
using IntervalWork=std::array<unsigned long long,intervalStages.size()>;
struct GameplayInterval {
    LONGLONG gap=0,end=0;
    IntervalWork work{};
};
inline thread_local IntervalWork intervalWork{};
inline GameplayInterval slowInterval{},cutInterval{},bodySpawnInterval{},bodyRetireInterval{};
inline thread_local LONGLONG lastScopedUpdate=0;
inline constexpr size_t CutCommitIndex=2,BodySpawnIndex=4,BodyRetireIndex=7;
static_assert(intervalStages[CutCommitIndex]==CutCommit&&intervalStages[BodySpawnIndex]==WoundedSpawn&&
    intervalStages[BodyRetireIndex]==BodyRetire&&intervalStages[24]==BodyCatalogRead&&
    intervalStages[26]==ActorPlayerWork&&intervalStages[30]==LogAppend&&
    intervalStages[31]==CutFragmentQuery&&intervalStages[32]==BodyCatalogQuery);
inline LONGLONG now(){LARGE_INTEGER t{};QueryPerformanceCounter(&t);return t.QuadPart;}
inline void beginGameplayInterval(bool gameplay,LONGLONG nowTicks){
    if(!intervalEnabled||!frequency)return;
    const auto gap=nowTicks-lastScopedUpdate;
    if(gameplay&&lastScopedUpdate&&gap>0&&gap<frequency/2){
        if(gap>slowInterval.gap)slowInterval={gap,nowTicks,intervalWork};
        // Retain the longest interval with cut work even below 25 ms or
        // alongside a longer interval that did not contain a cut.
        if(intervalWork[CutCommitIndex]&&gap>cutInterval.gap)
            cutInterval={gap,nowTicks,intervalWork};
        if(intervalWork[BodySpawnIndex]&&gap>bodySpawnInterval.gap)
            bodySpawnInterval={gap,nowTicks,intervalWork};
        if(intervalWork[BodyRetireIndex]&&gap>bodyRetireInterval.gap)
            bodyRetireInterval={gap,nowTicks,intervalWork};
    }
    intervalWork.fill(0);
    lastScopedUpdate=gameplay?nowTicks:0;
}
inline void beginGameplayInterval(bool gameplay){
    if(intervalEnabled&&frequency)beginGameplayInterval(gameplay,now());
}
inline void initialize(const wchar_t* directory,void(*log)(const char*)){
    const auto ini=std::wstring(directory)+L"\\Obliteration.ini";
    const auto mode=GetPrivateProfileIntW(L"Debug",L"ProfileWoundRendering",0,ini.c_str());
    enabled=detailedMode(mode);
    intervalEnabled=mode!=0;
    LARGE_INTEGER f{};
    if(!QueryPerformanceFrequency(&f)||f.QuadPart<=0){enabled=false;intervalEnabled=false;return;}
    frequency=f.QuadPart;windowStart=now();logger=log;
    if(enabled)logger("Render profiling enabled: aggregate CPU submissions and player logic updates; not presentation FPS.");
    else if(intervalEnabled)logger("Timing-only profiler enabled: gameplay intervals and scoped CPU work without per-draw diagnostics.");
}
inline void record(Stage stage,LONGLONG start,LONGLONG end){
    const auto elapsed=static_cast<unsigned long long>(end-start);
    if(enabled){
        ticks[stage].fetch_add(elapsed,std::memory_order_relaxed);
        calls[stage].fetch_add(1,std::memory_order_relaxed);
    }
    if(intervalEnabled&&(stage==ActorTotal||stage==ActorNative||stage>=WoundedTerrain)){
        for(size_t i=0;i<intervalStages.size();++i)
            if(intervalStages[i]==stage){intervalWork[i]+=elapsed;break;}
    }
    const auto peakThreshold=(stage==CapBuild||(stage>=CutPrepare&&stage<=CutEffects))?frequency/1000:frequency/200;
    if(stage>=WoundedTerrain&&(enabled||elapsed>=static_cast<unsigned long long>(peakThreshold))){
        auto peak=peakTicks[stage].load(std::memory_order_relaxed);
        while(peak<elapsed&&!peakTicks[stage].compare_exchange_weak(peak,elapsed,std::memory_order_relaxed)){}
    }
    if(stage>=PairEvent&&elapsed>=static_cast<unsigned long long>(frequency/1000)){
        auto& counter=pairedUpdatePeak[stage-PairEvent];
        auto peak=counter.load(std::memory_order_relaxed);
        while(peak<elapsed&&!counter.compare_exchange_weak(peak,elapsed,std::memory_order_relaxed)){}
    }
}
class Scope {
    Stage stage;LONGLONG start;
public:
    explicit Scope(Stage s,bool active=true):stage(s),start(active&&frequency&&
        (enabled||s>=WoundedTerrain||(intervalEnabled&&(s==ActorTotal||s==ActorNative)))?now():0){}
    ~Scope(){if(start)record(stage,start,now());}
};
inline void logGameplayInterval(const GameplayInterval& interval,const char* sample){
    char line[512];
    std::array<double,intervalStages.size()> milliseconds{};
    for(size_t i=0;i<milliseconds.size();++i)milliseconds[i]=1000.0*interval.work[i]/frequency;
    snprintf(line,sizeof(line),"Gameplay interval (inclusive scope ms): gap=%.2f actor=%.2f actor_native=%.2f cut=%.2f cap=%.2f spawn=%.2f body_native=%.2f binding=%.2f retire=%.2f contact=%.2f grapple=%.2f effects=%.2f audio=%.2f pair_entry=%.2f qpc_start=%lld qpc_end=%lld qpc_hz=%lld sample=%s",
        1000.0*interval.gap/frequency,milliseconds[0],milliseconds[1],milliseconds[2],milliseconds[3],
        milliseconds[4],milliseconds[5],milliseconds[6],milliseconds[7],milliseconds[8],milliseconds[9],
        milliseconds[10],milliseconds[11],milliseconds[12],interval.end-interval.gap,interval.end,frequency,sample);
    logger(line);
    if(interval.work[CutCommitIndex]){
        snprintf(line,sizeof(line),"Gameplay interval cut work (inclusive scope ms): prepare=%.2f fragment_spawn=%.2f branch_hide=%.2f equipment=%.2f effects=%.2f fragment_link=%.2f report=%.2f fragment_memory=%.2f fragment_query=%.2f",
            milliseconds[13],milliseconds[14],milliseconds[15],milliseconds[16],milliseconds[17],
            milliseconds[18],milliseconds[19],milliseconds[20],milliseconds[31]);
        logger(line);
    }
    if(interval.work[BodySpawnIndex]||interval.work[BodyRetireIndex]||interval.work[24]){
        snprintf(line,sizeof(line),"Gameplay interval body work (inclusive scope ms): owner=%.2f catalog=%.2f binding_native=%.2f catalog_read=%.2f catalog_bytes=%.2f catalog_query=%.2f",
            milliseconds[21],milliseconds[22],milliseconds[23],milliseconds[24],milliseconds[25],milliseconds[32]);
        logger(line);
    }
    if(interval.gap>=frequency/40&&(interval.work[26]||interval.work[27]||interval.work[28]||
       interval.work[29]||interval.work[30])){
        snprintf(line,sizeof(line),"Gameplay interval actor work (inclusive scope ms): player_work=%.2f wound_update=%.2f wound_decision=%.2f body_admission=%.2f log_append=%.2f",
            milliseconds[26],milliseconds[27],milliseconds[28],milliseconds[29],milliseconds[30]);
        logger(line);
    }
}
inline void playerUpdate(bool gameplay,PairSample pair={}){
    if(!frequency)return;
    ++updates;const auto t=now();
    const auto gap=t-lastGameplayUpdate;
    const bool uninterrupted=gameplay&&lastGameplayUpdate&&gap<frequency/2;
    if(uninterrupted&&gap>peakUpdateGap)peakUpdateGap=gap;
    if(previousPair.pose||pair.pose){
        const bool longest=uninterrupted&&gap>peakPairGap;
        for(size_t i=0;i<pairedUpdatePeak.size();++i){
            const auto sample=pairedUpdatePeak[i].exchange(0,std::memory_order_relaxed);
            if(longest)slowPairedUpdate[i]=sample;
        }
        if(longest){
            peakPairGap=gap;
            peakPairEntry=!previousPair.pose;
            peakPair=peakPairEntry?pair:previousPair;
        }
    }
    lastGameplayUpdate=gameplay?t:0;
    previousPair=gameplay?pair:PairSample{};
    if(t-windowStart<frequency*2)return;
    double peak[Count]{};
    bool slow=peakUpdateGap>frequency/30;
    for(unsigned stage=WoundedTerrain;stage<Count;++stage){
        const auto sample=peakTicks[stage].exchange(0,std::memory_order_relaxed);
        peak[stage]=1000.0*sample/frequency;
        if(stage<ActorPlayerWork)slow|=sample>=static_cast<unsigned long long>(frequency/200);
    }
    char line[512];
    if(slow){
        snprintf(line,sizeof(line),"Wounded timing (peak ms): update_gap=%.2f terrain=%.2f contact=%.2f spawn=%.2f grapple=%.2f cut=%.2f cap=%.2f effects_update=%.2f effects_draw=%.2f effects_setup=%.2f effects_hook=%.2f body_binding=%.2f body_retire=%.2f audio=%.2f cap_gpu=%.2f body_native=%.2f log_append=%.2f cap_warmup=%.2f",
            1000.0*peakUpdateGap/frequency,peak[WoundedTerrain],peak[WoundedContact],peak[WoundedSpawn],
            peak[GrappleEntry],peak[CutCommit],peak[CapBuild],peak[EffectsUpdate],peak[EffectsDraw],peak[EffectsSetup],
            peak[EffectsHook],peak[BodyBinding],peak[BodyRetire],peak[AudioPlayback],peak[CapGpuBuffer],
            peak[BodyNativeDispatch],peak[LogAppend],peak[CapWarmup]);
        logger(line);
    }
    if(peak[CutCommit]>=5||peak[CutNativeSpawn]>=5){
        snprintf(line,sizeof(line),"Cut native timing (peak ms): prepare=%.2f fragment_spawn=%.2f branch_hide=%.2f equipment=%.2f effects=%.2f",
            peak[CutPrepare],peak[CutNativeSpawn],peak[CutNativeHide],peak[CutEquipment],peak[CutEffects]);
        logger(line);
    }
    if(peakPairGap>frequency/30){
        const auto ms=[&](Stage stage){return 1000.0*slowPairedUpdate[stage-PairEvent]/frequency;};
        snprintf(line,sizeof(line),"Slow paired update (CPU peaks ms): update_gap=%.2f sample=%s pose_key=%u frame=%.1f event=%.2f pose=%.2f model=%.2f world=%.2f world_native=%.2f spatial=%.2f camera=%.2f impact=%.2f release=%.2f entry=%.2f cut=%.2f",
            1000.0*peakPairGap/frequency,peakPairEntry?"entering":"previous",static_cast<unsigned>(peakPair.pose),peakPair.frame,
            ms(PairEvent),ms(PairPose),ms(PairModel),ms(PairWorld),ms(PairWorldNative),
            ms(PairSpatial),ms(PairCamera),ms(PairImpact),ms(PairRelease),ms(PairEntry),ms(PairCut));
        logger(line);
    }
    // A 25â€“33 ms update can still be felt in steady 60 Hz combat. Keep
    // the lower threshold in the explicit profiler only.
    if(intervalEnabled){
        std::array<LONGLONG,4> reported{};
        size_t count=0;
        const auto report=[&](const GameplayInterval& interval,const char* sample){
            if(!interval.gap)return;
            for(size_t i=0;i<count;++i)if(reported[i]==interval.end)return;
            logGameplayInterval(interval,sample);
            reported[count++]=interval.end;
        };
        if(slowInterval.gap>=frequency/40)report(slowInterval,"slow");
        report(cutInterval,"cut");
        report(bodySpawnInterval,"body_spawn");
        report(bodyRetireInterval,"body_retire");
        slowInterval={};
        cutInterval={};
        bodySpawnInterval={};
        bodyRetireInterval={};
    }
    peakUpdateGap=0;
    peakPairGap=0;peakPair={};
    if(!enabled){updates=0;windowStart=t;return;}
    double ms[Count]{};unsigned long long n[Count]{};
    for(unsigned i=0;i<Count;++i){
        ms[i]=1000.0*ticks[i].exchange(0,std::memory_order_relaxed)/frequency;
        n[i]=calls[i].exchange(0,std::memory_order_relaxed);
    }
    snprintf(line,sizeof(line),"Render CPU profile: window_ms=%.1f player_updates=%u draws=%llu shadows=%llu prepare_ms=%.3f native_ms=%.3f extras_ms=%.3f shadow_prepare_ms=%.3f shadow_native_ms=%.3f",
        1000.0*(t-windowStart)/frequency,updates,n[Native],n[ShadowNative],
        ms[Prepare],ms[Native],ms[Extras],ms[ShadowPrepare],ms[ShadowNative]);
    logger(line);
    snprintf(line,sizeof(line),"Hook CPU profile (inclusive): actor_ms=%.3f actor_native_ms=%.3f family_ms=%.3f family_calls=%llu lookup_ms=%.3f lookup_calls=%llu world_ms=%.3f world_native_ms=%.3f model_ms=%.3f model_native_ms=%.3f pose_ms=%.3f root_ms=%.3f",
        ms[ActorTotal],ms[ActorNative],ms[FamilyGate],n[FamilyGate],ms[LookupTotal],n[LookupTotal],
        ms[WorldTotal],ms[WorldNative],ms[ModelTotal],ms[ModelNative],ms[PoseTotal],ms[RootTotal]);
    logger(line);
    if(n[WoundedTerrain]||n[WoundedContact]||n[WoundedSpawn]||n[GrappleEntry]||n[BodyRetire]){
        snprintf(line,sizeof(line),"Wounded CPU profile (peak call ms): terrain=%.3f/%llu contact=%.3f/%llu spawn=%.3f/%llu grapple_entry=%.3f/%llu body_native=%.3f/%llu body_binding=%.3f/%llu body_retire=%.3f/%llu",
            peak[WoundedTerrain],n[WoundedTerrain],peak[WoundedContact],n[WoundedContact],
            peak[WoundedSpawn],n[WoundedSpawn],peak[GrappleEntry],n[GrappleEntry],
            peak[BodyNativeDispatch],n[BodyNativeDispatch],peak[BodyBinding],n[BodyBinding],peak[BodyRetire],n[BodyRetire]);
        logger(line);
    }
    updates=0;windowStart=t;
}
}
