#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include <string>
#include <cstring>
#include <cstdio>
#include "wounded_behavior.h"
#include "private_pose_keys.h"
#include "actor_lifetime.h"

namespace WoundedBehavior {
template<class T> static T& at(Byte* p,size_t o){return *reinterpret_cast<T*>(p+o);}
static Host host{};
static constexpr uint8_t RightArm=2,LeftArm=4,LeftKnee=16;
static constexpr uint8_t BothArms=RightArm|LeftArm;
static constexpr float KneeCrawlStopDistance=1.25f;
static bool combinedWound(uint8_t mask){return mask==(LeftKnee|RightArm)||mask==(LeftKnee|LeftArm);}
static bool armEnabled=false,leftArmEnabled=false,kneeEnabled=false;
static bool handStrikeEnabled=false,lungeEnabled=false,kneeRehitEnabled=false,armedComboEnabled=false;
static bool kneeBlastEnabled=false,kneeShurikenEnabled=false;
static bool kneeSeverEnabled=false,kneeSettleLoaded=false,longArmLoaded=false,stockKneeIdleLoaded=false;
static bool kneeEscapeLoaded=false,stockKneeAdvanceLoaded=false;
static bool naturalKneeLandingLoaded=false,enhancedClawBackLoaded=false,enhancedClawBackLandingLoaded=false;
static bool stockKneeKatanaLoaded=false;
static bool naturalKneeBackLoaded=false;
static bool traceTransitions=false,armMovementLoaded=false;
struct Clip {
    std::vector<Byte> bytes;
    std::vector<std::array<float,2>> root;
};
enum Pose {
    ArmReaction,ArmRecovery,ArmIdle,KneeRecovery,KneeIdle,KneeAdvance,ArmStrike,KneeLunge,
    KneeHit,KneeHitRecovery,LeftArmQuick,LeftArmLong,LeftArmRecovery,LeftArmIdle,
    KatanaOpen,KatanaFollow,KatanaDouble,KatanaFinish,KneeSeverShort,KneeSeverLong,KneeSettle,
    ArmSeverLong,StockKneeIdle,KneeEscapeLanding,KneeEscapeRecovery,KneeBlastLunge,KneeShuriken,StockKneeAdvance,
    KneeNativeFrontLanding,KneeNativeFrontRecovery,StockKneeKatana,KneeNativeBackRecovery,
    ArmMoveStart,ArmMoveLoop,ArmMoveStop,ClawKickOne,ClawKickTwo,ClawKickThree,
    ClawLeftMoveStart,ClawLeftMoveLoop,ClawLeftMoveStop,ClawLeftSettle,ClawRightSettle,ClawKneeBackLanding,ClawKneeThrow,ClawRightEvade,ClawSingle,ClawEvadeFollow,PoseCount
};
static_assert(PoseCount<=64,"private pose leases fit their mask");
static bool leftClawMove(Pose pose){return pose>=ClawLeftMoveStart&&pose<=ClawLeftMoveStop;}
static bool armMovePose(Pose pose){return (pose>=ArmMoveStart&&pose<=ArmMoveStop)||leftClawMove(pose);}
static bool armMoveBrake(Pose pose){return pose==ArmMoveStop||pose==ClawLeftMoveStop;}
static bool clawSettlePose(Pose pose){return pose==ClawLeftSettle||pose==ClawRightSettle;}
static bool clawKickPose(Pose pose){return pose>=ClawKickOne&&pose<=ClawKickThree;}
struct ClawComboStep {
    Pose role;
    uint16_t carrier,motion,source,frames,hitBegin,hitEnd,nextFrame;
};
static constexpr std::array<ClawComboStep,3> ClawCombo{{
    {KatanaOpen,41,400,430,65,20,24,28},
    {KatanaFollow,42,401,431,85,32,36,38},
    {KatanaFinish,43,402,432,124,19,25,0}
}};
static const ClawComboStep* clawComboStep(Pose pose){
    for(const auto& step:ClawCombo)if(step.role==pose)return &step;
    return nullptr;
}
static bool advancingPose(Pose pose){
    return pose==KneeAdvance||pose==StockKneeAdvance||(armMovePose(pose)&&!armMoveBrake(pose));
}
static bool kneeAdvancePose(Pose pose){return pose==KneeAdvance||pose==StockKneeAdvance;}
static bool naturalKneePose(Pose pose){
    return pose==KneeNativeFrontLanding||pose==KneeNativeFrontRecovery||
        pose==KneeNativeBackRecovery||pose==ClawKneeBackLanding;
}
static bool swordComboPose(Pose pose){return pose>=KatanaOpen&&pose<=KatanaFinish;}
static bool armedPose(Pose pose){return swordComboPose(pose)||pose==ClawSingle||pose==ClawEvadeFollow;}
static bool kneeSeverPose(Pose pose){return pose==KneeSeverShort||pose==KneeSeverLong;}
static bool kneeIdlePose(Pose pose){return pose==KneeIdle||pose==StockKneeIdle;}
static bool kneeEscapePose(Pose pose){return pose==KneeEscapeLanding||pose==KneeEscapeRecovery;}
static bool kneeLungePose(Pose pose){return pose==KneeLunge||pose==KneeBlastLunge;}
static bool hasRootAdapter(Pose pose){
    return (pose>=KneeRecovery&&pose<=KneeHitRecovery)||armedPose(pose)||kneeSeverPose(pose)||
        pose==KneeSettle||pose==ArmSeverLong||pose==StockKneeIdle||kneeEscapePose(pose)||
        pose==KneeBlastLunge||pose==KneeShuriken||pose==StockKneeAdvance||naturalKneePose(pose)||
        pose==StockKneeKatana||armMovePose(pose)||clawKickPose(pose)||clawSettlePose(pose)||pose==ClawKneeThrow;
}
static std::array<Clip,PoseCount> clips;
static std::array<std::array<Clip,PoseCount>,3> clawClips;
static std::array<bool,3> clawLoaded{},familyLowLoaded{};
static std::array<bool,2> clawLowBladeLoaded{},clawRightEvadeLoaded{},clawSingleLoaded{};
static std::array<bool,2> clawEvadeFollowLoaded{};
static bool saiLowBladeLoaded=false,saiLowGrabLoaded=false;
static bool saiBackRecoveryLoaded=false;
static bool clawLowBlastLoaded=false,clawLowHoldLoaded=false;
static bool enhancedClawLowLoaded=false,clawThrowLoaded=false;
bool enhancedClawKneeReady(){return enhancedClawLowLoaded;}
static bool clawKicksLoaded=false;
static std::array<bool,2> clawStandBladeLoaded{},clawLeftMovementLoaded{},clawSettleLoaded{};
static bool clawFamily(unsigned family){return family==1||family==2;}
static Clip& poseClip(unsigned,Pose);
static uint16_t poseKey(unsigned,Pose);
static unsigned poseFamily(unsigned);
static std::array<float,2> sampleRoot(const Clip&,float);
enum class BladeKind { Katana, Sai, Claw, LeftClaw };
struct State {
    bool pending=false,reaction=false,recovery=false,recoverNow=false,keepMotion=false;
    bool advance=false,collapse=false,combinedKneeEntry=false,combinedReactionSeen=false;
    bool restrictionLogged=false,armedRecovered=false;
    uint64_t reportedPoses=0;
    unsigned pendingUpdates=0,kneeHitWindow=0;
    unsigned strikeCooldown=0,strikeStartupUpdates=0,decisionDelay=0;
    Pose queuedStrike=PoseCount,queuedArmed=PoseCount,queuedArmMove=PoseCount;
    Pose queuedKneeEscape=PoseCount,queuedClawSettle=PoseCount;
    uint16_t armedAction=65535,armedMotion=65535;
    unsigned katanaSlot=64;
    uint64_t katanaGeneration=0;
    Pose leftArmReaction=PoseCount,kneeSeverReaction=PoseCount;
    bool longArmReaction=false;
    bool externalBladeActive=false;
    BladeKind bladeKind=BladeKind::Katana;
    uint16_t tracedRequest=65535,tracedKey=65535;
    uint16_t nativeKneeSelection=65535;
    std::size_t lowSwordAudioCursor=0;
    uint16_t reactionAction=65535,reactionMotion=65535;
    bool settleBeforeCollapse=false;
    Byte index=0,wound=0;uintptr_t resource=0;Byte* model=nullptr;
    uint64_t generation=0;
    Pose rootPose=PoseCount;
    float rootFrame=1.0f,movementFrame=1.0f;
    float pursuitYaw=0;
    bool pursuitStarted=false;
    bool kneeSettled=false,kneeRehit=false,clawThrowReleased=false;
    std::size_t armedAudioCursor=0;
};
static std::array<State,64> states{};
static std::array<uint32_t,64> groundedHitSequences{};
static bool usesLowPosture(uint8_t wound,const State& state){
    // Preserve the injured leg's posture if this wound order has no mapped
    // continuation. Only the authored arm-first chain owns collapse 152.
    return wound==LeftKnee||wound==Wounds::DisarmedKneeWound||
        (combinedWound(wound)&&!state.combinedKneeEntry);
}
// Retain lookup ownership after interruption until process exit, but do not
// intercept private keys for actors that never received one of our scripts.
static std::array<std::array<uint64_t,64>,4> poseLeases{};
static Byte* actor(unsigned slot){return host.image+0xcc0ab0+slot*0x2890;}
static uint32_t word(const std::vector<Byte>& b,size_t o){uint32_t v;memcpy(&v,b.data()+o,4);return v;}
// Reserved keys never fall through to the retail bank while an interrupted
// private pose is still being evaluated. Buffers live until process exit.
static constexpr uint16_t keys[PoseCount]={
    PrivatePose::WoundReaction,PrivatePose::WoundRecovery,PrivatePose::WoundStance,
    PrivatePose::WoundKneeRecovery,PrivatePose::WoundKneeIdle,PrivatePose::WoundKneeAdvance,
    PrivatePose::WoundArmStrike,PrivatePose::WoundKneeLunge,
    PrivatePose::WoundKneeHit,PrivatePose::WoundKneeHitRecovery,
    PrivatePose::LeftArmReactQuick,PrivatePose::LeftArmReactLong,
    PrivatePose::LeftArmRecovery,PrivatePose::LeftArmStance,
    PrivatePose::WoundedKatanaOpen,PrivatePose::WoundedKatanaFollow,
    PrivatePose::WoundedKatanaDouble,PrivatePose::WoundedKatanaFinish,
    PrivatePose::KneeSeverShort,PrivatePose::KneeSeverLong,
    PrivatePose::UnarmedKneeSettle,
    PrivatePose::ArmSeverLong,
    PrivatePose::StockKneeIdle,
    PrivatePose::KneeEscapeLanding,PrivatePose::KneeEscapeRecovery,PrivatePose::KneeBlastLunge,
    PrivatePose::StockKneeShuriken,PrivatePose::StockKneeAdvance,
    PrivatePose::KneeNativeFrontLanding,PrivatePose::KneeNativeFrontRecovery,
    PrivatePose::StockKneeKatana,
    PrivatePose::KneeNativeBackRecovery,
    PrivatePose::ArmMoveStart,PrivatePose::ArmMoveLoop,PrivatePose::ArmMoveStop
    // The remaining poses have their own Claw-family leases.
};
static uint16_t scripts[PoseCount][44]={
    {3,keys[ArmReaction],1,2,10,65535},
    {3,keys[ArmRecovery],3,2,10,65535},
    {3,keys[ArmIdle],5,2,10,7,65535},
    {3,keys[KneeRecovery],1,2,10,65535},
    {3,keys[KneeIdle],1,2,10,7,65535},
    {3,keys[KneeAdvance],1,2,10,65535},
    {3,keys[ArmStrike],3,2,10,65535},
    {3,keys[KneeLunge],3,2,10,65535},
    {3,keys[KneeHit],1,2,10,65535},
    {3,keys[KneeHitRecovery],1,2,10,65535},
    {3,keys[LeftArmQuick],1,2,10,65535},
    {3,keys[LeftArmLong],1,2,10,65535},
    {3,keys[LeftArmRecovery],3,2,10,65535},
    {3,keys[LeftArmIdle],5,2,10,7,65535},
    // Source 1096 scripts 400..403. The first owned blade remains native to
    // Sigma 1. Its mode 1 starts the native katana attack, mode 0 stops it.
    {3,keys[KatanaOpen],3,2,10,0,12,19,0,0,21,1,0,13,0,1,
        0,22,13,0,0,19,0,0,21,0,0,0,24,8,65535},
    {3,keys[KatanaFollow],1,2,10,0,14,19,0,0,21,1,0,13,0,1,
        0,17,13,0,0,13,0,1,0,22,8,0,24,13,0,0,19,0,0,21,0,0,65535},
    {3,keys[KatanaDouble],1,2,10,0,19,19,0,0,21,1,0,13,0,1,
        0,21,13,0,0,0,22,13,0,1,0,24,13,0,0,19,0,0,21,0,0,0,25,8,65535},
    {3,keys[KatanaFinish],1,2,10,0,18,19,0,0,21,1,0,13,0,1,
        0,24,13,0,0,19,0,0,21,0,0,65535},
    {3,keys[KneeSeverShort],1,2,10,65535},
    {3,keys[KneeSeverLong],1,2,10,65535},
    {3,keys[KneeSettle],1,2,10,65535},
    {3,keys[ArmSeverLong],1,2,10,65535},
    {3,keys[StockKneeIdle],1,2,10,7,65535},
    {3,keys[KneeEscapeLanding],1,2,10,65535},
    {3,keys[KneeEscapeRecovery],1,2,10,65535},
    {3,keys[KneeBlastLunge],3,2,10,65535},
    {3,keys[KneeShuriken],3,2,10,65535},
    {3,keys[StockKneeAdvance],3,2,10,65535},
    {3,keys[KneeNativeFrontLanding],1,2,10,65535},
    {3,keys[KneeNativeFrontRecovery],1,2,10,65535},
    // Original193: owned blade active at26 and stopped at30. Sigma1's
    // already-owned katana uses its verified native mode1/0 adapter.
    {3,keys[StockKneeKatana],3,2,10,13,0,0,0,26,19,0,0,21,1,0,13,0,1,
        0,30,13,0,0,65535},
    {3,keys[KneeNativeBackRecovery],1,2,10,65535},
    {3,keys[ArmMoveStart],1,2,10,65535},
    {3,keys[ArmMoveLoop],1,2,10,65535},
    {3,keys[ArmMoveStop],1,2,10,65535},
};
static constexpr unsigned ArmedReady[]={24,22,25,79};
static constexpr unsigned ArmedStop[]={22,24,24,24};
static constexpr unsigned ArmedStart[]={12,14,19,18};

static bool loadInto(const std::wstring& path,Clip& clip,Pose id,unsigned resource,unsigned pose,unsigned frames){
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(f==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};DWORD got=0;
    bool ok=GetFileSizeEx(f,&size)&&size.QuadPart==208+44*frames*4;
    if(ok){clip.bytes.resize(static_cast<size_t>(size.QuadPart));
        ok=ReadFile(f,clip.bytes.data(),static_cast<DWORD>(clip.bytes.size()),&got,nullptr)&&got==clip.bytes.size();}
    CloseHandle(f);if(!ok)return false;
    const auto& b=clip.bytes;
    if(memcmp(b.data(),"SGA1",4)||word(b,4)!=1||word(b,8)!=44||word(b,12)!=frames||
       word(b,16)!=resource||word(b,20)!=pose||word(b,24)!=32||word(b,28))return false;
    if(hasRootAdapter(id))clip.root.resize(frames);
    for(unsigned c=0;c<44;c++){
        size_t field=32+c*4,offset=208+c*frames*4;
        if(word(b,field)!=(0x80000000u|static_cast<uint32_t>(offset-field)))return false;
        for(unsigned frame=0;frame<frames;frame++){
            uint16_t flags;memcpy(&flags,b.data()+offset+frame*4,2);
            if((flags&0xfff)!=(frame+1==frames?0:5))return false;
            if(hasRootAdapter(id)&&(c==0||c==2)){
                uint16_t low;memcpy(&low,b.data()+offset+frame*4+2,2);
                int32_t value=((flags>>12)*65536u)+low;
                if(value&0x80000)value-=0x100000;
                const float sample=value/10000.0f;
                const float limit=(id==ArmStrike||kneeLungePose(id)||id==ArmSeverLong||armedPose(id)||
                    id==StockKneeKatana||armMovePose(id)||clawKickPose(id))?4.0f:
                    kneeSeverPose(id)?2.0f:1.0f;
                if(std::abs(sample)>limit)return false;
                clip.root[frame][c/2]=sample;
            }
        }
    }
    return true;
}
static bool load(const std::wstring& path,Pose id,unsigned resource,unsigned pose,unsigned frames){
    return loadInto(path,clips[id],id,resource,pose,frames);
}
static unsigned slotOf(Byte* a){
    auto first=reinterpret_cast<uintptr_t>(actor(0)),address=reinterpret_cast<uintptr_t>(a);
    if(address<first||address-first>=64*0x2890u||(address-first)%0x2890u)return 64;
    return static_cast<unsigned>((address-first)/0x2890u);
}
static bool stockSwordNinja(Byte* a){
    const auto slot=slotOf(a);
    return slot>0&&slot<64&&(host.stockSwordNinja?host.stockSwordNinja(slot):at<uint16_t>(a,0x2810)==14);
}
static const WoundedContract::Actions& nativeActions(Byte* a){
    const auto slot=slotOf(a);
    if(host.actions&&slot>0&&slot<64){
        if(const auto result=host.actions(slot))return *result;
    }
    // Retain the accepted legacy Yonin low-pose route for old hosts/tests.
    return at<uint16_t>(a,0x2810)==23?WoundedContract::Sai:WoundedContract::Sword;
}
static uint16_t crawlAction(Byte* a){return nativeActions(a).crawl;}
static uint16_t recoveryAction(Byte* a){return nativeActions(a).recovery;}
static uint16_t strikeAction(Byte* a){return nativeActions(a).strike;}
static uint16_t strikeMotion(Byte* a){return nativeActions(a).strikeMotion;}
static bool recoveryRow(Byte* a,const Byte* row,bool exactFlags=true){
    const auto& native=nativeActions(a);
    return row&&at<uint16_t>(const_cast<Byte*>(row),0)==0&&at<uint16_t>(const_cast<Byte*>(row),2)==799&&
        !at<uint16_t>(const_cast<Byte*>(row),4)&&row[6]==native.recoveryCategory&&(!exactFlags||row[7]==2);
}
static unsigned poseFamily(unsigned slot){
    if(!host.actions||slot==0||slot>=64)return 0;
    const auto contract=host.actions(slot);
    const unsigned family=contract==&WoundedContract::Claw?1:
        contract==&WoundedContract::EnhancedClaw?2:contract==&WoundedContract::Sai?3:0;
    if(!family)return 0;
    const auto wound=host.woundMask(slot);
    if(wound==LeftKnee||combinedWound(wound))
        return familyLowLoaded[family-1]?family:0;
    return clawLoaded[family-1]&&(wound==RightArm||wound==LeftArm)?family:0;
}
static Clip& poseClip(unsigned slot,Pose pose){
    const auto family=poseFamily(slot);
    return family?clawClips[family-1][pose]:clips[pose];
}
static uint16_t familyPoseKey(unsigned family,Pose pose){
    if(pose==ClawKneeBackLanding)return family==2?PrivatePose::EnhancedClawKneeBackLanding:0;
    if(pose==ClawKneeThrow)return family==2?PrivatePose::EnhancedClawKneeThrow:0;
    if(pose==ClawRightEvade)return clawFamily(family)?PrivatePose::ClawRightEvadeBase+family-1:0;
    if(pose==ClawSingle)return clawFamily(family)?PrivatePose::ClawSingleBase+family-1:0;
    if(pose==ClawEvadeFollow)return clawFamily(family)?PrivatePose::ClawEvadeFollowBase+family-1:0;
    if(leftClawMove(pose))
        return clawFamily(family)?static_cast<uint16_t>(
            PrivatePose::ClawLeftApproachBase+3*(family-1)+pose-ClawLeftMoveStart):0;
    if(clawSettlePose(pose))
        return clawFamily(family)?static_cast<uint16_t>(
            PrivatePose::ClawArmSettleBase+2*(family-1)+pose-ClawLeftSettle):0;
    return family?static_cast<uint16_t>((family==1?PrivatePose::ClawWoundBase:
        family==2?PrivatePose::EnhancedClawWoundBase:PrivatePose::SaiWoundBase)+pose):keys[pose];
}
static uint16_t poseKey(unsigned slot,Pose pose){
    return familyPoseKey(poseFamily(slot),pose);
}
static std::array<std::array<std::array<uint16_t,44>,PoseCount>,3> clawScripts;
static bool pursuingNinja(Byte* a){return stockSwordNinja(a)||poseFamily(slotOf(a));}
static uint8_t livingWound(unsigned slot){
    if((!armEnabled&&!leftArmEnabled&&!kneeEnabled)||slot==0||slot>=64)return 0;
    auto a=actor(slot);
    if(a[0x282a]!=0||a[0x288c]>=32||a[0x284b]!=15||
       !at<uint16_t>(host.image+0xd63000+a[0x288c]*0x240,0x76))return 0;
    const auto kind=at<uint16_t>(a,0x2810);
    const auto mask=host.woundMask(slot);
    if(!mask)return 0; // Healthy actors need no family/pose qualification.
    if(poseFamily(slot)){
        if(kneeEnabled&&(mask==LeftKnee||combinedWound(mask)))return mask;
        return ((armEnabled&&mask==RightArm)||(leftArmEnabled&&mask==LeftArm))?mask:0;
    }
    if(kneeEnabled&&mask==LeftKnee&&(stockSwordNinja(a)||kind==23||kind==68))return mask;
    if((stockSwordNinja(a)||kind==68)&&((armEnabled&&mask==RightArm)||(leftArmEnabled&&mask==LeftArm)))
        return mask;
    if(stockSwordNinja(a)&&armEnabled&&mask==BothArms)return mask;
    return stockSwordNinja(a)&&kneeEnabled&&(combinedWound(mask)||mask==Wounds::DisarmedKneeWound)?mask:0;
}
static bool same(unsigned slot,uint8_t wound){
    if(!wound)return false;
    auto a=actor(slot);auto& s=states[slot];
    return wound==s.wound&&ActorLifetime::generation(slot)==s.generation&&
        a[0x288c]==s.index&&at<uintptr_t>(a,0x26d0)==s.resource&&at<Byte*>(a,0x26e8)==s.model;
}
static bool sameHeldBlade(unsigned slot,const State& s){
    if(s.katanaSlot>=64)return false;
    const auto owner=s.bladeKind==BladeKind::LeftClaw?host.ownedLeftClaw:
        s.bladeKind==BladeKind::Claw?host.ownedClaw:
        s.bladeKind==BladeKind::Sai?host.ownedSai:host.ownedKatana;
    const auto owned=owner?owner(slot):64;
    return owned==s.katanaSlot&&
        ActorLifetime::generation(s.katanaSlot)==s.katanaGeneration;
}
bool leftClawFollowReady(unsigned slot){
    const auto family=poseFamily(slot);
    return clawFamily(family)&&clawEvadeFollowLoaded[family-1];
}
static auto externalBladeMode(const State& s){
    return s.bladeKind==BladeKind::LeftClaw?host.leftClawMode:s.bladeKind==BladeKind::Claw?host.clawMode:
        s.bladeKind==BladeKind::Sai?host.saiMode:nullptr;
}
static void stopExternalBlade(unsigned slot,State& s){
    if(!s.externalBladeActive)return;
    const auto mode=externalBladeMode(s);
    if(mode&&same(slot,s.wound)&&sameHeldBlade(slot,s))
        mode(slot,s.katanaSlot,s.katanaGeneration,0);
    s.externalBladeActive=false;
}
static void stopArmedCombo(unsigned slot,State& s){
    stopExternalBlade(slot,s);
    bool stop=false;
    if(swordComboPose(s.rootPose)&&same(slot,LeftArm)&&sameHeldBlade(slot,s)){
        auto animation=host.animation(slot);
        const auto index=s.rootPose-KatanaOpen;
        const auto frame=at<float>(animation,0x2680);
        stop=at<uint16_t>(animation,0x25f6)==poseKey(slot,s.rootPose)&&
            frame>=ArmedStart[index]&&frame<ArmedStop[index];
    }
    if(s.rootPose==StockKneeKatana&&same(slot,LeftKnee)&&sameHeldBlade(slot,s)){
        const auto animation=host.animation(slot);
        const auto frame=at<float>(animation,0x2680);
        stop=at<uint16_t>(animation,0x25f6)==poseKey(slot,StockKneeKatana)&&frame>=26&&frame<30;
    }
    if(armedPose(s.rootPose)||s.rootPose==StockKneeKatana)s.rootPose=PoseCount;
    s.queuedArmed=PoseCount;
    if(stop&&s.bladeKind==BladeKind::Katana&&host.stopKatana)host.stopKatana(slot);
}
void cancel(unsigned slot){
    if(slot<64){
        auto& s=states[slot];
        stopArmedCombo(slot,s);
        s.pending=s.reaction=s.recovery=s.recoverNow=s.keepMotion=s.advance=s.collapse=false;
        s.combinedKneeEntry=s.combinedReactionSeen=false;
        s.rootPose=s.queuedStrike=s.queuedArmMove=PoseCount;
        s.queuedKneeEscape=s.queuedClawSettle=PoseCount;
        s.katanaSlot=64;
        s.katanaGeneration=0;
        s.nativeKneeSelection=65535;
        s.kneeSeverReaction=PoseCount;
        s.settleBeforeCollapse=false;
        s.longArmReaction=false;
        s.kneeRehit=false;
        s.kneeHitWindow=0;
    }
}
void notifyInjury(unsigned slot,uint16_t sourceReaction){
    const auto wound=livingWound(slot);
    if(!wound)return;
    auto a=actor(slot);auto& s=states[slot];
    if(kneeRehitEnabled&&combinedWound(wound)&&same(slot,LeftKnee)&&
       (s.kneeHitWindow||(s.rootPose==KneeHit&&s.recovery))){
        // The damage path already selected or reserved a low reaction for
        // this same hit. Adding the arm wound must preserve that ordering.
        s.wound=wound;
        return;
    }
    const bool afterArm=(s.wound==RightArm||s.wound==LeftArm)&&same(slot,s.wound);
    stopArmedCombo(slot,s);
    s=State{};
    s.combinedKneeEntry=afterArm&&combinedWound(wound)&&(sourceReaction==1088||sourceReaction==1089);
    s.longArmReaction=longArmLoaded&&wound==RightArm&&
        (((sourceReaction==695||sourceReaction==687)&&stockSwordNinja(a))||
         (poseFamily(slot)==1&&sourceReaction==482)||(poseFamily(slot)==2&&sourceReaction==490)||(poseFamily(slot)==3&&sourceReaction==494));
    if(wound==LeftArm){
        if(poseFamily(slot))s.leftArmReaction=
            ((poseFamily(slot)==1&&sourceReaction==481)||(poseFamily(slot)==2&&sourceReaction==489)||(poseFamily(slot)==3&&sourceReaction==493))?
                LeftArmLong:LeftArmQuick;
        // Sigma 2 row 696 and World dual-sword row 688 both play shared 500.
        else if(sourceReaction==696||sourceReaction==688)s.leftArmReaction=LeftArmQuick;
        // World Flail row 686 and Sigma 2 row 694 both play shared 504.
        else if(sourceReaction==694||sourceReaction==686)s.leftArmReaction=LeftArmLong;
    }
    const bool stockCombinedEntry=s.combinedKneeEntry&&kneeSettleLoaded&&host.ownedKatana&&
        (host.ownedKatana(slot)<64)==(wound==(LeftArm|LeftKnee));
    const auto family=poseFamily(slot);
    const bool familyKneeEntry=family&&afterArm&&combinedWound(wound);
    if(kneeSeverEnabled&&(wound==LeftKnee||stockCombinedEntry||familyKneeEntry)){
        switch(family){
            case 1:
                if(sourceReaction==836||sourceReaction==878)s.kneeSeverReaction=KneeSeverShort;
                else if(sourceReaction==835)s.kneeSeverReaction=KneeSeverLong;
                break;
            case 2:
                if(sourceReaction==846||sourceReaction==888)s.kneeSeverReaction=KneeSeverShort;
                else if(sourceReaction==845)s.kneeSeverReaction=KneeSeverLong;
                break;
            case 3:
                if(sourceReaction==859||sourceReaction==901)s.kneeSeverReaction=KneeSeverShort;
                else if(sourceReaction==858)s.kneeSeverReaction=KneeSeverLong;
                break;
            default:
                if(stockSwordNinja(a)&&(sourceReaction==1089||sourceReaction==1037||sourceReaction==1079||sourceReaction==1131))
                    s.kneeSeverReaction=KneeSeverShort; // Shared 501, including the 551 Lunar entry.
                else if(stockSwordNinja(a)&&(sourceReaction==1088||sourceReaction==1036))
                    s.kneeSeverReaction=KneeSeverLong; // Sigma 2 and World shared 505.
                break;
        }
    }
    s.pending=wound==RightArm||wound==LeftKnee||wound==Wounds::DisarmedKneeWound||s.combinedKneeEntry||
        s.leftArmReaction!=PoseCount||s.kneeSeverReaction!=PoseCount;
    s.index=a[0x288c];s.resource=at<uintptr_t>(a,0x26d0);s.model=at<Byte*>(a,0x26e8);
    s.wound=wound;s.generation=ActorLifetime::generation(slot);
}
uint32_t groundedHitSequence(unsigned slot){return slot<64?groundedHitSequences[slot]:0;}
void notifyDamage(unsigned slot,std::optional<uint32_t> priorGroundedHit){
    if(slot>=states.size())return;
    auto& s=states[slot];
    const auto pose=s.rootPose;
    if(pose==KneeHit&&s.recovery&&priorGroundedHit&&
       groundedHitSequences[slot]!=*priorGroundedHit&&same(slot,livingWound(slot))){
        // Some native damage calls commit the low hit before returning. Let
        // that exact new hit keep the recovery it already scheduled.
        return;
    }
    const bool keepLow=ownsKneeDecision(slot)&&!kneeLungePose(pose);
    const auto wound=livingWound(slot);
    const bool kneeHit=kneeRehitEnabled&&same(slot,wound)&&usesLowPosture(wound,s);
    // Revoke any queued strike immediately. A low pose still owns the standing
    // action filter while the native damage event waits to commit its reaction.
    cancel(slot);
    if(keepLow)s.rootPose=pose;
    // A second real hit can arrive before the first recovery settles. Wait
    // for that hit's ordinary grounded reaction rather than standing up.
    if(kneeHit)s.kneeHitWindow=12;
}
void beforeActorUpdate(unsigned slot){
    if(slot==0||slot>=64||(!armEnabled&&!leftArmEnabled&&!kneeEnabled))return;
    auto& s=states[slot];
    // Injury notification owns admission. Untracked actors have no wound
    // clocks or weapon lease to advance or retire on this update.
    if(!s.wound)return;
    if(!same(slot,livingWound(slot))){stopArmedCombo(slot,s);s=State{};return;}
    // A bounded admission lease, not a timer that fabricates a reaction. An
    // unsupported/delayed contact must not arm an unrelated hit much later.
    s.nativeKneeSelection=65535;
    if(s.pending&&++s.pendingUpdates>120)s.pending=s.combinedKneeEntry=false;
    if(s.kneeHitWindow)--s.kneeHitWindow;
    if(s.strikeCooldown)--s.strikeCooldown;
    if(s.decisionDelay)--s.decisionDelay;
    if(s.queuedStrike!=PoseCount&&++s.strikeStartupUpdates>12)s.queuedStrike=PoseCount;
}
void advanceAudio(unsigned slot){
    if(slot==0||slot>=64)return;
    auto& s=states[slot];
    if(!s.wound)return;
    const auto wound=livingWound(slot);
    if(!same(slot,wound))return;
    const auto pose=s.rootPose;
    if(host.clawAttackAudio){
        const auto step=s.bladeKind==BladeKind::Claw&&wound==LeftArm?clawComboStep(pose):nullptr;
        const auto family=poseFamily(slot);
        const bool strike=wound==RightArm&&family==1&&clawKickPose(pose)&&host.ownsBodyStrike&&
            host.ownsBodyStrike(slot);
        const bool single=pose==ClawSingle&&wound==LeftArm&&s.bladeKind==BladeKind::Claw;
        const bool evadeFollow=pose==ClawEvadeFollow&&wound==RightArm&&s.bladeKind==BladeKind::LeftClaw;
        if(((step||single||evadeFollow)&&clawFamily(family)&&sameHeldBlade(slot,s))||strike){
            const auto a=actor(slot),animation=host.animation(slot);
            const auto frame=at<float>(animation,0x2680);
            if(at<uint16_t>(a,0x2818)==(strike?strikeAction(a):s.armedAction)&&
               at<uint16_t>(a,0x2824)==(strike?strikeMotion(a):s.armedMotion)&&
               !animation[0x25f8]&&at<uint16_t>(animation,0x25f6)==poseKey(slot,pose)&&
               std::isfinite(frame)&&frame>=1){
                const unsigned timeline=strike?6606+(pose-ClawKickOne):
                    single?6609:evadeFollow?6610:
                    6600+(family-1)*ClawCombo.size()+(step-ClawCombo.data());
                host.clawAttackAudio(timeline,frame,s.armedAudioCursor);
            }
        }
    }
    if((wound!=LeftKnee&&wound!=LeftArm)||s.bladeKind==BladeKind::Claw||s.bladeKind==BladeKind::LeftClaw)return;
    const bool low=s.rootPose==StockKneeKatana&&wound==LeftKnee&&host.stockKneeKatanaAudio;
    const bool armed=armedPose(s.rootPose)&&wound==LeftArm&&
        stockSwordNinja(actor(slot))&&host.armedKatanaAudio;
    if((!low&&!armed)||!sameHeldBlade(slot,s))return;
    auto a=actor(slot);auto animation=host.animation(slot);
    const float frame=at<float>(animation,0x2680);
    if(at<uint16_t>(a,0x2818)==s.armedAction&&at<uint16_t>(a,0x2824)==s.armedMotion&&
       !animation[0x25f8]&&at<uint16_t>(animation,0x25f6)==poseKey(slot,s.rootPose)&&
       std::isfinite(frame)&&frame>=1){
        if(low)host.stockKneeKatanaAudio(slot,frame,s.lowSwordAudioCursor);
        else host.armedKatanaAudio(slot,s.rootPose-KatanaOpen,frame,s.armedAudioCursor);
    }
}
void advanceBladeContact(unsigned slot){
    if(!slot||slot>=64)return;
    auto& s=states[slot];
    const auto setMode=externalBladeMode(s);
    if(!setMode)return;
    const auto wound=livingWound(slot);
    const bool leftClaw=s.bladeKind==BladeKind::LeftClaw;
    const bool claw=s.bladeKind==BladeKind::Claw||leftClaw;
    const auto family=poseFamily(slot);
    if((claw?!clawFamily(family):family!=3)||!same(slot,wound)||!sameHeldBlade(slot,s))return;
    const auto pose=s.rootPose;
    const bool single=claw&&wound==LeftArm&&pose==ClawSingle;
    const bool evadeFollow=leftClaw&&wound==RightArm&&pose==ClawEvadeFollow;
    const auto clawStep=claw&&wound==LeftArm?clawComboStep(pose):nullptr;
    if(claw&&!clawStep&&!single&&!evadeFollow&&(pose!=StockKneeKatana||wound!=LeftKnee))return;
    if(pose!=ArmStrike&&pose!=StockKneeKatana&&!armedPose(pose))return;
    auto a=actor(slot);const auto animation=host.animation(slot);
    const auto frame=at<float>(animation,0x2680);
    const auto expectedAction=pose==ArmStrike?strikeAction(a):s.armedAction;
    const auto expectedMotion=pose==ArmStrike?strikeMotion(a):s.armedMotion;
    if(at<uint16_t>(a,0x2818)!=expectedAction||at<uint16_t>(a,0x2824)!=expectedMotion||
       animation[0x25f8]||at<uint16_t>(animation,0x25f6)!=poseKey(slot,pose)||
       !std::isfinite(frame)||frame<1){
        if(claw)stopExternalBlade(slot,s);
        return;
    }
    // The actual held blade retains its native collision and damage.
    bool active=false;
    if(single)active=frame>=15&&frame<20;
    else if(evadeFollow)active=frame>=20&&frame<(family==2?26:25);
    else if(clawStep){
        const auto hitEnd=family==2&&pose==KatanaFinish?22:clawStep->hitEnd;
        // The second native activation uses the same surviving right-hand
        // item after the original 432 contact has gone idle.
        active=(frame>=clawStep->hitBegin&&frame<hitEnd)||
            (pose==KatanaFinish&&frame>=37&&frame<42);
    }
    else if(pose==ArmStrike)active=frame>=39&&frame<43;
    else if(pose==StockKneeKatana)active=claw?(frame>=30&&frame<36):(frame>=26&&frame<30);
    else if(pose==KatanaOpen)active=frame>=12&&frame<22;
    else if(pose==KatanaFollow)active=(frame>=13&&frame<16)||(frame>=17&&frame<22);
    else if(pose==KatanaDouble)active=frame>=25&&frame<28;
    else if(pose==KatanaFinish)active=frame>=25&&frame<45;
    if(active!=s.externalBladeActive&&setMode(slot,s.katanaSlot,s.katanaGeneration,active?1:0))
        s.externalBladeActive=active;
}
static bool matches(const Byte* row,uint16_t fallback,uint16_t script,uint8_t category,uint8_t flags){
    if(!row)return false;
    uint16_t fields[3];memcpy(fields,row,sizeof(fields));
    return fields[0]==fallback&&fields[1]==script&&!fields[2]&&row[6]==category&&row[7]==flags;
}

static uint16_t* clawRightEvadeScript(Byte* animation,unsigned family){
    // Full stock script63 is identical in banks 154, 184 and 3367.
    // Preserve all native frame markers and commands after the pose initializer.
    static constexpr std::array<uint16_t,15> original{
        3,63,1,2,10,0,6,14,0x2100,0x1101,0,25,0,27,65535};
    static auto adapted=[]{
        std::array<std::array<uint16_t,original.size()>,2> scripts{original,original};
        for(unsigned i=0;i<scripts.size();++i){
            scripts[i][1]=PrivatePose::ClawRightEvadeBase+i;
            scripts[i][2]=3;
        }
        return scripts;
    }();
    const auto native=at<uint16_t*>(animation,0x25d0);
    // The alternate banks contain a short placeholder which ends at word 5.
    if(!native||native!=at<uint16_t*>(animation,0x25e8)||
       memcmp(native,original.data(),6*sizeof(uint16_t))||
       memcmp(native+6,original.data()+6,(original.size()-6)*sizeof(uint16_t)))return nullptr;
    return adapted[family-1].data();
}

static bool forwardStep(uint16_t action,const Byte* row){
    // Genin 1819/139 forward step, charge and walk. The script numbers
    // and fallback chain are resource-local.
    switch(action){
        case 3:return matches(row,0,6,9,2);
        case 4:return matches(row,0,7,9,2);
        case 5:return matches(row,6,80,40,2);
        case 6:return matches(row,6,90,40,2);
        case 16:return matches(row,17,100,24,2);
        case 17:return matches(row,17,101,24,2);
        case 18:return matches(row,0,102,24,2);
        default:return false;
    }
}

static bool lateralOrBackStep(uint16_t action,const Byte* row){
    static constexpr uint16_t scripts[]={106,107,108,112,113,114,118,119,120};
    static constexpr uint16_t fallbacks[]={20,20,0,23,23,0,26,26,0};
    if(action<19||action>27)return false;
    return matches(row,fallbacks[action-19],scripts[action-19],24,2);
}

static bool katanaAction(uint16_t requested,const Byte* r){
    // Genin 1819 uses the owned katana from these standing motion scripts.
    static constexpr uint16_t motions[]={400,400,401,401,402,402,403,403,402,403,404,
        410,410,411,411,412,412,414,414,413,414,415,415,416,416};
    if(!r||requested<52||requested>80)return false;
    uint16_t fields[3];memcpy(fields,r,sizeof(fields));
    if(fields[2])return false;
    if(requested>=77)return fields[0]==271&&fields[1]==450&&r[6]==36;
    return fields[0]==0&&fields[1]==motions[requested-52];
}

static bool standingAction(uint16_t action,const Byte* row){
    static constexpr uint16_t motions[]{60,63,66,69};
    if(action>=8&&action<=15)return matches(row,0,motions[(action-8)%4],action<12?24:69,2);
    static constexpr uint16_t evasions[]{51,54,52,58,59,426,426,421,423,451,451,436,437};
    static constexpr uint8_t categories[]{48,48,48,48,50,14,14,48,48,36,36,48,48};
    if(action>=28&&action<=40)return matches(row,action==32?6:0,evasions[action-28],categories[action-28],2);
    // The following standing strikes also activate the genin's slot-0 blade.
    static constexpr uint16_t strikes[]{460,465,461,466,464,433,434,435,462,467,433};
    static constexpr uint16_t fallbacks[]{0,0,0,0,0,6,6,6,279,279,271};
    return action>=84&&action<=94&&
        matches(row,fallbacks[action-84],strikes[action-84],action<=91?17:94,2);
}

static bool otherBladeAction(uint16_t action,const Byte* row){
    // These 139 scripts also issue owned-slot-0 mode requests. This includes
    // the 451 defense/counter sequence, outside the ordinary katana range.
    if(action==37||action==38||(action>=84&&action<=94))return standingAction(action,row);
    if(action==36)return matches(row,0,423,48,2);
    if(action==277)return matches(row,271,422,91,2);
    return (action==281||action==282)&&matches(row,283,424,91,2);
}

static bool yoninForward(uint16_t action,const Byte* row){
    switch(action){
        case 4:return matches(row,0,6,9,2);
        case 5:return matches(row,0,7,9,2);
        case 6:return matches(row,7,80,40,2);
        case 7:return matches(row,7,90,40,2);
        case 27:return matches(row,28,100,24,2);
        case 28:return matches(row,28,101,24,2);
        case 29:return matches(row,0,102,24,2);
        default:return false;
    }
}
static bool yoninLateral(uint16_t action,const Byte* row){
    static constexpr uint16_t motions[]{106,107,108,112,113,114,118,119,120};
    static constexpr uint16_t fallbacks[]{31,31,0,34,34,0,37,37,0};
    return action>=30&&action<=38&&matches(row,fallbacks[action-30],motions[action-30],24,2);
}
static bool yoninUpright(uint16_t action,const Byte* row){
    static constexpr uint16_t motions[]{400,410,411,420,422};
    if(action==39)return matches(row,0,51,48,2);
    return action>=41&&action<=45&&matches(row,0,motions[action-41],action<44?17:13,2);
}

static constexpr float Diagonal=0.70710678f;
static constexpr float KneeLungeReach=3.0f,ArmStrikeReach=2.6f;
static constexpr float SaiCombinedLungeReach=1.65f;
static bool strikePose(Pose pose){
    return pose==ArmStrike||kneeLungePose(pose)||pose==KneeShuriken||pose==ClawKneeThrow||clawKickPose(pose);
}
struct NativeKneeGroundAction {
    uint16_t action,fallback,motion;
    uint8_t category,flags;
};
struct KneeGroundActions {
    NativeKneeGroundAction landing,front,back,backLanding;
};
static constexpr KneeGroundActions StandardClawGround{
    {307,305,780,255,255},{314,0,383,158,2},{},{}};
static constexpr KneeGroundActions EnhancedClawGround{
    {310,308,780,255,255},{316,0,383,158,2},{317,0,393,158,2},{311,309,785,255,255}};
static constexpr KneeGroundActions SaiGround{
    {280,278,780,255,255},{282,0,383,158,2},{283,0,393,158,2},{281,279,785,255,255}};

static const KneeGroundActions* familyKneeGround(unsigned family){
    if(family==1)return &StandardClawGround;
    if(family==2)return &EnhancedClawGround;
    return family==3?&SaiGround:nullptr;
}
static bool matchesKneeGround(Byte* a,unsigned action,unsigned motion,const NativeKneeGroundAction& row){
    return action==row.action&&motion==row.motion&&
        matches(host.actionRecord(a,row.action),row.fallback,row.motion,row.category,row.flags);
}
static uint16_t nativePoseAction(Byte* a,const State& s){
    if(armMovePose(s.rootPose))return armMoveBrake(s.rootPose)?recoveryAction(a):crawlAction(a);
    if(clawSettlePose(s.rootPose))return recoveryAction(a);
    if(s.rootPose==StockKneeKatana)return s.armedAction;
    if(naturalKneePose(s.rootPose)){
        const auto ground=familyKneeGround(poseFamily(slotOf(a)));
        if(s.rootPose==KneeNativeFrontLanding)return ground?ground->landing.action:340;
        if(s.rootPose==KneeNativeFrontRecovery)return ground?ground->front.action:342;
        if(s.rootPose==ClawKneeBackLanding)return EnhancedClawGround.backLanding.action;
        return ground?ground->back.action:343;
    }
    if(strikePose(s.rootPose))return strikeAction(a);
    if(armedPose(s.rootPose))return s.armedAction;
    if(s.rootPose==KneeHit||s.rootPose==ArmSeverLong||kneeSeverPose(s.rootPose))return s.reactionAction;
    if(s.rootPose==KneeRecovery||s.rootPose==KneeHitRecovery||s.rootPose==KneeSettle||
       s.rootPose==KneeEscapeRecovery)return recoveryAction(a);
    if(kneeAdvancePose(s.rootPose))return crawlAction(a);
    return 0;
}

bool strikeInProgress(unsigned slot){
    const auto wound=livingWound(slot);
    if(!same(slot,wound))return false;
    const auto& s=states[slot];
    if(strikePose(s.queuedStrike))return true;
    if(!strikePose(s.rootPose))return false;
    auto a=actor(slot);
    return at<uint16_t>(a,0x2818)==strikeAction(a)&&at<uint16_t>(a,0x2824)==strikeMotion(a);
}

Strike activeStrike(unsigned slot){
    if(!strikeInProgress(slot))return Strike::None;
    auto animation=host.animation(slot);
    const auto pose=states[slot].rootPose;
    if(!strikePose(pose)||animation[0x25f8]||at<uint16_t>(animation,0x25f6)!=poseKey(slot,pose))return Strike::None;
    const float frame=at<float>(animation,0x2680);
    if(pose==ArmStrike){
        if(poseFamily(slot)==3)return Strike::None;
        if(poseFamily(slot))return frame>=35&&frame<39?Strike::Claw:Strike::None;
        if(frame>=39&&frame<43)return Strike::Hand;
    }
    if(pose==KneeLunge&&frame>=18&&frame<26){
        const auto family=poseFamily(slot);
        if(family==1||family==2)return frame<25?Strike::ClawLowHold:Strike::None;
        if(family==3&&states[slot].wound==(LeftKnee|RightArm))return Strike::SaiLowLunge;
        return Strike::Lunge;
    }
    if(pose==KneeBlastLunge&&frame>=18&&frame<25)
        return poseFamily(slot)==1||poseFamily(slot)==2?Strike::ClawLowBlast:Strike::Blast;
    if(pose==KneeShuriken&&frame>=26&&frame<29)return Strike::Shuriken;
    if(clawKickPose(pose)){
        static constexpr unsigned first[]{18,14,23},last[]{25,20,27};
        const auto phase=pose-ClawKickOne;
        if(frame>=first[phase]&&frame<last[phase])return Strike::ClawKick;
    }
    return Strike::None;
}
unsigned clawKickStage(unsigned slot){
    if(!clawKicksLoaded||slot>=states.size()||!clawKickPose(states[slot].rootPose)||!strikeInProgress(slot))return 0;
    const auto pose=states[slot].rootPose;
    const auto anim=host.animation(slot);
    return clawKickPose(pose)&&!anim[0x25f8]&&at<uint16_t>(anim,0x25f6)==poseKey(slot,pose)?
        static_cast<unsigned>(pose-ClawKickOne)+1:0;
}

float stockKneeShurikenFrame(unsigned slot){
    if(!strikeInProgress(slot)||states[slot].rootPose!=KneeShuriken)return 0.0f;
    const auto animation=host.animation(slot);
    if(animation[0x25f8]||at<uint16_t>(animation,0x25f6)!=poseKey(slot,KneeShuriken))return 0.0f;
    return at<float>(animation,0x2680);
}

void advanceClawThrow(unsigned slot){
    if(!clawThrowLoaded||slot==0||slot>=states.size())return;
    auto& s=states[slot];
    if(s.rootPose!=ClawKneeThrow||s.clawThrowReleased||!same(slot,livingWound(slot))||
       s.wound!=LeftKnee||poseFamily(slot)!=2)return;
    auto a=actor(slot);
    const auto animation=host.animation(slot);
    if(at<uint16_t>(a,0x2818)!=strikeAction(a)||at<uint16_t>(a,0x2824)!=strikeMotion(a)||
       animation[0x25f8]||at<uint16_t>(animation,0x25f6)!=PrivatePose::EnhancedClawKneeThrow)return;
    const auto frame=at<float>(animation,0x2680);
    if(!std::isfinite(frame)||frame<25.0f)return;
    // This cue is the same original catalog program 14 at marker 25
    // already used by the stock knee shuriken timeline.
    if(frame<30.0f&&host.clawAttackAudio)host.clawAttackAudio(1000,frame,s.armedAudioCursor);
    if(frame<26.0f)return;
    s.clawThrowReleased=true;
    // Release once on the authored marker, allowing a small clock step over it.
    if(frame<30.0f&&host.groundedStep(a,0,0)&&host.clawThrowReady(slot))
        host.launchClawThrow(slot);
}

static bool queueStrike(Byte* a,unsigned slot,State& s,Pose pose){
    if(s.strikeCooldown||s.pending||s.reaction||s.recovery||s.recoverNow||
       !matches(host.actionRecord(a,strikeAction(a)),0,strikeMotion(a),13,2))return false;
    float x=0,z=0;
    const float distance=host.targetDirection(a,x,z);
    const bool inRange=pose==ClawKneeThrow?distance>=5.0f&&distance<=6.2f:
        pose==KneeShuriken?distance>=KneeLungeReach&&distance<StockKneeShurikenReach:
        distance>0.01f&&distance<(pose==ArmStrike?ArmStrikeReach:KneeLungeReach);
    if(!inRange||
       !(x*at<float>(a,0x20)+z*at<float>(a,0x28)>=Diagonal)||
       !host.groundedStep(a,0,0))return false;
    if(pose==ClawKneeThrow){
        if(!clawThrowLoaded||s.wound!=LeftKnee||poseFamily(slot)!=2||!host.clawThrowReady(slot))return false;
    }else if(poseFamily(slot)==3&&pose==ArmStrike){
        if(!host.ownedSai||!host.saiMode)return false;
        const auto blade=host.ownedSai(slot);if(blade>=64)return false;
        s.katanaSlot=blade;s.katanaGeneration=ActorLifetime::generation(blade);s.bladeKind=BladeKind::Sai;
    }else if(!host.startStrike(slot))return false;
    s.queuedStrike=pose;
    s.strikeStartupUpdates=0;
    return true;
}

static bool queueStandingStrike(Byte* a,unsigned slot,State& s){
    if(clawKicksLoaded&&poseFamily(slot)==1){
        float x=0,z=0;
        const auto distance=host.targetDirection(a,x,z);
        if(distance>0&&distance<=1.65f&&queueStrike(a,slot,s,ClawKickOne))return true;
    }
    return queueStrike(a,slot,s,ArmStrike);
}
static std::optional<uint16_t> continueClawKicks(Byte* a,unsigned slot,State& s){
    const auto stage=clawKickStage(slot);
    if(!stage)return std::nullopt;
    const auto frame=at<float>(host.animation(slot),0x2680);
    if(!std::isfinite(frame)||frame<1)return std::nullopt;
    if(stage<3&&frame>=(stage==1?25.0f:20.0f)&&host.ownsBodyStrike(slot)&&host.groundedStep(a,0,0)){
        float x=0,z=0;
        const auto distance=host.targetDirection(a,x,z);
        if(distance>0&&distance<ArmStrikeReach&&x*at<float>(a,0x20)+z*at<float>(a,0x28)>=Diagonal){
            s.queuedStrike=static_cast<Pose>(ClawKickOne+stage);
            s.strikeStartupUpdates=0;
            return strikeAction(a);
        }
    }
    return frame>=poseClip(slot,s.rootPose).root.size()?std::optional<uint16_t>{0}:std::nullopt;
}
static bool armedRange(Byte* a,bool requireFacing,float reach=3.0f){
    float x=0,z=0;
    const auto distance=host.targetDirection(a,x,z);
    return distance>0.01f&&distance<reach&&(!requireFacing||x*at<float>(a,0x20)+z*at<float>(a,0x28)>=Diagonal)&&
        host.groundedStep(a,0,0);
}
static unsigned armedStopFrame(unsigned slot,Pose pose){
    constexpr unsigned saiStop[]{22,22,28,45};
    if(pose==ClawEvadeFollow)return 65;
    if(states[slot].bladeKind==BladeKind::Claw){
        if(pose==ClawSingle)return poseFamily(slot)==2?60:50;
        const auto step=clawComboStep(pose);
        return step?step->frames:0;
    }
    return poseFamily(slot)==3?saiStop[pose-KatanaOpen]:ArmedStop[pose-KatanaOpen];
}
static std::optional<uint16_t> continueClawCombo(Byte* a,unsigned slot,State& s){
    const auto pose=s.rootPose;
    const auto step=clawComboStep(pose);
    if((!step&&pose!=ClawSingle)||!same(slot,LeftArm)||!sameHeldBlade(slot,s)||
       at<uint16_t>(a,0x2818)!=s.armedAction||at<uint16_t>(a,0x2824)!=s.armedMotion)
        return std::nullopt;
    const auto anim=host.animation(slot);
    const auto frame=at<float>(anim,0x2680);
    if(anim[0x25f8]||at<uint16_t>(anim,0x25f6)!=poseKey(slot,pose)||!std::isfinite(frame))
        return std::nullopt;
    if(frame>=armedStopFrame(slot,pose)&&matches(host.actionRecord(a,0),0,1,0,255)){
        stopArmedCombo(slot,s);
        return 0;
    }
    if(!step||!step->nextFrame||frame<step->nextFrame||a[0x2848]!=2||!armedRange(a,true,1.65f))
        return std::nullopt;
    const auto& next=*(step+1);
    if(!matches(host.actionRecord(a,next.carrier),0,next.motion,13,2))return std::nullopt;
    stopArmedCombo(slot,s);
    if(!same(slot,LeftArm)||!sameHeldBlade(slot,s))return std::nullopt;
    s.queuedArmed=next.role;s.armedAction=next.carrier;s.armedMotion=next.motion;
    return next.carrier;
}
static std::optional<uint16_t> continueArmedCombo(Byte* a,unsigned slot,State& s){
    if(s.bladeKind==BladeKind::Claw)return continueClawCombo(a,slot,s);
    if(!armedPose(s.rootPose)||s.rootPose==KatanaFinish||a[0x2848]!=2||!sameHeldBlade(slot,s)||
       at<uint16_t>(a,0x2818)!=s.armedAction||at<uint16_t>(a,0x2824)!=s.armedMotion)return std::nullopt;
    const auto anim=host.animation(slot);
    constexpr unsigned saiReady[]{22,19,29,45};
    const auto ready=poseFamily(slot)==3?saiReady[s.rootPose-KatanaOpen]:ArmedReady[s.rootPose-KatanaOpen];
    if(anim[0x25f8]||at<uint16_t>(anim,0x25f6)!=poseKey(slot,s.rootPose)||
       !(at<float>(anim,0x2680)>=ready)||!armedRange(a,true))return std::nullopt;
    const auto phase=s.rootPose-KatanaOpen+1;
    const bool sai=poseFamily(slot)==3;
    // Distinct qualified native carriers ensure a new action initialization;
    // recommitting the same action can retain its previous pose clock.
    const uint16_t action=sai?static_cast<uint16_t>(s.armedAction==44?45:44):static_cast<uint16_t>(52+phase*2);
    const uint16_t motion=sai?static_cast<uint16_t>(action==44?420:422):static_cast<uint16_t>(400+phase);
    if(!matches(host.actionRecord(a,action),0,motion,13,2))return std::nullopt;
    stopArmedCombo(slot,s);
    if(!same(slot,LeftArm)||!sameHeldBlade(slot,s))return std::nullopt;
    s.queuedArmed=static_cast<Pose>(KatanaOpen+phase);s.armedAction=action;s.armedMotion=motion;
    return action;
}
bool ownsKneeDecision(unsigned slot){
    const auto wound=livingWound(slot);
    if(!same(slot,wound))return false;
    const auto& s=states[slot];
    if(!usesLowPosture(wound,s)||s.rootPose==PoseCount)return false;
    const auto a=actor(slot);
    return at<uint16_t>(a,0x2818)==nativePoseAction(a,s);
}

bool hasLowKneePose(unsigned slot){
    if(!ownsKneeDecision(slot))return false;
    const auto pose=states[slot].rootPose;
    const auto animation=host.animation(slot);
    return !kneeLungePose(pose)&&pose!=KneeSettle&&!kneeSeverPose(pose)&&
        !animation[0x25f8]&&at<uint16_t>(animation,0x25f6)==poseKey(slot,pose);
}

bool allowsNativeKneeSelection(unsigned slot){
    if(!stockKneeKatanaLoaded||!same(slot,LeftKnee)||!ownsKneeDecision(slot))return false;
    const auto a=actor(slot);
    const auto& s=states[slot];
    if(!stockSwordNinja(a)||s.pending||s.reaction||s.recovery||s.recoverNow||
       s.queuedStrike!=PoseCount||s.queuedArmed!=PoseCount||
       (s.rootPose!=StockKneeIdle&&s.rootPose!=StockKneeAdvance)||host.ownedKatana(slot)>=64)return false;
    const auto anim=host.animation(slot);
    if(anim[0x25f8]||at<uint16_t>(anim,0x25f6)!=poseKey(slot,s.rootPose)||
       !host.groundedStep(a,0,0))return false;
    float x=0,z=0;
    const auto distance=host.targetDirection(a,x,z);
    // Original behavior89 requests the owned blade strictly inside2.5.
    return distance>0.01f&&distance<2.5f;
}

void noteNativeKneeSelection(unsigned slot,uint16_t action){
    if(slot<64&&action!=65535&&allowsNativeKneeSelection(slot))
        states[slot].nativeKneeSelection=action;
}

bool hasStockKneeEscape(unsigned slot){
    if(livingWound(slot)!=LeftKnee||!same(slot,LeftKnee))return false;
    if(poseFamily(slot)==3)return true;
    return kneeEscapeLoaded&&stockSwordNinja(actor(slot))&&host.ownedKatana(slot)<64;
}

bool queueKneeEscapeLanding(unsigned slot){
    if(!hasStockKneeEscape(slot)||!host.groundedStep(actor(slot),0,0)||
       !matches(host.actionRecord(actor(slot),0),0,1,0,255))return false;
    states[slot].queuedKneeEscape=KneeEscapeLanding;
    return true;
}

std::optional<uint16_t> decideKneeEscapeRecovery(unsigned slot){
    if(!hasStockKneeEscape(slot)||!ownsKneeDecision(slot)||!host.groundedStep(actor(slot),0,0))
        return std::nullopt;
    auto& s=states[slot];
    const auto pose=s.rootPose;
    if(!kneeEscapePose(pose))return std::nullopt;
    const auto animation=host.animation(slot);
    if(animation[0x25f8]||at<uint16_t>(animation,0x25f6)!=poseKey(slot,pose)||
       !(at<float>(animation,0x2680)>=poseClip(slot,pose).root.size()))return std::nullopt;
    if(pose==KneeEscapeRecovery)return 0;
    // Source 1006 falls back to 919/780. On the left wound, native support
    // then selects 985/384, a living recovery before its ordinary low idle.
    const auto a=actor(slot);
    const auto action=recoveryAction(a);
    if(!recoveryRow(a,host.actionRecord(a,action)))return 0;
    s.queuedKneeEscape=KneeEscapeRecovery;
    return action;
}

static bool turnTowardTarget(Byte* a,State& state,float x,float z,float frameDelta,Byte* movementBasis=nullptr);

static std::optional<uint16_t> queueLowClawSlash(Byte* a,unsigned slot,State& s){
    const auto action=strikeAction(a),motion=strikeMotion(a);
    if(!host.ownedClaw||!matches(host.actionRecord(a,action),0,motion,13,2))return std::nullopt;
    const auto blade=host.ownedClaw(slot);
    if(blade>=64)return std::nullopt;
    s.katanaSlot=blade;s.katanaGeneration=ActorLifetime::generation(blade);
    s.bladeKind=BladeKind::Claw;s.queuedArmed=StockKneeKatana;
    s.armedAction=action;s.armedMotion=motion;
    return action;
}

static std::optional<uint16_t> decideKneeAction(Byte* a,unsigned slot,State& s){
    if(!ownsKneeDecision(slot))return std::nullopt;
    const auto anim=host.animation(slot);
    const auto pose=s.rootPose;
    // These are presentations of the host's actual landing/get-up actions.
    // Their native completion, floor and fallback path remain in charge.
    if(naturalKneePose(pose))return std::nullopt;
    if(kneeEscapePose(pose))return decideKneeEscapeRecovery(slot);
    const auto frame=at<float>(anim,0x2680);
    if(at<uint16_t>(anim,0x25f6)!=poseKey(slot,pose)||anim[0x25f8]||!std::isfinite(frame)||frame<1||
       (!kneeIdlePose(pose)&&!kneeAdvancePose(pose)&&frame<poseClip(slot,pose).root.size()))return std::nullopt;
    if(s.wound==Wounds::DisarmedKneeWound){
        if(pose==KneeHit)return recoveryAction(a);
        return kneeIdlePose(pose)?std::nullopt:std::optional<uint16_t>{0};
    }
    const auto family=poseFamily(slot);
    // Standard 704/177 opens into 711/193. Enhanced 713/180 reaches frame
    // 60 before 717/193. Both routes need the actually owned right claw.
    const bool clawSlashEntry=(family==1&&pose==KneeRecovery)||
        (family==2&&pose==KneeAdvance&&frame>=poseClip(slot,pose).root.size());
    if(clawSlashEntry&&clawLowBladeLoaded[family-1]&&s.wound==LeftKnee&&
       host.groundedStep(a,0,0)){
        float x=0,z=0;
        const auto distance=host.targetDirection(a,x,z);
        if(distance>=.75f&&distance<=1.30f&&x*at<float>(a,0x20)+z*at<float>(a,0x28)>=Diagonal)
            if(auto slash=queueLowClawSlash(a,slot,s))return slash;
    }
    const bool returnToCrawl=pose==ClawKneeThrow||
        (pose==StockKneeKatana&&s.bladeKind==BladeKind::Claw&&sameHeldBlade(slot,s));
    if(returnToCrawl&&host.groundedStep(a,0,0)){
        const auto action=crawlAction(a);
        if(matches(host.actionRecord(a,action),0,6,nativeActions(a).crawlCategory,2)){
            s.advance=true;
            return action;
        }
    }
    if(pose==KneeHit||kneeSeverPose(pose))return recoveryAction(a);
    if(pose==KneeHitRecovery||pose==KneeRecovery||pose==KneeSettle||
       kneeLungePose(pose)||pose==KneeShuriken||pose==StockKneeKatana||pose==ClawKneeThrow)return 0;
    // Pursuit is uncommitted movement. Reconsider a newly reachable target
    // on the normal decision cadence instead of running in place until the
    // entire crawl clip ends. Committed attacks/recovery still finish above.
    if(s.decisionDelay)return kneeAdvancePose(pose)&&frame>=poseClip(slot,pose).root.size()?
        std::optional<uint16_t>{0}:std::nullopt;
    if(!host.groundedStep(a,0,0))
        return kneeAdvancePose(pose)?std::optional<uint16_t>{0}:std::nullopt;

    s.decisionDelay=6;
    float x=0,z=0;
    const float distance=host.targetDirection?host.targetDirection(a,x,z):0;
    if(distance>0.01f&&distance<StockKneeShurikenReach){
        const bool front=x*at<float>(a,0x20)+z*at<float>(a,0x28)>=Diagonal;
        const bool shadowKnee=family==1&&WoundedContract::standardShadowKind(at<uint16_t>(a,0x2810))&&s.wound==LeftKnee;
        if(shadowKnee&&front&&clawLowBladeLoaded[0]&&distance>=.75f&&distance<=1.30f&&
           (kneeIdlePose(pose)||kneeAdvancePose(pose)))
            if(auto slash=queueLowClawSlash(a,slot,s))return slash;
        const bool stockKnee=s.wound==LeftKnee&&stockSwordNinja(a);
        const bool saiKnee=s.wound==LeftKnee&&family==3;
        const bool saiCombined=family==3&&s.wound==(LeftKnee|RightArm);
        // This mask retains the authored low lunge and its body contact.
        // The intact-arm paired grapple requires a knee-only wound.
        if(front&&saiCombined&&saiLowGrabLoaded&&distance<SaiCombinedLungeReach&&
           (kneeIdlePose(pose)||kneeAdvancePose(pose))&&queueStrike(a,slot,s,KneeLunge))
            return strikeAction(a);
        if(front&&s.wound==LeftKnee&&(family==1||family==2)&&
           WoundedContract::allowsClawExplosiveGrapple(at<uint16_t>(a,0x2810))&&
           (kneeIdlePose(pose)||kneeAdvancePose(pose))){
            if((family==1?clawLowHoldLoaded:enhancedClawLowLoaded)&&distance<=1.35f&&queueStrike(a,slot,s,KneeLunge))
                return strikeAction(a);
            if((family==1?clawLowBlastLoaded:enhancedClawLowLoaded)&&distance<2.5f&&queueStrike(a,slot,s,KneeBlastLunge))
                return strikeAction(a);
        }
        // The recorded source chose both normal and fatal low grabs. Use
        // separate supported contact ranges while the host owns terrain and hit admission.
        if(front&&saiKnee&&saiLowGrabLoaded&&distance<1.65f&&
           (kneeIdlePose(pose)||kneeAdvancePose(pose))&&
           queueStrike(a,slot,s,distance<1.10f?KneeLunge:KneeBlastLunge))
            return strikeAction(a);
        if(front&&saiKnee&&saiLowBladeLoaded&&distance<2.5f&&!s.pending&&!s.reaction&&!s.recovery&&!s.recoverNow&&
           (kneeIdlePose(pose)||kneeAdvancePose(pose))&&
           matches(host.actionRecord(a,strikeAction(a)),0,strikeMotion(a),13,2)){
            const auto blade=host.ownedSai(slot);
            if(blade<64){
                s.katanaSlot=blade;s.katanaGeneration=ActorLifetime::generation(blade);
                s.bladeKind=BladeKind::Sai;s.queuedArmed=StockKneeKatana;
                s.armedAction=strikeAction(a);s.armedMotion=strikeMotion(a);
                return s.armedAction;
            }
        }
        if(front&&stockKnee&&lungeEnabled&&distance<KneeLungeReach){
            const bool stockSword=kneeBlastEnabled&&host.ownedKatana(slot)<64;
            const auto pose=stockSword?KneeBlastLunge:KneeLunge;
            // The stock-sword donor picks 681 through 2.99 and 190 at 3.0
            // in the grounded frontal sweep. Use the same reach as low pursuit.
            if(queueStrike(a,slot,s,pose))return strikeAction(a);
        }
        // A throw cooldown may have started low pursuit. Do not cut that
        // authored crawl into short fragments when the SAME ranged action
        // recharges. Close lunge/blade decisions can still take over above.
        const bool rangedBoundary=!kneeAdvancePose(pose)||frame>=poseClip(slot,pose).root.size();
        if(front&&family==2&&pose==KneeAdvance&&frame>=11&&
           queueStrike(a,slot,s,ClawKneeThrow))return strikeAction(a);
        if(rangedBoundary&&front&&stockKnee&&kneeShurikenEnabled&&
           host.ownedKatana(slot)<64&&queueStrike(a,slot,s,KneeShuriken))return strikeAction(a);
        // A combined-wound Sai mage must crawl until its shorter body lunge
        // is in range. The stock sword cutoff would leave it idle between
        // the two reach limits.
        const float pursuitLimit=shadowKnee?1.30f:saiCombined?SaiCombinedLungeReach:KneeLungeReach;
        const auto crawl=crawlAction(a);
        const bool combinedSword=combinedWound(s.wound)&&stockSwordNinja(a);
        if(combinedSword&&distance<=KneeCrawlStopDistance&&kneeIdlePose(pose))
            turnTowardTarget(a,s,x,z,1.0f);
        if(distance<8.0f&&(!combinedSword||distance>KneeCrawlStopDistance)&&
           (!front||distance>=pursuitLimit)&&matches(host.actionRecord(a,crawl),0,6,9,2)){
            // Rechecking attack availability must not recommit the same
            // crawl and restart its pose/root clock every decision interval.
            // A newly eligible strike above can still interrupt pursuit.
            if(kneeAdvancePose(pose))return frame>=poseClip(slot,pose).root.size()?
                std::optional<uint16_t>{0}:std::nullopt;
            turnTowardTarget(a,s,x,z,0.0f);
            s.advance=true;
            return crawl;
        }
    }
    return kneeAdvancePose(pose)?std::optional<uint16_t>{0}:std::nullopt;
}



std::optional<uint16_t> decideWoundedAction(unsigned slot){
    if(slot==0||slot>=64)return std::nullopt;
    auto& s=states[slot];
    if(!s.wound)return std::nullopt;
    const auto wound=livingWound(slot);
    if(!same(slot,wound))return std::nullopt;
    auto a=actor(slot);
    const auto anim=host.animation(slot);
    const auto key=at<uint16_t>(anim,0x25f6);
    const auto action=at<uint16_t>(a,0x2818);
    const auto pending=host.actionRecord(a,at<uint16_t>(a,0x281e));
    if(pending&&(pending[6]==103||pending[6]==108))return std::nullopt;
    if(wound==Wounds::DisarmedKneeWound&&!ownsKneeDecision(slot)&&!s.reaction&&!s.recovery&&
       matches(host.actionRecord(a,0),0,1,0,255)&&host.groundedStep(a,0,0))return 0;
    if(usesLowPosture(wound,s))return decideKneeAction(a,slot,s);
    if(wound==LeftArm&&!leftClawMove(s.rootPose))return continueArmedCombo(a,slot,s);
    if(clawKickStage(slot))return continueClawKicks(a,slot,s);
    if(strikeInProgress(slot))return std::nullopt;
    // Original1093 behavior73 requests target movement at >=4m or >=45deg.
    // Use its125/126/127 right-arm poses on checked host carriers. This
    // approach adapter does not replace the whole NG2 behavior scheduler.
    const bool moving=armMovePose(s.rootPose)&&key==poseKey(slot,s.rootPose)&&
        action==nativePoseAction(a,s)&&!anim[0x25f8];
    if(moving){
        const float frame=at<float>(anim,0x2680);
        if(!std::isfinite(frame)||frame<1)return std::nullopt;
        float x=0,z=0;const float distance=host.targetDirection(a,x,z);
        if(armMoveBrake(s.rootPose))return frame>=poseClip(slot,s.rootPose).root.size()?
            std::optional<uint16_t>{0}:std::nullopt;
        const bool supported=host.groundedStep(a,0,0);
        const bool facing=distance>0.01f&&x*at<float>(a,0x20)+z*at<float>(a,0x28)>=Diagonal;
        const bool leftClaw=leftClawMove(s.rootPose);
        if(!supported||!(distance>0.01f&&distance<8.0f)||(facing&&distance<(leftClaw?1.4f:ArmStrikeReach))){
            if(recoveryRow(a,host.actionRecord(a,recoveryAction(a)))){
                s.queuedArmMove=leftClaw?ClawLeftMoveStop:ArmMoveStop;
                return recoveryAction(a);
            }
            return 0;
        }
        if(frame>=poseClip(slot,s.rootPose).root.size()&&matches(host.actionRecord(a,crawlAction(a)),0,6,nativeActions(a).crawlCategory,2)){
            s.queuedArmMove=leftClaw?ClawLeftMoveLoop:ArmMoveLoop;
            return crawlAction(a);
        }
        return std::nullopt;
    }
    const bool idle=action==0&&!anim[0x25f8];
    const bool readyHand=handStrikeEnabled&&wound==RightArm&&idle&&key==poseKey(slot,ArmIdle)&&
        !s.pending&&!s.reaction&&!s.recovery&&!s.recoverNow&&
        pursuingNinja(a);
    if(!readyHand)return std::nullopt;
    float x=0,z=0;
    const float distance=host.targetDirection(a,x,z);
    if(!(distance>0.01f&&distance<8.0f)||!host.groundedStep(a,0,0)){
        s.pursuitStarted=false;
        return std::nullopt;
    }
    const bool approach=armMovementLoaded&&(distance>=4.0f||
        x*at<float>(a,0x20)+z*at<float>(a,0x28)<=Diagonal);
    const bool facing=turnTowardTarget(a,s,x,z,1.0f);
    if(s.decisionDelay)return std::nullopt;
    s.decisionDelay=6;
    if(approach&&matches(host.actionRecord(a,crawlAction(a)),0,6,nativeActions(a).crawlCategory,2)){
        s.queuedArmMove=ArmMoveStart;return crawlAction(a);
    }
    if(facing&&queueStandingStrike(a,slot,s))return strikeAction(a);
    return std::nullopt;
}

static void rotateBasis(Byte* basis,float c,float s){
    for(unsigned row:{0u,0x10u,0x20u}){
        auto& vx=at<float>(basis,row);
        auto& vz=at<float>(basis,row+8);
        const float nextX=c*vx+s*vz;
        vz=c*vz-s*vx;
        vx=nextX;
    }
}

static bool turnTowardTarget(Byte* a,State& state,float x,float z,float frameDelta,Byte* movementBasis){
    const float fx=at<float>(a,0x20),fz=at<float>(a,0x28);
    if(!std::isfinite(fx)||!std::isfinite(fz)||fx*fx+fz*fz<0.01f)return false;
    float movementYaw=0;
    if(movementBasis){
        const float mx=at<float>(movementBasis,0x20),mz=at<float>(movementBasis,0x28);
        if(!std::isfinite(mx)||!std::isfinite(mz)||mx*mx+mz*mz<0.01f)return false;
        movementYaw=std::atan2(mx,mz);
    }
    constexpr float FullTurn=6.283185307f;
    const float nativeYaw=std::atan2(fx,fz);
    if(!state.pursuitStarted){state.pursuitYaw=nativeYaw;state.pursuitStarted=true;}
    const float targetYaw=std::atan2(x,z);
    const float bearing=std::remainder(targetYaw-state.pursuitYaw,FullTurn);
    const float limit=0.12f*std::min(frameDelta,2.0f);
    const float step=std::clamp(bearing,-limit,limit);
    state.pursuitYaw=std::remainder(state.pursuitYaw+step,FullTurn);
    // The rendered actor and the native movement cache can have different
    // headings. A cache-relative delta applied to the actor reverses its body
    // at navigation entry. Reconcile each to the same bounded pursuit heading.
    const float turn=state.pursuitYaw-nativeYaw;
    const float c=std::cos(turn),s=std::sin(turn);
    for(unsigned offset:{0u,0x40u,0x80u})rotateBasis(a+offset,c,s);
    if(movementBasis){
        const float movementTurn=state.pursuitYaw-movementYaw;
        rotateBasis(movementBasis,std::cos(movementTurn),std::sin(movementTurn));
    }
    return std::cos(bearing-step)>=Diagonal;
}

bool publishNavigationHeading(unsigned slot){
    if(slot==0||slot>=64||!same(slot,livingWound(slot)))return false;
    auto& s=states[slot];auto a=actor(slot),animation=host.animation(slot);
    const auto frame=at<float>(animation,0x2680);
    const bool moving=advancingPose(s.rootPose);
    if((!moving&&!kneeIdlePose(s.rootPose))||!s.pursuitStarted||animation[0x25f8]||
       at<uint16_t>(a,0x2818)!=(moving?crawlAction(a):0)||
       at<uint16_t>(a,0x2824)!=(moving?6:1)||at<uint16_t>(animation,0x25f6)!=poseKey(slot,s.rootPose)||
       !std::isfinite(frame)||frame<1||!host.groundedStep(a,0,0))return false;
    // Native action setup can rebuild facing after the movement consumer.
    // Publish its owned pursuit orientation through the crawl-to-idle boundary
    // before attached joints are built.
    // This neither advances steering nor changes animation or world travel.
    turnTowardTarget(a,s,std::sin(s.pursuitYaw),std::cos(s.pursuitYaw),0.0f);
    return true;
}

bool ownsMovementRoot(unsigned slot){
    if(!host.image||!host.animation||!slot||slot>=64||!same(slot,livingWound(slot)))return false;
    const auto& s=states[slot];
    const auto a=actor(slot),animation=host.animation(slot);
    if(!animation||!advancingPose(s.rootPose)||poseClip(slot,s.rootPose).root.empty()||
       at<uint16_t>(a,0x2818)!=crawlAction(a)||at<uint16_t>(a,0x2824)!=6||
       at<uint16_t>(animation,0x25f6)!=poseKey(slot,s.rootPose))return false;
    const auto frame=at<float>(animation,0x2680);
    return std::isfinite(frame)&&frame>=1;
}

bool adaptKneeMovement(Byte* a,Byte* movementBasis,float& side,float& forward){
    const unsigned slot=slotOf(a);
    if(!movementBasis||!ownsMovementRoot(slot))return false;
    auto& s=states[slot];
    const auto animation=host.animation(slot);
    if(!advancingPose(s.rootPose)||at<uint16_t>(a,0x2818)!=crawlAction(a)||
       at<uint16_t>(a,0x2824)!=6||at<uint16_t>(animation,0x25f6)!=poseKey(slot,s.rootPose))return false;
    const float frame=at<float>(animation,0x2680);
    if(!std::isfinite(frame)||frame<1)return false;
    const float current=std::min(frame,static_cast<float>(poseClip(slot,s.rootPose).root.size()));
    const float elapsed=current-s.movementFrame;
    const auto now=sampleRoot(poseClip(slot,s.rootPose),current);
    const auto prior=sampleRoot(poseClip(slot,s.rootPose),s.movementFrame);
    s.movementFrame=current;
    // The native combat consumer writes world position from this local node.
    // Feed the original clip's root delta, not the healthy carrier's bone sway.
    side=elapsed>0?now[0]-prior[0]:0.0f;
    forward=elapsed>0?now[1]-prior[1]:0.0f;
    float x=0,z=0;
    const float distance=host.targetDirection?host.targetDirection(a,x,z):0.0f;
    const bool facing=elapsed>=0&&distance>0.01f&&distance<8.0f&&
        turnTowardTarget(a,s,x,z,elapsed,movementBasis);
    const float length=std::abs(side)+std::abs(forward);
    const float toward=x*(side*at<float>(movementBasis,0)+forward*at<float>(movementBasis,0x20))+
        z*(side*at<float>(movementBasis,8)+forward*at<float>(movementBasis,0x28));
    if(!facing||distance<=KneeCrawlStopDistance||!(length<=0.15f&&toward>0)||!host.groundedStep(a,side,forward)){
        side=0.0f;
        forward=0.0f;
    }
    return true;
}

std::optional<uint16_t> filterAction(Byte* a,uint16_t requested){
    if(!armEnabled&&!leftArmEnabled&&!kneeEnabled)return requested;
    const unsigned slot=slotOf(a);
    const auto wound=livingWound(slot);
    if(!wound)return requested;
    auto& s=states[slot];
    if(!same(slot,wound)){states[slot]=State{};return requested;}
    s.queuedClawSettle=PoseCount;
    const bool nativeLowSelection=s.nativeKneeSelection==requested&&requested!=65535;
    s.nativeKneeSelection=65535;
    const bool low=usesLowPosture(wound,s);
    if(armMovePose(s.queuedArmMove)){
        const auto carrier=armMoveBrake(s.queuedArmMove)?recoveryAction(a):crawlAction(a);
        if(requested==carrier&&matches(host.actionRecord(a,requested),0,
            static_cast<uint16_t>(carrier==recoveryAction(a)?799:6),
            carrier==recoveryAction(a)?nativeActions(a).recoveryCategory:nativeActions(a).crawlCategory,2))return requested;
        s.queuedArmMove=PoseCount;
    }
    if(armedPose(s.queuedArmed)||s.queuedArmed==StockKneeKatana){
        if(requested==s.armedAction&&sameHeldBlade(slot,s))return requested;
        s.queuedArmed=PoseCount;
    }
    if(strikePose(s.queuedStrike)&&requested==strikeAction(a)&&
       matches(host.actionRecord(a,requested),0,strikeMotion(a),13,2))return requested;
    if(low&&s.advance&&requested==crawlAction(a)&&
       matches(host.actionRecord(a,requested),0,6,9,2))return requested;
    auto animation=host.animation(slot);
    const auto key=at<uint16_t>(animation,0x25f6);
    if(traceTransitions){
        if((key==poseKey(slot,ArmReaction)||key==poseKey(slot,ArmRecovery)||key==poseKey(slot,KneeRecovery)||
            key==poseKey(slot,KneeAdvance)||key==poseKey(slot,StockKneeAdvance)||s.pending)&&
           (s.tracedRequest!=requested||s.tracedKey!=key)){
            char line[240];snprintf(line,sizeof(line),"Wounded transition: slot=%u action=%u motion=%u key=%u pose=%.3f pending=%u request=%u recovery=%u",slot,at<uint16_t>(a,0x2818),at<uint16_t>(a,0x2824),key,at<float>(animation,0x2680),at<uint16_t>(a,0x281e),requested,s.recovery?1:0);
            host.log(line);s.tracedRequest=requested;s.tracedKey=key;
        }
    }
    s.keepMotion=false;
    s.advance=s.collapse=false;
    auto r=host.actionRecord(a,requested);
    const bool disarmedKnee=wound==Wounds::DisarmedKneeWound;
    // A grounded three-part wound has no supported guard, jump, weapon or
    // ordinary movement. Leave real damage reactions, recovery and death native.
    if(disarmedKnee&&r&&requested!=0&&requested!=recoveryAction(a)&&
       r[6]!=103&&r[6]!=108&&r[6]!=110&&host.groundedStep(a,0,0)&&
       matches(host.actionRecord(a,0),0,1,0,255)){
        if(ownsKneeDecision(slot))return std::nullopt;
        return 0;
    }
    const auto kind=at<uint16_t>(a,0x2810);
    const bool yonin=kind==23;
    const bool sai=!low&&poseFamily(slot)==3;
    const bool claw=poseFamily(slot)==1||poseFamily(slot)==2;
    const bool familyAttack=claw&&r&&!at<uint16_t>(r,4)&&r[7]==2&&
        (r[6]==13||r[6]==17||r[6]==36||r[6]==94);
    const bool saiAttack=sai&&(requested==44||requested==45)&&r&&
        matches(r,0,requested==44?420:422,13,2);
    const bool katana=claw?familyAttack:sai?saiAttack:!yonin&&katanaAction(requested,r);
    // Let the original selector run its readiness/ownership/target tests.
    // Its single selected request still needs a qualified low presentation;
    // never let an unrelated native jump, defense or grab stand this actor up.
    if(nativeLowSelection&&!(r&&(r[6]==103||r[6]==108))&&
       !(allowsNativeKneeSelection(slot)&&katana&&r[6]==13&&r[7]==2))return std::nullopt;
    const auto nativeMotion=r?at<uint16_t>(r,2):65535;
    const bool forward=claw?(r&&((r[6]==9&&(nativeMotion==6||nativeMotion==7))||
        (r[6]==40&&(nativeMotion==80||nativeMotion==90))||
        (r[6]==24&&(nativeMotion==100||nativeMotion==101||nativeMotion==102)))):
        yonin?yoninForward(requested,r):forwardStep(requested,r);
    const bool lateral=claw?(r&&r[6]==24&&(nativeMotion==106||nativeMotion==107||nativeMotion==108||
        nativeMotion==112||nativeMotion==113||nativeMotion==114||nativeMotion==118||nativeMotion==119||nativeMotion==120)):
        yonin?yoninLateral(requested,r):lateralOrBackStep(requested,r);
    const bool otherBlade=claw?familyAttack:sai?saiAttack:!yonin&&otherBladeAction(requested,r);
    if(wound==RightArm&&pursuingNinja(a)&&armMovementLoaded&&
       (forward||lateral||katana||otherBlade||requested==0)){
        if(armMovePose(s.rootPose)&&key==poseKey(slot,s.rootPose)&&!animation[0x25f8]){
            if(auto next=decideWoundedAction(slot))return next;
            return std::nullopt;
        }
        if((forward||lateral)&&at<uint16_t>(a,0x2818)==0&&key==poseKey(slot,ArmIdle)&&
           !s.pending&&!s.reaction&&!s.recovery&&host.groundedStep(a,0,0)){
            // The native selector can request a sidestep immediately after
            // idle setup, before the actor-update tail can choose pursuit.
            // Give the owned wound decision the same opportunity here.
            if(auto next=decideWoundedAction(slot))return next;
            if(forward&&matches(host.actionRecord(a,crawlAction(a)),0,6,nativeActions(a).crawlCategory,2)){
                s.queuedArmMove=ArmMoveStart;return crawlAction(a);
            }
            float x=0,z=0;const float distance=host.targetDirection(a,x,z);
            if(lateral&&distance>0.01f&&distance<8.0f)return std::nullopt;
        }
    }
    // The native guard result already owns damage. Keep its stock upright
    // animation out of supported low poses, including recovery and the throw.
    // The qualified sword bank has a stock standing brake, a mirrored
    // guard and standing ranged sequences outside the ordinary travel rows.
    // In low posture the actual hit, landing and death carriers stay native.
    const bool stockStandingLowRequest=low&&stockSwordNinja(a)&&
        ((requested==7&&matches(r,0,91,42,2))||
         ((requested==268||requested==269)&&matches(r,0,440,71,2))||
         ((requested==81||requested==82)&&matches(r,271,470,112,2))||
         (requested==83&&matches(r,0,471,113,2)))&&host.groundedStep(a,0,0);
    const bool lowYonin=low&&yonin&&poseFamily(slot)==3;
    // Exact bank 1851's stock brake, evade, jump and guard carriers use
    // standing legs. Its actual damage reactions and landing remain native.
    const bool yoninStandingRequest=lowYonin&&r&&
        ((requested>=8&&requested<=26)||requested==218||requested==220);
    const bool upright=claw?(familyAttack||(r&&(r[6]==24||r[6]==40||r[6]==48||r[6]==50||r[6]==69||r[6]==71))):
        yonin?(yoninUpright(requested,r)||yoninStandingRequest):
        katana||otherBlade||standingAction(requested,r)||stockStandingLowRequest;
    const bool idle=requested==0&&matches(r,0,1,0,255);
    if(lowYonin&&(matchesKneeGround(a,requested,383,SaiGround.front)||
                  matchesKneeGround(a,requested,393,SaiGround.back))&&host.groundedStep(a,0,0)){
        const auto action=at<uint16_t>(a,0x2818),motion=at<uint16_t>(a,0x2824);
        const bool front=requested==SaiGround.front.action;
        // The stock down/landing must be in progress. Idle's unsolicited
        // standing get-up still returns to the owned low stance.
        const bool landed=front?(matchesKneeGround(a,action,motion,SaiGround.landing)||
                                 (action==278&&motion==382&&matches(host.actionRecord(a,278),278,382,155,255))):
                               (matchesKneeGround(a,action,motion,SaiGround.backLanding)||
                                 (action==279&&motion==392&&matches(host.actionRecord(a,279),279,392,155,255)));
        return landed&&(front||saiBackRecoveryLoaded)?requested:0;
    }
    if(s.queuedKneeEscape==KneeEscapeLanding&&idle)return requested;
    if(s.queuedKneeEscape==KneeEscapeRecovery&&requested==recoveryAction(a))return requested;
    if(r&&(r[6]==103||r[6]==108||r[6]==110))s.queuedKneeEscape=PoseCount;
    if(kneeEscapePose(s.rootPose)&&hasStockKneeEscape(slot)&&host.groundedStep(a,0,0)&&
       key==poseKey(slot,s.rootPose)&&!animation[0x25f8]&&
       at<float>(animation,0x2680)<poseClip(slot,s.rootPose).root.size()&&
       (idle||forward||lateral||upright))return std::nullopt;
    // Finish the source recovery before a healthy sidestep can bypass the
    // wounded idle that owns pursuit or the first retained-weapon attack.
    const auto family=poseFamily(slot);
    if(wound==RightArm&&clawFamily(family)&&clawEvadeFollowLoaded[family-1]){
        if(s.rootPose==ClawEvadeFollow){
            if((idle||forward||lateral||upright)&&!animation[0x25f8]&&key==poseKey(slot,ClawEvadeFollow)&&
               sameHeldBlade(slot,s)&&at<float>(animation,0x2680)<armedStopFrame(slot,ClawEvadeFollow))
                return std::nullopt;
            stopArmedCombo(slot,s);
        }
        if((requested==51||requested==53)&&matches(r,0,412,36,2)){
            if(!animation[0x25f8]&&key==poseKey(slot,ClawRightEvade)&&at<uint16_t>(a,0x2824)==63&&
               armedRange(a,true,1.65f)){
                const auto blade=host.ownedLeftClaw(slot);
                if(blade<64){
                    s.katanaSlot=blade;s.katanaGeneration=ActorLifetime::generation(blade);
                    s.bladeKind=BladeKind::LeftClaw;s.queuedArmed=ClawEvadeFollow;
                    s.armedAction=requested;s.armedMotion=412;
                    return requested;
                }
            }
            return 0;
        }
    }
    const bool standingClaw=clawFamily(family)&&clawStandBladeLoaded[family-1];
    const auto standingRecovery=clawSettlePose(s.rootPose)?s.rootPose:
        wound==RightArm&&pursuingNinja(a)?ArmRecovery:
        wound==LeftArm&&standingClaw?LeftArmRecovery:PoseCount;
    if(standingRecovery!=PoseCount&&key==poseKey(slot,standingRecovery)&&!animation[0x25f8]&&
       at<uint16_t>(a,0x2818)==recoveryAction(a)&&at<uint16_t>(a,0x2824)==799&&
       recoveryRow(a,host.actionRecord(a,recoveryAction(a)))&&
       (idle||forward||lateral||upright)&&host.groundedStep(a,0,0)){
        const float frame=at<float>(animation,0x2680);
        if(std::isfinite(frame)&&frame>=1){
            if(frame<word(poseClip(slot,standingRecovery).bytes,12))return std::nullopt;
            if(matches(host.actionRecord(a,0),0,1,0,255))return 0;
        }
    }
    if(s.rootPose==ArmSeverLong&&key==poseKey(slot,ArmSeverLong)&&!animation[0x25f8]&&
       at<float>(animation,0x2680)<static_cast<float>(poseClip(slot,ArmSeverLong).root.size())&&
       (idle||forward||lateral||upright))return std::nullopt;
    if(s.settleBeforeCollapse&&(kneeSeverPose(s.rootPose)||s.rootPose==KneeSettle)&&
       key==poseKey(slot,s.rootPose)&&!animation[0x25f8]&&
       at<float>(animation,0x2680)<static_cast<float>(poseClip(slot,s.rootPose).root.size())&&
       (idle||forward||lateral||upright))return std::nullopt;
    // Source999/193 accepts an owned sword request from armed low idle or
    // crawl. Let an actual host sword opening supply readiness/selection;
    // never manufacture that request or replace a recovery/lunge with it.
    if(stockKneeKatanaLoaded&&wound==LeftKnee&&stockSwordNinja(a)&&
       (s.rootPose==StockKneeIdle||s.rootPose==StockKneeAdvance)&&
       key==poseKey(slot,s.rootPose)&&!animation[0x25f8]&&
       katana&&r[6]==13&&r[7]==2&&host.groundedStep(a,0,0)){
        const auto blade=host.ownedKatana(slot);
        if(blade<64){
            s.katanaSlot=blade;s.katanaGeneration=ActorLifetime::generation(blade);
            s.bladeKind=BladeKind::Katana;
            s.queuedArmed=StockKneeKatana;s.armedAction=requested;s.armedMotion=at<uint16_t>(r,2);
            return requested;
        }
    }
    if(wound==LeftArm&&clawFamily(family)&&clawLeftMovementLoaded[family-1]&&s.armedRecovered&&
       !animation[0x25f8]&&(forward||idle)){
        if(leftClawMove(s.rootPose)&&key==poseKey(slot,s.rootPose)){
            if(auto next=decideWoundedAction(slot))return next;
            return std::nullopt;
        }
        if(forward&&key==poseKey(slot,LeftArmIdle)&&armedRange(a,false,8.0f)&&
           matches(host.actionRecord(a,crawlAction(a)),0,6,nativeActions(a).crawlCategory,2)){
            s.queuedArmMove=ClawLeftMoveStart;
            return crawlAction(a);
        }
    }
    if(wound==LeftArm&&((armedComboEnabled&&(stockSwordNinja(a)||kind==68||sai))||standingClaw)){
        if(armedPose(s.rootPose)){
            if(katana||forward||lateral||upright||idle){
                if(auto next=continueArmedCombo(a,slot,s))return next;
                if(armedPose(s.rootPose)&&key==poseKey(slot,s.rootPose)&&
                   at<float>(animation,0x2680)<armedStopFrame(slot,s.rootPose)&&sameHeldBlade(slot,s))
                    return std::nullopt;
            }
            stopArmedCombo(slot,s);
        }
        // The host can circle or step between recovering and committing its
        // attack. Its accepted sword request supplies the opening decision.
        // Stock 55/56 share 405, a distinct single strike using held
        // member 0. Keep stock 41 as the separate combo opening.
        const bool single=standingClaw&&clawSingleLoaded[family-1]&&(requested==55||requested==56)&&
            matches(r,0,405,13,2);
        const bool opening=standingClaw?(single||(requested==41&&matches(r,0,400,13,2))):katana&&r[6]==13&&r[7]==2;
        if(opening&&s.armedRecovered&&armedRange(a,standingClaw,standingClaw?1.65f:3.0f)){
            const unsigned blade=standingClaw?host.ownedClaw(slot):
                sai&&host.ownedSai?host.ownedSai(slot):host.ownedKatana(slot);
            if(blade<64){
                s.katanaSlot=blade;s.katanaGeneration=ActorLifetime::generation(blade);
                s.bladeKind=standingClaw?BladeKind::Claw:sai?BladeKind::Sai:BladeKind::Katana;
                s.queuedArmed=single?ClawSingle:KatanaOpen;s.armedAction=requested;s.armedMotion=at<uint16_t>(r,2);
            }
        }
    }
    if(strikeInProgress(slot)&&strikePose(s.rootPose)&&key==poseKey(slot,s.rootPose)&&
       !animation[0x25f8]&&at<float>(animation,0x2680)<poseClip(slot,s.rootPose).root.size()&&
       (forward||lateral||upright||idle))return std::nullopt;
    if(s.rootPose==StockKneeKatana&&!(forward||lateral||upright||idle))
        stopArmedCombo(slot,s);
    if(wound==RightArm&&pursuingNinja(a)&&s.rootPose==ArmStrike&&key==poseKey(slot,ArmStrike)&&
       !animation[0x25f8]&&(idle||forward||lateral||upright)&&
       std::isfinite(at<float>(animation,0x2680))&&
       at<float>(animation,0x2680)>=poseClip(slot,ArmStrike).root.size()&&
       matches(host.actionRecord(a,0),0,1,0,255)&&host.groundedStep(a,0,0))return 0;
    const bool lowerAttackRequest=pursuingNinja(a)&&katana&&(poseFamily(slot)||requested<77);
    if((wound==RightArm||wound==BothArms)&&(katana||otherBlade)){
        if(wound==RightArm&&handStrikeEnabled&&lowerAttackRequest&&key==poseKey(slot,ArmIdle)&&
           queueStandingStrike(a,slot,s))return strikeAction(a);
        s.keepMotion=wound==RightArm&&at<uint16_t>(a,0x2818)==0&&at<uint16_t>(a,0x2824)==1&&
            (key==poseKey(slot,ArmRecovery)||key==poseKey(slot,ArmIdle))&&!animation[0x25f8];
        if(!s.restrictionLogged){
            char line[112];snprintf(line,sizeof(line),"Wounded katana action redirected: slot=%u action=%u -> neutral",slot,requested);
            host.log(line);s.restrictionLogged=true;
        }
        return 0;
    }
    if(low&&ownsKneeDecision(slot)){
        if(forward||lateral||upright)return std::nullopt;
        if(idle&&(at<uint16_t>(a,0x2818)==0||
           at<float>(animation,0x2680)<poseClip(slot,s.rootPose).root.size()))return std::nullopt;
    }
    if(low){
        // A distinct native hit can break the pose lease. After it ends,
        // enter low idle on a grounded standing request before moving again.
        if((upright||forward||lateral)&&!s.pending&&!s.reaction&&!s.recoverNow&&!s.recovery&&
           matches(host.actionRecord(a,0),0,1,0,255)&&host.groundedStep(a,0,0))return 0;
    }
    // Authentic genin1819 CB: 106/209/category103 -> 2/799/category2
    // -> 0/1. Wait for the SAME hit's real combat+660 consumer to choose106;
    // actor+281e alone does not describe the incoming-contact lifecycle.
    const bool groundedReaction=r&&at<uint16_t>(r,0)==recoveryAction(a)&&at<uint16_t>(r,4)==0&&r[6]==103&&r[7]==2;
    const bool groundedKneeReaction=(low||s.combinedKneeEntry)&&groundedReaction;
    if(s.combinedKneeEntry&&s.pending&&r&&r[6]==108){
        s.reactionAction=requested;
        s.reactionMotion=at<uint16_t>(r,2);
    }
    // Source recovery can publish the fatal low-idle branch (47f / 152)
    // after a new knee wound on the same previously one-armed actor. A
    // native launch still plays first. Only its confirmed grounded idle can
    // carry the pending collapse if it never used the usual 2 / 799 route.
    if(s.combinedReactionSeen&&idle&&host.groundedStep(a,0,0)){
        s.collapse=true;
        return requested;
    }
    const bool laterKneeHit=kneeRehitEnabled&&low&&groundedKneeReaction&&
        (disarmedKnee||s.kneeSettled||s.kneeHitWindow||hasLowKneePose(slot))&&host.groundedStep(a,0,0);
    if(!laterKneeHit&&r&&(r[6]==103||r[6]==108))s.kneeHitWindow=0;
    const bool rightArmReaction=wound==RightArm&&(s.longArmReaction?
        groundedReaction&&host.groundedStep(a,0,0):requested==nativeActions(a).reaction&&matches(r,recoveryAction(a),209,103,2));
    const bool incoming=laterKneeHit||(s.pending&&(groundedKneeReaction||
        (wound==LeftArm&&s.leftArmReaction!=PoseCount&&groundedReaction)||
        rightArmReaction));
    bool fallback=s.recovery&&requested==recoveryAction(a)&&recoveryRow(a,r,false)&&
        at<uint16_t>(a,0x2818)==s.reactionAction&&at<uint16_t>(a,0x2824)==s.reactionMotion&&
        (wound==LeftKnee||disarmedKnee||combinedWound(wound)||key==poseKey(slot,ArmReaction)||key==poseKey(slot,ArmSeverLong)||
         (wound==LeftArm&&s.leftArmReaction!=PoseCount&&key==poseKey(slot,s.leftArmReaction)));
    // A genuine grounded hit can take its original recovery handoff. Keep
    // the native hit itself and use the source already-wounded settle only
    // on the matched action1 fallback, after the initial sever is over.
    if(!incoming&&!fallback&&!s.pending&&!s.recovery&&clawFamily(family)&&clawSettleLoaded[family-1]&&
       (wound==LeftArm||wound==RightArm)&&requested==recoveryAction(a)&&
       recoveryRow(a,r)&&!animation[0x25f8]&&host.groundedStep(a,0,0)){
        const auto current=host.actionRecord(a,at<uint16_t>(a,0x2818));
        if(current&&current[6]==103&&current[7]==2&&at<uint16_t>(current,0)==requested&&
           !at<uint16_t>(current,4)&&at<uint16_t>(a,0x2824)==at<uint16_t>(current,2))
            s.queuedClawSettle=wound==LeftArm?ClawLeftSettle:ClawRightSettle;
    }
    if(incoming){
        s.pending=false;s.reaction=true;
        s.kneeRehit=laterKneeHit;
        if(laterKneeHit||!groundedKneeReaction||!host.groundedStep(a,0,0))s.kneeSeverReaction=PoseCount;
        s.reactionAction=requested;s.reactionMotion=at<uint16_t>(r,2);
    }
    else if(fallback){
        s.recovery=false;
        if(s.combinedKneeEntry&&s.settleBeforeCollapse&&kneeSeverPose(s.rootPose))
            s.recoverNow=host.groundedStep(a,0,0);
        else if(s.combinedKneeEntry)s.collapse=host.groundedStep(a,0,0);
        else s.recoverNow=true;
    }
    else{
        s.reaction=s.recoverNow=s.recovery=false;
        // Preserve the ordinary selections preceding the staged hit, but
        // decline replacement if that hit chooses another reaction family.
        if(r&&(r[6]==103||r[6]==108)){
            s.pending=false;
            s.kneeSeverReaction=PoseCount;
            s.longArmReaction=false;
            if(r[6]!=108&&!s.combinedReactionSeen)s.combinedKneeEntry=false;
        }
    }
    return requested;
}
bool takeCombinedCollapse(Byte* a,uint16_t requested){
    if((requested!=0&&requested!=recoveryAction(a))||!kneeEnabled)return false;
    const unsigned slot=slotOf(a);
    const auto wound=livingWound(slot);
    if(!combinedWound(wound)||!same(slot,wound))return false;
    auto& s=states[slot];
    const bool collapse=s.combinedKneeEntry&&s.collapse;
    s.collapse=false;
    if(collapse)s.combinedKneeEntry=s.combinedReactionSeen=false;
    return collapse;
}
bool beforeSetAction(Byte* a){
    if(!armEnabled)return false;
    unsigned slot=slotOf(a);
    if(livingWound(slot)!=RightArm||!same(slot,RightArm))return false;
    auto& s=states[slot];bool keep=s.keepMotion;s.keepMotion=false;
    auto animation=host.animation(slot);unsigned key=at<uint16_t>(animation,0x25f6);
    return keep&&at<uint16_t>(a,0x2818)==0&&at<uint16_t>(a,0x2824)==1&&
        (key==poseKey(slot,ArmRecovery)||key==poseKey(slot,ArmIdle))&&!animation[0x25f8];
}
void initializeMotion(Byte* a,Byte* animationState){
    if(!armEnabled&&!leftArmEnabled&&!kneeEnabled)return;
    const unsigned slot=slotOf(a);
    const auto wound=livingWound(slot);
    if(!wound||!same(slot,wound))return;
    auto& s=states[slot];
    stopExternalBlade(slot,s);
    Pose pose=PoseCount;
    unsigned action=at<uint16_t>(a,0x2818),motion=at<uint16_t>(a,0x2824);
    if(s.combinedKneeEntry&&action==s.reactionAction&&motion==s.reactionMotion)
        s.combinedReactionSeen=true;
    const char* phase=nullptr;
    const auto family=poseFamily(slot);
    const bool groundWound=wound==LeftKnee||(family==3&&combinedWound(wound));
    const auto groundActions=groundWound?familyKneeGround(family):nullptr;
    const bool stockKneeSettle=kneeSettleLoaded&&kneeSeverPose(s.rootPose)&&host.ownedKatana&&
        ((wound==LeftKnee&&host.ownedKatana(slot)<64)||s.settleBeforeCollapse);
    const bool wasCrawling=kneeAdvancePose(s.rootPose);
    const bool carryKneeHeading=wasCrawling||kneeIdlePose(s.rootPose);
    s.rootPose=PoseCount;
    uint16_t* evadeScript=nullptr;
    if(wound==RightArm&&clawFamily(family)&&clawRightEvadeLoaded[family-1]&&motion==63&&
       (action==12||action==15)&&matches(host.actionRecord(a,action),0,63,action==12?35:69,2)&&
       host.groundedStep(a,0,0))
        evadeScript=clawRightEvadeScript(animationState,family);
    if(evadeScript){
        // Native action selection, move timing and defensive state remain owned by Sigma 1.
        pose=ClawRightEvade;phase="source right-arm claw sidestep 63";
        s.pursuitStarted=false;
    }else if(armMovePose(s.queuedArmMove)&&
       (leftClawMove(s.queuedArmMove)?wound==LeftArm&&clawFamily(poseFamily(slot)):wound==RightArm&&pursuingNinja(a))&&
       (armMoveBrake(s.queuedArmMove)?action==recoveryAction(a)&&motion==799:action==crawlAction(a)&&motion==6)){
        pose=s.queuedArmMove;
        phase=leftClawMove(pose)?"source left-arm claw approach":
            pose==ArmMoveStart?"source right-arm approach125":
            pose==ArmMoveLoop?"source right-arm approach126":"source right-arm stop127";
    }else if(clawSettlePose(s.queuedClawSettle)&&action==recoveryAction(a)&&motion==799&&
             s.queuedClawSettle==(wound==LeftArm?ClawLeftSettle:ClawRightSettle)&&host.groundedStep(a,0,0)){
        pose=s.queuedClawSettle;
        phase=wound==LeftArm?"source left-arm settle 184":"source right-arm settle 185";
    }else if((armedPose(s.queuedArmed)||s.queuedArmed==StockKneeKatana)&&
       action==s.armedAction&&motion==s.armedMotion&&sameHeldBlade(slot,s)){
        pose=s.queuedArmed;
        phase=pose==StockKneeKatana?(s.bladeKind==BladeKind::Claw?"source knee claw 193":"stock knee katana 193"):
            pose==ClawSingle?"source standing single claw slash 400":
            pose==ClawEvadeFollow?"source surviving left claw evade follow-up 412":
            s.bladeKind==BladeKind::Claw?"source standing claw slash":
            pose==KatanaOpen?"armed katana opening":pose==KatanaFollow?"armed katana follow-up":
            pose==KatanaDouble?"armed katana double strike":"armed katana finish";
    }else if(strikePose(s.queuedStrike)&&action==strikeAction(a)&&motion==strikeMotion(a)){
        pose=s.queuedStrike;
        phase=clawKickPose(pose)?"source claw kick":
            pose==ArmStrike?"remaining-hand strike":
            pose==KneeShuriken?"stock knee shuriken 190":
            pose==ClawKneeThrow?"source enhanced claw knee throw 190":"left-knee lunge";
        if(pose==ClawKneeThrow)s.clawThrowReleased=false;
        s.strikeCooldown=static_cast<unsigned>(poseClip(slot,pose).root.size())+20;
    }else if(kneeEscapePose(s.queuedKneeEscape)&&wound==LeftKnee&&
             ((s.queuedKneeEscape==KneeEscapeLanding&&action==0&&motion==1)||
              (s.queuedKneeEscape==KneeEscapeRecovery&&action==recoveryAction(a)&&motion==799))){
        pose=s.queuedKneeEscape;
        phase=pose==KneeEscapeLanding?"source knee escape landing 780":"source knee escape recovery 384";
    }else if(groundWound&&motion==780&&
             ((action==340&&naturalKneeLandingLoaded&&stockSwordNinja(a)&&
               host.ownedKatana(slot)<64&&matches(host.actionRecord(a,340),338,780,255,255))||
              (groundActions&&matchesKneeGround(a,action,motion,groundActions->landing)))&&host.groundedStep(a,0,0)){
        pose=KneeNativeFrontLanding;phase="native front landing with source knee 780";
    }else if(groundWound&&motion==383&&
             ((action==342&&naturalKneeLandingLoaded&&stockSwordNinja(a)&&
               host.ownedKatana(slot)<64&&matches(host.actionRecord(a,342),0,383,158,2))||
              (groundActions&&matchesKneeGround(a,action,motion,groundActions->front)))&&host.groundedStep(a,0,0)){
        pose=KneeNativeFrontRecovery;phase="native front get-up with source knee 384";
    }else if(groundActions==&EnhancedClawGround&&enhancedClawBackLandingLoaded&&
             matchesKneeGround(a,action,motion,groundActions->backLanding)&&host.groundedStep(a,0,0)){
        pose=ClawKneeBackLanding;phase="enhanced claw native back landing with source knee 785";
    }else if(groundWound&&motion==393&&
             ((naturalKneeBackLoaded&&stockSwordNinja(a)&&host.ownedKatana(slot)<64&&
               action==343&&matches(host.actionRecord(a,343),0,393,158,2))||
              (groundActions&&((groundActions==&EnhancedClawGround&&enhancedClawBackLoaded)||
                               (groundActions==&SaiGround&&saiBackRecoveryLoaded))&&
               matchesKneeGround(a,action,motion,groundActions->back)))&&host.groundedStep(a,0,0)){
        pose=KneeNativeBackRecovery;phase="native back get-up with source knee 394";
    }else if(s.reaction&&action==s.reactionAction&&motion==s.reactionMotion){
        s.kneeHitWindow=0;
        s.reaction=false;s.recovery=true;
        if(wound==RightArm){
            pose=s.longArmReaction?ArmSeverLong:ArmReaction;
            phase=pose==ArmSeverLong?"source right-arm sever 511":"arm reaction";
            s.longArmReaction=false;
        }
        if(wound==LeftArm){pose=s.leftArmReaction;phase="armed left-arm reaction";}
        if(usesLowPosture(wound,s)&&s.kneeRehit){
            pose=KneeHit;phase="grounded knee hit";++groundedHitSequences[slot];
        }
        if(kneeSeverPose(s.kneeSeverReaction)&&host.groundedStep(a,0,0)){
            pose=s.kneeSeverReaction;
            phase=pose==KneeSeverShort?"source left-knee sever 501":"source left-knee sever 505";
            s.settleBeforeCollapse=s.combinedKneeEntry;
        }
        s.kneeSeverReaction=PoseCount;
    }else if(action==recoveryAction(a)&&motion==799&&s.recoverNow){
        s.recoverNow=s.recovery=false;
        if(wound==RightArm){pose=ArmRecovery;phase="arm recovery";}
        else if(wound==LeftArm){pose=LeftArmRecovery;phase="armed left-arm recovery";}
        else if(stockKneeSettle&&host.groundedStep(a,0,0)){
            pose=KneeSettle;phase="source knee settle 177";
        }
        else if(host.groundedStep(a,0,0)){
            pose=s.kneeRehit?KneeHitRecovery:KneeRecovery;
            phase=s.kneeRehit?"grounded knee hit recovery":"knee recovery";
        }
        s.kneeRehit=false;
    }else if(action==0&&motion==1){
        s.recovery=false;
        if(wound==RightArm){pose=ArmIdle;phase="arm stance";}
        else if(wound==LeftArm){pose=LeftArmIdle;phase="armed left-arm stance";s.armedRecovered=true;}
        else if(usesLowPosture(wound,s)&&matches(host.actionRecord(a,0),0,1,0,255)&&host.groundedStep(a,0,0)){
            const bool stockSword=stockKneeIdleLoaded&&wound==LeftKnee&&stockSwordNinja(a)&&
                host.ownedKatana&&host.ownedKatana(slot)<64;
            pose=stockSword?StockKneeIdle:KneeIdle;
            phase=wound==Wounds::DisarmedKneeWound?"disarmed knee idle":stockSword?"stock sword knee idle 176":"knee idle";
            s.kneeSettled=true;
        }
    }else if(usesLowPosture(wound,s)&&action==crawlAction(a)&&motion==6&&
             (s.advance||(wasCrawling&&stockSwordNinja(a)&&
              matches(host.actionRecord(a,action),0,6,9,2)&&host.groundedStep(a,0,0)))){
        // Native setup may reinitialize this same carrier without another
        // action request. Keep its low pose under the existing wound lease.
        const bool stockSword=stockKneeAdvanceLoaded&&wound==LeftKnee&&stockSwordNinja(a)&&
                host.ownedKatana&&host.ownedKatana(slot)<64;
        pose=stockSword?StockKneeAdvance:KneeAdvance;
        phase=stockSword?"stock sword knee advance 180":"knee advance";
    }
    s.advance=false;
    s.queuedStrike=s.queuedArmed=s.queuedArmMove=PoseCount;
    s.queuedKneeEscape=s.queuedClawSettle=PoseCount;
    if(pose!=PoseCount){
        auto script=evadeScript?evadeScript:
            family?clawScripts[family-1][pose].data():scripts[pose];
        if(pose==StockKneeKatana)s.lowSwordAudioCursor=0;
        if(armedPose(pose)||clawKickPose(pose)||pose==ClawKneeThrow)s.armedAudioCursor=0;
        if(hasRootAdapter(pose)){
            s.rootPose=pose;s.rootFrame=s.movementFrame=static_cast<float>(script[2]);
            // A native carrier may reorient the actor while entering action3.
            // Keep the established navigation bearing through125/126 and crawl
            // handoffs; reseeding from that carrier produces another half-turn.
            if(!advancingPose(pose)&&!(kneeIdlePose(pose)&&carryKneeHeading))
                s.pursuitStarted=false;
        }
        if(pose==ArmIdle)s.pursuitStarted=false;
        const auto poseBit=uint64_t{1}<<pose;
        poseLeases[family][slot]|=poseBit;
        at<uint16_t*>(animationState,0x25d0)=script;at<uint16_t*>(animationState,0x25e8)=script;
        // The crawl and wounded attack loops can restart many times for the
        // same actor. A synchronous diagnostic on every lap adds disk work.
        if(!(s.reportedPoses&poseBit)){
            s.reportedPoses|=poseBit;
            char line[96];snprintf(line,sizeof(line),"Wounded behavior: slot=%u %s",slot,phase);host.log(line);
        }
    }
}

static std::array<float,2> sampleRoot(const Clip& clip,float frame){
    const auto i=static_cast<size_t>(frame)-1;
    auto value=clip.root[i];
    if(i+1<clip.root.size()){
        const float alpha=frame-static_cast<float>(i+1);
        for(unsigned j=0;j<2;j++)value[j]+=(clip.root[i+1][j]-value[j])*alpha;
    }
    return value;
}

void beforeRootUpdate(Byte* a){
    if(!kneeEnabled&&!handStrikeEnabled&&!armedComboEnabled&&!longArmLoaded&&!armMovementLoaded)return;
    const unsigned slot=slotOf(a);
    if(!same(slot,livingWound(slot)))return;
    auto& s=states[slot];
    if(s.rootPose==PoseCount)return;
    auto animation=host.animation(slot);
    const auto pose=s.rootPose;
    const auto action=at<uint16_t>(a,0x2818);
    if(at<uint16_t>(animation,0x25f6)!=poseKey(slot,pose)||
       action!=nativePoseAction(a,s))return;

    const auto& clip=poseClip(slot,pose);
    const float frame=at<float>(animation,0x2680);
    if(!std::isfinite(frame)||frame<1)return;
    const float current=std::clamp(frame,1.0f,static_cast<float>(clip.root.size()));
    const auto now=sampleRoot(clip,current);
    const auto prior=sampleRoot(clip,s.rootFrame);
    const float dx=now[0]-prior[0],dz=now[1]-prior[1];
    const float elapsed=current-s.rootFrame;
    bool translate=!kneeIdlePose(pose)&&elapsed>0&&std::abs(dx)+std::abs(dz)<=0.15f&&(dx!=0||dz!=0);
    // Locomotion is consumed once by the native combat movement pass. This
    // stage pass only removes its authored root travel from the skeleton;
    // writing world travel here is overwritten by6406e0's cached basis.
    if(advancingPose(pose))translate=false;
    if(translate)translate=host.groundedStep(a,dx,dz);
    s.rootFrame=current;
    // The native root update consumes f0/f8 and adds them to 940/948.
    // Keep the full authored X/Z out of the skeletal pose even when a wall
    // blocks world travel. The engine still resolves vertical support.
    at<float>(a,0xf0)=translate?dx:0.0f;
    at<float>(a,0xf8)=translate?dz:0.0f;
    at<float>(a,0x940)=now[0]-clip.root[0][0]-at<float>(a,0xf0);
    at<float>(a,0x948)=now[1]-clip.root[0][1]-at<float>(a,0xf8);
}

void* lookup(uint8_t slot,int16_t key){
    if(slot==0||slot>=64)return nullptr;
    if(key>=PrivatePose::ClawEvadeFollowBase&&key<PrivatePose::ClawEvadeFollowBase+2){
        const unsigned family=key-PrivatePose::ClawEvadeFollowBase;
        return (poseLeases[family+1][slot]&(uint64_t{1}<<ClawEvadeFollow))?
            clawClips[family][ClawEvadeFollow].bytes.data()+32:nullptr;
    }
    if(key<PrivatePose::WoundReaction||key>PrivatePose::ClawArmSettleBase+3)return nullptr;
    for(unsigned family=0;family<4;++family)for(unsigned i=0;i<PoseCount;++i){
        const auto selected=familyPoseKey(family,static_cast<Pose>(i));
        if(key==selected&&(poseLeases[family][slot]&(uint64_t{1}<<i)))
            return (family?clawClips[family-1][i]:clips[i]).bytes.data()+32;
    }
    return nullptr;
}
bool initialize(const Host& h,const wchar_t* directory){
    host=h;
    armEnabled=leftArmEnabled=kneeEnabled=handStrikeEnabled=lungeEnabled=kneeRehitEnabled=armedComboEnabled=false;
    kneeSeverEnabled=kneeSettleLoaded=longArmLoaded=stockKneeIdleLoaded=false;
    kneeEscapeLoaded=stockKneeAdvanceLoaded=naturalKneeLandingLoaded=stockKneeKatanaLoaded=false;
    naturalKneeBackLoaded=armMovementLoaded=saiLowBladeLoaded=saiLowGrabLoaded=clawLowBlastLoaded=clawKicksLoaded=false;
    clawLowBladeLoaded={};clawRightEvadeLoaded={};clawSingleLoaded={};
    clawEvadeFollowLoaded={};
    clawLowHoldLoaded=false;
    clawStandBladeLoaded={};clawLeftMovementLoaded={};clawSettleLoaded={};
    enhancedClawLowLoaded=clawThrowLoaded=false;
    clawLoaded={};familyLowLoaded={};enhancedClawBackLoaded=enhancedClawBackLandingLoaded=false;
    saiBackRecoveryLoaded=false;
    states={};poseLeases={};groundedHitSequences={};kneeBlastEnabled=kneeShurikenEnabled=false;
    std::wstring dir(directory);
    traceTransitions=GetPrivateProfileIntW(L"Debug",L"WoundedTransitions",0,(dir+L"\\Obliteration.ini").c_str())!=0;
    if(!GetPrivateProfileIntW(L"Combat",L"ExperimentalWoundedBehavior",1,(dir+L"\\Obliteration.ini").c_str())){
        host.log("Wounded behavior disabled by INI; existing injury/OT remains available.");return false;}
    dir+=L"\\ObliterationCombatData\\";
    armEnabled=load(dir+L"arm-loss-reaction.sga",ArmReaction,820,510,23)&&
        load(dir+L"arm-loss-recovery.sga",ArmRecovery,1096,189,41)&&
        load(dir+L"arm-wounded-stance.sga",ArmIdle,1096,183,75);
    armMovementLoaded=armEnabled&&host.groundedStep&&host.targetDirection&&
        load(dir+L"right-arm-move-125.sga",ArmMoveStart,1096,125,25)&&
        load(dir+L"right-arm-move-126.sga",ArmMoveLoop,1096,126,80)&&
        load(dir+L"right-arm-move-127.sga",ArmMoveStop,1096,127,25);
    longArmLoaded=armEnabled&&host.groundedStep&&load(dir+L"arm-loss-reaction-511.sga",ArmSeverLong,820,511,131);
    leftArmEnabled=load(dir+L"left-arm-hit-500.sga",LeftArmQuick,820,500,62)&&
        load(dir+L"left-arm-hit-504.sga",LeftArmLong,820,504,125)&&
        load(dir+L"left-arm-recovery.sga",LeftArmRecovery,1096,188,29)&&
        load(dir+L"left-arm-stance.sga",LeftArmIdle,1096,182,75);
    armedComboEnabled=leftArmEnabled&&host.ownedKatana&&host.stopKatana&&host.groundedStep&&host.targetDirection&&
        load(dir+L"left-arm-katana-400.sga",KatanaOpen,1096,400,55)&&
        load(dir+L"left-arm-katana-401.sga",KatanaFollow,1096,401,50)&&
        load(dir+L"left-arm-katana-402.sga",KatanaDouble,1096,402,67)&&
        load(dir+L"left-arm-katana-403.sga",KatanaFinish,1096,403,79);
    kneeEnabled=host.kneeDecisionHook&&host.groundedStep&&load(dir+L"left-knee-recovery.sga",KneeRecovery,1096,959,63)&&
        load(dir+L"left-knee-base.sga",KneeIdle,1096,950,80)&&
        load(dir+L"left-knee-followup.sga",KneeAdvance,1096,952,60);
    kneeRehitEnabled=kneeEnabled&&load(dir+L"left-knee-hit.sga",KneeHit,1096,841,10)&&
        load(dir+L"left-knee-hit-recovery.sga",KneeHitRecovery,1096,960,50);
    kneeSeverEnabled=kneeEnabled&&load(dir+L"left-knee-sever-501.sga",KneeSeverShort,820,501,30)&&
        load(dir+L"left-knee-sever-505.sga",KneeSeverLong,820,505,90);
    kneeSettleLoaded=kneeSeverEnabled&&load(dir+L"unarmed-knee-settle-177.sga",KneeSettle,1096,177,15);
    stockKneeIdleLoaded=kneeEnabled&&load(dir+L"stock-knee-idle-176.sga",StockKneeIdle,1096,176,80);
    stockKneeAdvanceLoaded=stockKneeIdleLoaded&&host.ownedKatana&&
        load(dir+L"stock-knee-advance-180.sga",StockKneeAdvance,1096,180,60);
    stockKneeKatanaLoaded=stockKneeAdvanceLoaded&&host.stopKatana&&
        load(dir+L"stock-knee-katana-193.sga",StockKneeKatana,1096,193,100);
    kneeEscapeLoaded=stockKneeIdleLoaded&&host.ownedKatana&&
        load(dir+L"knee-escape-landing-780.sga",KneeEscapeLanding,1096,780,12)&&
        load(dir+L"knee-escape-recovery-384.sga",KneeEscapeRecovery,1096,384,63);
    naturalKneeLandingLoaded=kneeEscapeLoaded&&
        load(dir+L"knee-escape-landing-780.sga",KneeNativeFrontLanding,1096,780,12)&&
        load(dir+L"knee-escape-recovery-384.sga",KneeNativeFrontRecovery,1096,384,63);
    naturalKneeBackLoaded=kneeEscapeLoaded&&
        load(dir+L"knee-back-recovery-394.sga",KneeNativeBackRecovery,1096,394,50);
    if(host.startStrike&&host.targetDirection&&host.groundedStep){
        handStrikeEnabled=armEnabled&&load(dir+L"right-arm-attack.sga",ArmStrike,1096,688,87);
        lungeEnabled=kneeEnabled&&load(dir+L"left-knee-attack.sga",KneeLunge,1096,690,86);
        kneeBlastEnabled=lungeEnabled&&host.kneeBlastAvailable&&host.ownedKatana&&
            load(dir+L"1096-681.sga",KneeBlastLunge,1096,681,86);
        kneeShurikenEnabled=stockKneeIdleLoaded&&host.kneeShurikenAvailable&&host.ownedKatana&&
            load(dir+L"stock-knee-shuriken-190.sga",KneeShuriken,1096,190,58);
    }
    struct ClawPose {Pose role;unsigned source,frames,start;};
    constexpr ClawPose clawPoses[]={
        {ArmRecovery,189,41,1},{ArmIdle,183,75,5},
        {LeftArmRecovery,188,29,3},{LeftArmIdle,182,75,5},
        {ArmStrike,680,93,3},{ArmMoveStart,125,25,3},{ArmMoveLoop,126,80,1},{ArmMoveStop,127,25,1}
    };
    for(unsigned family=0;family<2;++family){
        const unsigned bank=family?1335:1092;
        bool loaded=host.actions&&host.startStrike&&host.clawContactReady&&armMovementLoaded&&leftArmEnabled;
        for(const auto& row:clawPoses){
            const auto path=dir+L"claw-"+std::to_wstring(bank)+L"-"+std::to_wstring(row.source)+L".sga";
            loaded=loadInto(path,clawClips[family][row.role],row.role,bank,row.source,row.frames)&&loaded;
            std::copy(std::begin(scripts[row.role]),std::end(scripts[row.role]),clawScripts[family][row.role].begin());
            auto& script=clawScripts[family][row.role];
            script[1]=static_cast<uint16_t>((family?PrivatePose::EnhancedClawWoundBase:PrivatePose::ClawWoundBase)+row.role);
            script[2]=static_cast<uint16_t>(row.source==680&&family?1:row.start);
        }
        // Fresh source1089/1336 sever rows use shared510/511/500/504,
        // then their own189/188 recovery and183/182 idle. Primary185/184
        // are already-wounded reactions, not substitutes for the fresh cut.
        struct SharedCut {Pose role;const wchar_t* file;unsigned source,frames;};
        constexpr SharedCut sharedCuts[]={
            {ArmReaction,L"arm-loss-reaction.sga",510,23},
            {ArmSeverLong,L"arm-loss-reaction-511.sga",511,131},
            {LeftArmQuick,L"left-arm-hit-500.sga",500,62},
            {LeftArmLong,L"left-arm-hit-504.sga",504,125}};
        for(const auto& row:sharedCuts){
            loaded=loadInto(dir+row.file,clawClips[family][row.role],row.role,820,row.source,row.frames)&&loaded;
            std::copy(std::begin(scripts[row.role]),std::end(scripts[row.role]),clawScripts[family][row.role].begin());
            auto& script=clawScripts[family][row.role];
            script[1]=static_cast<uint16_t>((family?PrivatePose::EnhancedClawWoundBase:PrivatePose::ClawWoundBase)+row.role);
            script[2]=1;
        }
        clawLoaded[family]=loaded;
        if(loaded&&host.groundedStep)
            clawRightEvadeLoaded[family]=loadInto(dir+std::to_wstring(bank)+L"-63.sga",
                clawClips[family][ClawRightEvade],ClawRightEvade,bank,63,35);
        if(loaded)host.log(family?"Enhanced clawed humanoid source cut/recovery/pursuit/680 enabled.":"Clawed humanoid source cut/recovery/pursuit/680 enabled.");
    }
    struct SaiPose {Pose role;unsigned source,frames,start;};
    constexpr SaiPose saiPoses[]={
        {ArmRecovery,189,41,1},{ArmIdle,183,75,5},
        {LeftArmRecovery,188,29,3},{LeftArmIdle,182,75,5},
        {ArmStrike,688,87,3},{ArmMoveStart,125,25,3},{ArmMoveLoop,126,80,1},{ArmMoveStop,127,25,1},
        {KatanaOpen,400,52,3},{KatanaFollow,401,47,1},{KatanaDouble,402,74,1},{KatanaFinish,403,45,1}
    };
    bool saiLoaded=host.actions&&host.ownedSai&&host.saiMode&&armMovementLoaded&&leftArmEnabled;
    for(const auto& row:saiPoses){
        const auto path=dir+L"sai-1264-"+std::to_wstring(row.source)+L".sga";
        saiLoaded=loadInto(path,clawClips[2][row.role],row.role,1264,row.source,row.frames)&&saiLoaded;
        auto& script=clawScripts[2][row.role];script={};
        script[0]=3;script[1]=static_cast<uint16_t>(PrivatePose::SaiWoundBase+row.role);
        script[2]=static_cast<uint16_t>(row.start);script[3]=2;script[4]=10;
        if(armedPose(row.role)){
            constexpr unsigned ready[]{22,19,29,45};
            script[5]=0;script[6]=static_cast<uint16_t>(ready[row.role-KatanaOpen]);script[7]=8;script[8]=65535;
        }else if(row.role==ArmIdle||row.role==LeftArmIdle){script[5]=7;script[6]=65535;}
        else script[5]=65535;
    }
    for(const auto& row:std::array<SaiPose,4>{{{ArmReaction,510,23,1},{ArmSeverLong,511,131,1},
                                           {LeftArmQuick,500,62,1},{LeftArmLong,504,125,1}}}){
        const wchar_t* file=row.role==ArmReaction?L"arm-loss-reaction.sga":row.role==ArmSeverLong?
            L"arm-loss-reaction-511.sga":row.role==LeftArmQuick?L"left-arm-hit-500.sga":L"left-arm-hit-504.sga";
        saiLoaded=loadInto(dir+file,clawClips[2][row.role],row.role,820,row.source,row.frames)&&saiLoaded;
        auto& script=clawScripts[2][row.role];script={};
        script[0]=3;script[1]=static_cast<uint16_t>(PrivatePose::SaiWoundBase+row.role);script[2]=1;
        script[3]=2;script[4]=10;script[5]=65535;
    }
    clawLoaded[2]=saiLoaded;
    if(saiLoaded)host.log("Dual-Sai arm source poses and native remaining-blade contact enabled.");
    const std::array<unsigned,3> lowBanks{1092,1335,1264};
    struct LowPose {Pose role;unsigned motion,frames,start;};
    constexpr LowPose lowPoses[]{
        {KneeIdle,176,80,1},{KneeAdvance,180,60,3},{KneeRecovery,177,15,1},
        {KneeHit,389,60,1},{KneeHitRecovery,384,63,17},
        {KneeSeverShort,501,30,1},{KneeSeverLong,505,90,1},
        {KneeEscapeLanding,780,12,10},{KneeEscapeRecovery,384,63,17},
    };
    const std::array<uint16_t,3> bases{
        PrivatePose::ClawWoundBase,PrivatePose::EnhancedClawWoundBase,PrivatePose::SaiWoundBase
    };
    for(unsigned family=0;family<lowBanks.size();++family){
        bool valid=kneeEnabled&&kneeRehitEnabled&&host.actions&&host.targetDirection;
        for(const auto& row:lowPoses){
            const unsigned bank=row.role==KneeHit||kneeSeverPose(row.role)?820:lowBanks[family];
            const auto file=dir+(row.role==KneeSeverShort?L"left-knee-sever-501.sga":
                row.role==KneeSeverLong?L"left-knee-sever-505.sga":
                std::to_wstring(bank)+L"-"+std::to_wstring(row.motion)+L".sga");
            valid=loadInto(file,clawClips[family][row.role],row.role,bank,row.motion,row.frames)&&valid;
            auto& script=clawScripts[family][row.role];
            script={3,static_cast<uint16_t>(bases[family]+row.role),static_cast<uint16_t>(row.start),2,10,65535};
            if(row.role==KneeIdle){script[5]=7;script[6]=65535;}
        }
        familyLowLoaded[family]=valid;
        if(valid)host.log(family==2?"Dual-Sai source low movement and reactions enabled.":
            family==1?"Enhanced claw source low movement and reactions enabled.":
                      "Claw source low movement and reactions enabled.");
    }
    for(unsigned family=0;family<lowBanks.size();++family){
        if(!familyLowLoaded[family])continue;
        // World standard 653/780 -> 705/384, enhanced 659/780 -> 711/384,
        // and Yonin 671/780 -> 723/384 retain their own landing and recovery.
        clawClips[family][KneeNativeFrontLanding]=clawClips[family][KneeEscapeLanding];
        clawClips[family][KneeNativeFrontRecovery]=clawClips[family][KneeEscapeRecovery];
        clawScripts[family][KneeNativeFrontLanding]={
            3,familyPoseKey(family+1,KneeNativeFrontLanding),10,2,10,65535};
        clawScripts[family][KneeNativeFrontRecovery]={
            3,familyPoseKey(family+1,KneeNativeFrontRecovery),17,2,10,65535};
    }
    if(familyLowLoaded[2]){
        saiBackRecoveryLoaded=loadInto(dir+L"1264-394.sga",clawClips[2][KneeNativeBackRecovery],
            KneeNativeBackRecovery,1264,394,50);
        if(saiBackRecoveryLoaded)
            clawScripts[2][KneeNativeBackRecovery]={
                3,familyPoseKey(3,KneeNativeBackRecovery),10,2,10,65535};
    }
    if(familyLowLoaded[1]){
        // World enhanced 660/785 -> 712/394, on genuine grounded rear falls.
        enhancedClawBackLoaded=loadInto(dir+L"1335-394.sga",clawClips[1][KneeNativeBackRecovery],
            KneeNativeBackRecovery,1335,394,50);
        enhancedClawBackLandingLoaded=loadInto(dir+L"1335-785.sga",clawClips[1][ClawKneeBackLanding],
            ClawKneeBackLanding,1335,785,10);
        if(enhancedClawBackLandingLoaded)
            clawScripts[1][ClawKneeBackLanding]={
                3,familyPoseKey(2,ClawKneeBackLanding),10,2,10,65535};
        if(enhancedClawBackLoaded)
            clawScripts[1][KneeNativeBackRecovery]={
                3,familyPoseKey(2,KneeNativeBackRecovery),10,2,10,65535};
    }
    if(host.ownedClaw&&host.clawMode){
        for(unsigned family=0;family<clawLowBladeLoaded.size();++family){
            if(!familyLowLoaded[family])continue;
            const auto bank=lowBanks[family];
            clawLowBladeLoaded[family]=loadInto(dir+std::to_wstring(bank)+L"-193.sga",
                clawClips[family][StockKneeKatana],StockKneeKatana,bank,193,100);
            if(clawLowBladeLoaded[family])
                clawScripts[family][StockKneeKatana]={3,static_cast<uint16_t>(bases[family]+StockKneeKatana),1,2,10,65535};
        }
    }
    struct ClawApproach {Pose role; unsigned source,frames,start;};
    constexpr ClawApproach clawMoves[]{
        {ClawLeftMoveStart,120,25,3},{ClawLeftMoveLoop,121,80,1},{ClawLeftMoveStop,122,25,1}
    };
    for(unsigned i=0;i<clawStandBladeLoaded.size();++i){
        if(!clawLoaded[i])continue;
        const auto bank=lowBanks[i];
        const auto prefix=dir+std::to_wstring(bank)+L"-";
        bool settle=true;
        for(const auto& row:std::array<ClawApproach,2>{{
            {ClawLeftSettle,184,44,5},{ClawRightSettle,185,30,5}
        }}){
            const auto file=prefix+std::to_wstring(row.source)+L".sga";
            settle=loadInto(file,clawClips[i][row.role],row.role,bank,row.source,row.frames)&&settle;
            clawScripts[i][row.role]={3,familyPoseKey(i+1,row.role),static_cast<uint16_t>(row.start),2,5,65535};
        }
        clawSettleLoaded[i]=settle;
        bool approach=true;
        for(const auto& row:clawMoves){
            const auto file=prefix+std::to_wstring(row.source)+L".sga";
            approach=loadInto(file,clawClips[i][row.role],row.role,bank,row.source,row.frames)&&approach;
            clawScripts[i][row.role]={3,familyPoseKey(i+1,row.role),static_cast<uint16_t>(row.start),2,10,65535};
        }
        clawLeftMovementLoaded[i]=approach;
        if(!host.ownedClaw||!host.clawMode)continue;
        bool standing=true;
        for(const auto& row:ClawCombo){
            const auto file=prefix+std::to_wstring(row.source)+L".sga";
            standing=loadInto(file,clawClips[i][row.role],row.role,bank,row.source,row.frames)&&standing;
            clawScripts[i][row.role]={3,familyPoseKey(i+1,row.role),1,2,10,65535};
        }
        clawStandBladeLoaded[i]=standing;
        if(standing){
            clawSingleLoaded[i]=loadInto(prefix+L"400.sga",clawClips[i][ClawSingle],
                ClawSingle,bank,400,i?60:50);
            clawScripts[i][ClawSingle]={3,familyPoseKey(i+1,ClawSingle),3,2,10,65535};
            if(host.ownedLeftClaw&&host.leftClawMode&&clawRightEvadeLoaded[i]){
                clawEvadeFollowLoaded[i]=loadInto(prefix+L"412.sga",clawClips[i][ClawEvadeFollow],
                    ClawEvadeFollow,bank,412,65);
                clawScripts[i][ClawEvadeFollow]={3,familyPoseKey(i+1,ClawEvadeFollow),1,2,10,65535};
            }
        }
    }
    if(familyLowLoaded[2]&&host.ownedSai&&host.saiMode){
        saiLowBladeLoaded=loadInto(dir+L"1264-193.sga",clawClips[2][StockKneeKatana],
            StockKneeKatana,1264,193,100);
        if(saiLowBladeLoaded){
            clawScripts[2][StockKneeKatana]={3,PrivatePose::SaiWoundBase+StockKneeKatana,3,2,10,65535};
            host.log("Dual-Sai low 193 uses its owned primary blade.");
        }
    }
    if(familyLowLoaded[2]&&host.saiLowGrapples&&host.startStrike){
        saiLowGrabLoaded=loadInto(dir+L"1264-690.sga",clawClips[2][KneeLunge],KneeLunge,1264,690,86)&&
            loadInto(dir+L"1264-681.sga",clawClips[2][KneeBlastLunge],KneeBlastLunge,1264,681,86);
        if(saiLowGrabLoaded){
            clawScripts[2][KneeLunge]={3,PrivatePose::SaiWoundBase+KneeLunge,3,2,10,65535};
            clawScripts[2][KneeBlastLunge]={3,PrivatePose::SaiWoundBase+KneeBlastLunge,3,2,10,65535};
            host.log("Dual-Sai 690 and 681 low-grapple entries enabled.");
        }
    }
    if(familyLowLoaded[0]&&host.clawLowBlast&&host.startStrike){
        clawLowBlastLoaded=loadInto(dir+L"1092-681.sga",clawClips[0][KneeBlastLunge],
            KneeBlastLunge,1092,681,86);
        if(clawLowBlastLoaded){
            clawScripts[0][KneeBlastLunge]={3,PrivatePose::ClawWoundBase+KneeBlastLunge,3,2,10,65535};
            host.log("Standard claw low 681 uses the original hand-sphere contact.");
        }
    }
    if(familyLowLoaded[0]&&host.clawLowHold&&host.startStrike){
        clawLowHoldLoaded=loadInto(dir+L"1092-690.sga",clawClips[0][KneeLunge],KneeLunge,1092,690,86);
        if(clawLowHoldLoaded){
            clawScripts[0][KneeLunge]={3,PrivatePose::ClawWoundBase+KneeLunge,3,2,10,65535};
            host.log("Standard claw close knee 690 uses its original hand-sphere contact.");
        }
    }
    if(familyLowLoaded[1]&&host.kneeDecisionHook&&host.enhancedClawLow&&host.startStrike){
        enhancedClawLowLoaded=loadInto(dir+L"1335-681.sga",clawClips[1][KneeBlastLunge],
            KneeBlastLunge,1335,681,86)&&
            loadInto(dir+L"1335-690.sga",clawClips[1][KneeLunge],KneeLunge,1335,690,86);
        if(enhancedClawLowLoaded){
            clawScripts[1][KneeBlastLunge]={3,PrivatePose::EnhancedClawWoundBase+KneeBlastLunge,1,2,10,65535};
            clawScripts[1][KneeLunge]={3,PrivatePose::EnhancedClawWoundBase+KneeLunge,3,2,10,65535};
            host.log("Enhanced claw low entries use the original small hand sphere.");
        }
    }
    if(familyLowLoaded[1]&&host.clawThrowReady&&host.launchClawThrow){
        clawThrowLoaded=loadInto(dir+L"1335-190.sga",clawClips[1][ClawKneeThrow],ClawKneeThrow,1335,190,58);
        if(clawThrowLoaded)
            clawScripts[1][ClawKneeThrow]={3,PrivatePose::EnhancedClawKneeThrow,3,2,10,65535};
    }
    if(clawLoaded[0]&&host.clawContactReady&&host.ownsBodyStrike){
        constexpr LowPose kicks[]{
            {ClawKickOne,420,61,3},{ClawKickTwo,421,61,1},{ClawKickThree,422,60,1}
        };
        bool valid=true;
        for(const auto& row:kicks){
            const auto path=dir+L"1092-"+std::to_wstring(row.motion)+L".sga";
            valid=loadInto(path,clawClips[0][row.role],row.role,1092,row.motion,row.frames)&&valid;
            clawScripts[0][row.role]={
                3,static_cast<uint16_t>(PrivatePose::ClawWoundBase+row.role),
                static_cast<uint16_t>(row.start),2,10,65535
            };
        }
        clawKicksLoaded=valid;
        if(valid)host.log("Standard claw wounded kick sequence 420/421/422 enabled.");
    }
    if(armEnabled)host.log("Experimental wounded behavior enabled: arm recovery, stance and lost-katana restriction.");
    if(leftArmEnabled)host.log("Brown Ninja wounded behavior enabled: armed left-arm reactions, recovery and stance.");
    if(armedComboEnabled)host.log("Brown Ninja wounded offense enabled: four Sigma 2 katana phases.");
    if(kneeEnabled)host.log("Experimental wounded behavior enabled: Brown Ninja left-knee recovery and grounded advance.");
    if(handStrikeEnabled)host.log("Brown Ninja wounded offense enabled: remaining-hand strike.");
    if(lungeEnabled)host.log("Brown Ninja wounded offense enabled: left-knee lunge.");
    if(kneeShurikenEnabled)host.log("Brown Ninja wounded offense enabled: stock knee shuriken.");
    return armEnabled||leftArmEnabled||kneeEnabled;
}
}
