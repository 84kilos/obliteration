// Included by finisher.cpp beside the native combat and pose adapters.
// Source order and motion time are private to each receiver.
enum class FiendFamily : uint8_t { None, Mech, Cat, Galla, Arioch, Samurai };
static constexpr uint8_t SamuraiBothArms=2|4;
enum FiendMotion : unsigned {
    MechReaction, MechApproach, MechStop, MechStrike,
    CatReaction, CatApproach, CatStop, RetiredCatRake, CatSwipe, CatFollow,
    GallaRightReaction, GallaLeftReaction, GallaApproach, GallaPursuit, GallaStop, GallaArm, GallaHeadStrike,
    AriochReaction, AriochKneel, AriochLowA, AriochLowB, AriochArmA, AriochArmB,
    SamuraiRecovery, SamuraiStance, SamuraiLunge,
    CatSeverReaction, AriochLowIdle, SamuraiSeverReaction, AriochLowHit,
    GallaLong, AriochGrab, CatWindup, CatLeftApproach, CatLeftStop,
    SamuraiLeftSeverReaction, SamuraiLeftStance, SamuraiLeftRecovery,
    SamuraiAdvance, SamuraiBrake, SamuraiSwordStrike,
    SamuraiEvade, SamuraiEvadeExit, AriochArmAdvance, AriochArmPursue, AriochArmBrake,
    GallaLeftStep, GallaLeftPursue, GallaLeftBrake, GallaRightStep, GallaRightPursue, GallaRightBrake,
    GallaRunStart, GallaRunLoop, GallaRunStop,
    CatRightArmLoop, CatLeftArmLoop,
    CatLeftStep, CatLeftLoop, CatLeftBrake, CatRightStep, CatRightLoop, CatRightBrake,
    MechPursuit, SamuraiRightSettle, SamuraiCloseGrab,
    MechShoulderA, MechShoulderB, AriochSawCharge, AriochSawExit,
    AriochSawSlash, AriochSawSlashReturn, AriochSawSweep, AriochSawSweepReturn,
    FiendMotionCount
};
struct FiendContact {
    uint8_t bone=0, first=0, end=0;
    std::array<float,3> a{}, b{};
    float radius=0;
    bool sphere=false;
};
struct FiendMove {
    uint16_t bank,pose,frames,start,action,motion;
    uint8_t mode=0;
    FiendContact contact{};
};
static constexpr FiendMove fiendMoves[]={
    {1180,201,35,1,136,209},
    {1180,100,35,10,33,100},
    {1180,102,40,5,35,102},
    {1180,400,81,10,105,410,0,{5,31,34,{.4f,0,0},{-.2f,0,0},.75f}},
    {1114,218,43,1,55,209},
    {1114,80,69,1,5,80},
    {1114,82,35,1,7,91},
    {}, // Reserve the removed Cat lunge's key so other private motions keep theirs.
    {1114,400,98,10,42,400,0,{10,46,49,{0,0,0},{-.9f,0,0},.35f}},
    {1114,422,111,5,44,401,0,{10,29,35,{0,0,0},{-.9f,0,0},.35f}},
    {1109,260,77,1,74,209,1},
    {1109,250,85,1,74,209,1},
    {1109,100,40,5,30,100,1},
    {1109,101,58,1,31,101,1},
    {1109,102,22,1,32,102,1},
    // PC 1110 selector 2 follows the surviving arm. Selector 5 in
    // 415 is a source head sphere, carried by host joint 3.
    // Native 69 and 70 have forward melee ownership and separate unpaired
    // receiver policies. Native 66 sends the real victim-facing transform
    // backwards, breaking the original head attack's approach.
    {1109,400,73,5,69,421,1,{8,35,41,{-.3f,0,0},{1.2f,0,0},.5f}},
    {1109,415,95,5,70,422,1,{3,45,55,{.1f,-.2f,.1f},{},.65f,true}},
    {1118,201,58,1,47,209},
    {1118,152,150,1,0,1},
    {1118,160,210,10,5,6},
    {1118,161,225,1,5,6},
    {1118,409,160,10,31,400,0,{2,75,80,{},{},.7f}},
    {1118,410,210,1,32,401,0,{2,65,76,{},{},.7f}},
    {1237,189,41,1,2,799},
    {1237,183,149,1,0,1},
    {1237,682,79,1,54,400,0,{2,18,35,{-.2f,.2f,.4f},{},.5f,true}},
    {1114,201,35,1,55,209},
    {1118,151,100,1,0,1},
    {820,510,23,1,94,209},
    {1118,155,80,1,47,209},
    {1109,421,160,5,69,421,1},
    {1118,680,90,10,31,400,0,{0,34,39,{-.108870f,.168700f,.176928f},{-.089636f,-.287278f,.241841f},.7f}},
    {1114,421,99,5,41,411},
    {1114,100,40,5,5,80},
    {1114,102,40,5,7,91},
    {820,500,62,1,94,209},
    {1237,184,30,1,0,1},
    {1237,188,29,1,2,799},
    {1237,20,25,1,13,80},
    {1237,25,20,1,15,91},
    {1237,400,65,5,54,400},
    {1237,74,40,1,36,51},
    {1237,75,43,1,26,102},
    {1118,100,70,5,14,100},
    {1118,101,120,1,15,101},
    {1118,102,60,5,16,102},
    {1109,105,30,5,33,106,1},
    {1109,106,60,1,34,107,1},
    {1109,107,30,1,35,108,1},
    {1109,115,30,5,36,112,1},
    {1109,116,60,1,37,113,1},
    {1109,117,30,1,38,114,1},
    {1109,80,10,5,22,80,1},
    {1109,81,36,1,23,90,1},
    {1109,82,34,1,24,91,1},
    {1114,81,26,1,6,90},
    {1114,101,70,1,6,90},
    // Native Cat actions 8–10 move left and 11–13 move right.
    {1114,105,30,1,8,103},
    {1114,106,60,1,9,104},
    {1114,107,30,1,10,105},
    {1114,115,30,1,11,106},
    {1114,116,60,1,12,107},
    {1114,117,30,1,13,108},
    {1180,101,75,1,34,101},
    {1237,185,30,1,0,1},
    // Original 64/680 contact uses a foot sphere while the sword arm is missing.
    {1237,680,60,1,54,400,0,{11,22,27,{},{},.3f,true}},
    {1180,401,75,1,106,411,0,{26,31,34,{2.7f,0,0},{},.4f}},
    {1180,402,131,1,107,412,0,{23,36,39,{},{-2.7f,0,0},.4f}},
    {1118,414,120,10,33,410,0,{11,99,103,{.6f,0,0},{-1,0,0},.2f}},
    {1118,415,131,1,32,401},
    {1118,400,168,10,31,400,0,{11,55,60,{.6f,0,0},{-1,0,0},.2f}},
    {1118,401,170,1,32,401,0,{11,64,69,{.6f,0,0},{-1,0,0},.2f}},
    {1118,406,158,10,38,465,0,{11,66,71,{.6f,0,0},{-1,0,0},.2f}},
    {1118,407,144,1,39,466,0,{11,65,70,{.6f,0,0},{-1,0,0},.2f}},
};
static_assert(std::size(fiendMoves)==FiendMotionCount);
static constexpr unsigned FiendLeaseWords=(FiendMotionCount+63)/64;
struct FiendAssets {
    Clip clip{0,0,0};
    std::array<uint16_t,7> script{};
    bool ready=false;
};
struct FiendActor {
    uint64_t generation=0;
    const Byte* model=nullptr;
    const Byte* params=nullptr;
    uintptr_t resource=0;
    FiendFamily family=FiendFamily::None;
    FiendMotion active=FiendMotionCount, queued=FiendMotionCount;
    uint8_t wound=0;
    uint16_t action=0;
    uint16_t motion=0;
    float frame=1;
    bool pendingReaction=false, started=false, openerHit=false, unreactiveSever=false;
    bool loggedArmlessAttack=false,equipmentPublished=false;
    unsigned reactionAge=0;
    std::size_t audioCursor=0;
    float lastEffectFrame=0;
    std::array<uint64_t,FiendLeaseWords> loggedMotions{};
};
static std::array<FiendAssets,FiendMotionCount> fiendAssets;
static std::array<FiendActor,64> fiendActors;
static std::array<std::array<std::atomic<uint64_t>,FiendLeaseWords>,64> fiendLeases{};
struct SamuraiSwordLease {
    uint64_t parentGeneration=0,childGeneration=0;
    unsigned child=64;
    bool active=false;
};
static std::array<SamuraiSwordLease,64> samuraiSwords;
static constexpr uint16_t FiendKeyBase=30400;
static_assert(FiendKeyBase+FiendMotionCount<=PrivatePose::ClawEvadeFollowBase);
static bool fiendLoaded=false;

using EquipmentTransform=std::array<float,16>;
using ShoulderFrame=std::array<std::array<float,12>,6>;
static std::array<std::vector<ShoulderFrame>,3> mechShoulderTracks;
static float mechShoulderScale=0;

static void loadMechShoulderTracks(const std::wstring& path){
    std::ifstream file(std::filesystem::path(path),std::ios::binary);
    char signature[4]{};
    uint32_t count=0;
    float scale=0;
    const auto read=[&](auto& field){
        return static_cast<bool>(file.read(reinterpret_cast<char*>(&field),sizeof(field)));
    };
    if(!read(signature)||memcmp(signature,"SGE1",4)||!read(count)||count!=3||
       !read(scale)||!(scale>.38f&&scale<.43f))return;
    constexpr uint32_t frames[]{81,75,131};
    std::array<std::vector<ShoulderFrame>,3> tracks;
    for(unsigned i=0;i<tracks.size();++i){
        uint32_t motion=0,length=0;
        if(!read(motion)||motion!=400+i||!read(length)||length!=frames[i])return;
        tracks[i].resize(length);
        for(auto& frame:tracks[i]){
            if(!read(frame))return;
            for(const auto& matrix:frame)
                for(const auto value:matrix)
                    if(!std::isfinite(value)||std::abs(value)>2.0f)return;
        }
    }
    if(file.peek()!=std::char_traits<char>::eof())return;
    mechShoulderTracks=std::move(tracks);
    mechShoulderScale=scale;
}

static bool mechShoulderAssetsLoaded(){
    if(!mechShoulderScale)return false;
    for(unsigned i=Ng2Blood::MechBlade21;i<=Ng2Blood::MechBlade26;++i)
        if(!Ng2Blood::propLoaded(static_cast<Ng2Blood::Prop>(i)))return false;
    return true;
}

static bool shoulderMotion(FiendMotion motion){
    return motion==MechShoulderA||motion==MechShoulderB;
}
static bool ariochSawMotion(FiendMotion motion){
    return motion>=AriochSawCharge&&motion<=AriochSawSweepReturn;
}
static bool chainsawOptic(FiendMotion motion,float frame){
    // Fit the original chainsaw presentation pulses to the host hand.
    switch(motion){
    case AriochSawSlash: return frame>=42&&frame<56;
    case AriochSawSlashReturn: return frame>=58&&frame<63;
    case AriochSawSweep: return frame>=55&&frame<65;
    case AriochSawSweepReturn: return frame>=58&&frame<62;
    case AriochSawCharge: return (frame>=53&&frame<68)||(frame>=92&&frame<102);
    default: return false;
    }
}
static bool startWoundedStrike(unsigned);

static FiendFamily fiendFamily(uint16_t kind) {
    switch(kind) {
    case 92: case 129: case 130: case 131: return FiendFamily::Mech;
    case 85: case 109: return FiendFamily::Cat;
    case 33: return FiendFamily::Galla;
    case 77: return FiendFamily::Arioch;
    case 40: case 108: return FiendFamily::Samurai;
    default: return FiendFamily::None;
    }
}
static bool fiendMask(FiendFamily f,uint8_t wound) {
    if(f==FiendFamily::None)return false;
    if(f==FiendFamily::Mech)return wound==2;
    if(f==FiendFamily::Arioch)return wound==2||wound==4||wound==16;
    if(f==FiendFamily::Samurai)return wound==2||wound==4||wound==SamuraiBothArms;
    return wound==2||wound==4;
}
static bool fiendBank(FiendFamily f,uint16_t kind,Byte* p) {
    struct Identity {uint32_t bytes, directory, actionsEnd, actionsHash;};
    static constexpr Identity banks[]={
        {},{78144,13248,5536,0xc984ef8b},{61792,9184,4288,0x5d68245f},
        {34176,4640,4832,0x685c2b17},{20960,6080,1088,0xb9fbb51a},
        {63584,3584,4928,0x4c364d2f}
    };
    // Both enhanced Mechanized banks (6109 and 6110) share these action rows.
    static constexpr Identity enhancedMech{78368,13184,5568,0xc6d38537};
    const auto& spec=f==FiendFamily::Mech&&kind>=129?enhancedMech:banks[static_cast<unsigned>(f)];
    if(!spec.bytes||!readable(p,52)||memcmp(p,"chr_dat2",8)||
       at<uint32_t>(p,12)!=spec.bytes||at<uint32_t>(p,48)!=spec.directory||
       !readable(p+spec.directory,spec.actionsEnd))return false;

    // The game turns section locators into flagged, field-relative
    // offsets. The action definitions themselves remain unchanged.
    const auto loaderState=at<uint32_t>(p,8);
    if(loaderState>1)return false;
    constexpr uint32_t actionsStart=96;
    const uint32_t flag=loaderState?0x80000000u:0;
    const auto directory=p+spec.directory;
    if(at<uint32_t>(directory)!=(flag|actionsStart)||
       at<uint32_t>(directory,4)!=(flag|(spec.actionsEnd-(loaderState?4:0))))return false;
    uint32_t value=2166136261u;
    for(uint32_t i=actionsStart;i<spec.actionsEnd;++i)value=(value^directory[i])*16777619u;
    return value==spec.actionsHash;
}
static FiendActor* fiendActor(unsigned slot) {
    if(!fiendLoaded||!slot||slot>=64)return nullptr;
    auto a=actor(slot);
    if(a[0x282a]||a[0x288c]>=32||!at<uint16_t>(stats(a),0x76))return nullptr;
    const auto kind=at<uint16_t>(a,0x2810);
    const auto family=fiendFamily(kind);
    if(family==FiendFamily::None)return nullptr;
    const auto wound=Wounds::woundMask(slot);
    if(!fiendMask(family,wound))return nullptr;
    auto& entry=fiendActors[slot];
    const auto generation=ActorLifetime::generation(slot);
    const auto model=at<Byte*>(a,0x26e8),params=at<Byte*>(a,0x26e0);
    const auto resource=at<uintptr_t>(a,0x26d0);
    if(entry.generation!=generation||entry.wound!=wound||entry.model!=model||
        entry.params!=params||entry.resource!=resource){
        entry=FiendActor{};
        entry.generation=generation; entry.model=model; entry.params=params;
        entry.wound=wound; entry.resource=resource;
        const auto profile=Wounds::profileForModel(model,kind);
        if(profile&&profile->bones==a[0x284b]&&fiendFamily(profile->kind)==family&&fiendBank(family,kind,params)){
            entry.family=family;
            entry.pendingReaction=true;
        }
    }
    return entry.family==family?&entry:nullptr;
}
static bool fiendContactOwner(unsigned slot) {
    const auto entry=fiendActor(slot);
    if(!entry)return false;
    switch(entry->family){
    case FiendFamily::Mech: return fiendAssets[MechStrike].ready;
    case FiendFamily::Cat: return entry->wound==4&&fiendAssets[CatSwipe].ready&&fiendAssets[CatFollow].ready;
    case FiendFamily::Galla: return fiendAssets[GallaHeadStrike].ready&&fiendAssets[GallaArm].ready;
    case FiendFamily::Arioch:
        if(entry->wound==4)
            return (fiendAssets[AriochGrab].ready&&ariochHoldLoaded())||
                (entry->equipmentPublished&&Ng2Blood::equipmentRendererReady()&&fiendAssets[AriochSawCharge].ready);
        return entry->wound==2&&fiendAssets[AriochArmA].ready&&fiendAssets[AriochArmB].ready;
    case FiendFamily::Samurai:
        return entry->wound==2&&variants[SamuraiClosePair].loaded&&fiendAssets[SamuraiCloseGrab].ready;
    default: return false;
    }
}
static bool fiendMotionActive(unsigned slot,const FiendActor& entry) {
    if(entry.active>=FiendMotionCount)return false;
    const auto a=actor(slot),s=state(slot);
    return at<uint16_t>(a,0x2818)==entry.action&&at<uint16_t>(a,0x2824)==entry.motion&&
        !s[0x25f8]&&at<uint16_t>(s,0x25f6)==FiendKeyBase+entry.active;
}
static bool worldEquipmentJoint(Byte* a,unsigned joint,EquipmentTransform& out){
    const auto actorBasis=reinterpret_cast<const float*>(a);
    const auto bone=reinterpret_cast<const float*>(a+(3+joint)*64);
    const auto origin=reinterpret_cast<const float*>(a+0x8c0);
    out={};
    for(unsigned axis=0;axis<3;++axis){
        out[12+axis]=origin[axis];
        for(unsigned k=0;k<3;++k){
            out[12+axis]+=bone[12+k]*actorBasis[k*4+axis];
            for(unsigned row=0;row<3;++row)
                out[4*row+axis]+=bone[4*row+k]*actorBasis[k*4+axis];
        }
    }
    out[15]=1;
    for(unsigned i=0;i<3;++i){
        const auto v=out.data()+4*i;
        const float length=v[0]*v[0]+v[1]*v[1]+v[2]*v[2];
        if(!(length>.8f&&length<1.2f)||!(std::abs(out[12+i]-origin[i])<4))return false;
    }
    return std::all_of(out.begin(),out.end(),[](float v){return std::isfinite(v);});
}

static bool mechShoulderTransform(unsigned slot,unsigned blade,const FiendActor& entry,
                                  EquipmentTransform& out){
    if(blade>=6||!mechShoulderScale)return false;
    EquipmentTransform chest{};
    if(!worldEquipmentJoint(actor(slot),0,chest))return false;
    const auto motion=entry.active;
    const unsigned track=motion==MechShoulderA?1:motion==MechShoulderB?2:0;
    const auto& frames=mechShoulderTracks[track];
    float frame=(motion==MechStrike||shoulderMotion(motion))&&fiendMotionActive(slot,entry)?
        at<float>(state(slot),0x2680):1;
    if(!std::isfinite(frame)||frames.empty())return false;
    const auto offset=std::clamp(frame,1.0f,static_cast<float>(frames.size()))-1.0f;
    const auto i=static_cast<unsigned>(offset);
    const auto& a=frames[i][blade];
    const auto& b=frames[std::min<size_t>(i+1,frames.size()-1)][blade];
    const auto alpha=offset-i;
    out={};
    for(unsigned row=0;row<4;++row){
        for(unsigned axis=0;axis<3;++axis)
            for(unsigned k=0;k<3;++k)
                out[row*4+axis]+=(a[3*row+k]+alpha*(b[3*row+k]-a[3*row+k]))*chest[k*4+axis];
        if(row<3){
            auto v=out.data()+4*row;
            const auto norm=std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
            if(!(norm>.8f&&norm<1.2f))return false;
            for(unsigned axis=0;axis<3;++axis)v[axis]/=norm;
        }
    }
    for(unsigned axis=0;axis<3;++axis)out[12+axis]+=chest[12+axis];
    out[15]=1;
    return true;
}

static void appendFiendEquipment(Ng2Blood::PropScene& views,bool gameplayView){
    for(auto& entry:fiendActors)entry.equipmentPublished=false;
    if(!gameplayView)return;
    const bool shoulders=mechShoulderAssetsLoaded();
    const bool chainsaw=Ng2Blood::propLoaded(Ng2Blood::AriochChainsaw);
    if(!shoulders&&!chainsaw)return;
    for(unsigned slot=1;slot<64;++slot){
        if(pairedSlot(slot))continue;
        auto entry=fiendActor(slot);
        if(!entry)continue;
        if(chainsaw&&entry->family==FiendFamily::Arioch&&entry->wound==4&&views.count<views.objects.size()){
            EquipmentTransform transform{};
            if(worldEquipmentJoint(actor(slot),11,transform)){
                views.objects[views.count++]={Ng2Blood::AriochChainsaw,transform};
                if(views.count<views.objects.size()&&Ng2Blood::propLoaded(Ng2Blood::ChainsawOptic)&&
                   ariochSawMotion(entry->active)&&fiendMotionActive(slot,*entry)&&
                   chainsawOptic(entry->active,at<float>(state(slot),0x2680)))
                    views.objects[views.count++]={Ng2Blood::ChainsawOptic,transform};
                entry->equipmentPublished=true;
            }
        }
        if(shoulders&&entry->family==FiendFamily::Mech&&views.count+6<=views.objects.size()){
            std::array<EquipmentTransform,6> transforms{};
            bool valid=true;
            for(unsigned i=0;i<transforms.size();++i)
                valid=mechShoulderTransform(slot,i,*entry,transforms[i])&&valid;
            if(valid){
                for(unsigned i=0;i<transforms.size();++i)
                    views.objects[views.count++]={static_cast<Ng2Blood::Prop>(Ng2Blood::MechBlade21+i),transforms[i]};
                entry->equipmentPublished=true;
            }
        }
    }
}

static void advanceFiendPresentation(unsigned slot){
    if(!slot||slot>=64||fiendActors[slot].active>=FiendMotionCount)return;
    const bool hadSaw=ariochSawMotion(fiendActors[slot].active);
    auto entry=fiendActor(slot);
    if(!entry||!fiendMotionActive(slot,*entry)){
        if(hadSaw)OtAudio::stopChainsaw(slot);
        return;
    }
    const auto motion=entry->active;
    const bool saw=ariochSawMotion(motion);
    const bool shoulder=shoulderMotion(motion);
    unsigned timeline=0;
    if(saw)timeline=6614u+(motion-AriochSawCharge);
    else if(shoulder)timeline=6612u+(motion-MechShoulderA);
    else switch(motion){
    case MechStrike:timeline=6611;break;
    case CatSwipe:timeline=6622;break;
    case CatWindup:timeline=6623;break;
    case CatFollow:timeline=6624;break;
    case SamuraiLunge:timeline=6625;break;
    case SamuraiCloseGrab:timeline=6626;break;
    default:return;
    }
    if((saw||shoulder)&&(!entry->equipmentPublished||!Ng2Blood::equipmentRendererReady())){
        if(saw)OtAudio::stopChainsaw(slot);
        return;
    }
    const auto frame=at<float>(state(slot),0x2680);
    if(!std::isfinite(frame)||frame<1)return;
    OtAudio::advance(timeline,1,frame,0,entry->audioCursor);
    const float shockMarker=motion==SamuraiLunge?11.0f:motion==CatSwipe?50.0f:0.0f;
    if(shockMarker&&entry->lastEffectFrame<shockMarker&&frame>=shockMarker&&frame<=shockMarker+3.0f) {
        EquipmentTransform transform{};
        auto owner=actor(slot);
        if(worldEquipmentJoint(owner,2,transform))
            Ng2Blood::surfaceShock(owner,transform.data()+12,motion==SamuraiLunge?
                Ng2Blood::SurfaceShock::SamuraiTakeoff:Ng2Blood::SurfaceShock::CatLanding);
    }
    if(saw){
        OtAudio::sustainChainsaw(slot,entry->generation);
        if(chainsawOptic(motion,frame)&&(!chainsawOptic(motion,entry->lastEffectFrame)||
           static_cast<unsigned>(frame)/4!=static_cast<unsigned>(entry->lastEffectFrame)/4)){
            EquipmentTransform transform{};
            if(worldEquipmentJoint(actor(slot),11,transform))Ng2Blood::equipmentSparks(transform.data(),-.7f,true);
        }
    }
    if(shoulder){
        const bool left=motion==MechShoulderA;
        const float release=left?29.0f:31.0f;
        if(entry->lastEffectFrame<release&&frame>=release&&frame<=release+4){
            EquipmentTransform transform{};
            if(mechShoulderTransform(slot,left?5:2,*entry,transform))
                Ng2Blood::equipmentSparks(transform.data(),(left?2.7f:-2.7f)*mechShoulderScale,false);
        }
    }
    entry->lastEffectFrame=frame;
}

static const FiendContact* fiendContact(unsigned slot) {
    auto entry=fiendActor(slot);
    if(!entry||!fiendMotionActive(slot,*entry))return nullptr;
    const auto& contact=fiendMoves[entry->active].contact;
    const auto frame=at<float>(state(slot),0x2680);
    if(!contact.radius||!(frame>=contact.first&&frame<contact.end)||
       ((shoulderMotion(entry->active)||ariochSawMotion(entry->active))&&
        (!entry->equipmentPublished||!Ng2Blood::equipmentRendererReady())))
        return nullptr;
    return entry->family!=FiendFamily::Samurai||Wounds::groundedSamurai(slot)?&contact:nullptr;
}
template<size_t N>
static FiendContact sampleFiendCapsule(FiendContact capsule,float frame,const float (&ends)[N][6]){
    const float offset=std::clamp(frame-capsule.first,0.0f,static_cast<float>(N-1));
    const auto index=std::min(static_cast<size_t>(offset),N-2);
    const float blend=offset-static_cast<float>(index);
    for(unsigned axis=0;axis<3;++axis){
        capsule.a[axis]=ends[index][axis]+(ends[index+1][axis]-ends[index][axis])*blend;
        capsule.b[axis]=ends[index][axis+3]+(ends[index+1][axis+3]-ends[index][axis+3])*blend;
    }
    return capsule;
}
static FiendContact ariochHipShape(bool followup,float frame){
    // PC 1111 [0x2d0], selector 2: a .7-radius capsule on source
    // hip 12. Map the exact rotated endpoints into the fitted host
    // root (joint 2) around the matching host hip's rest translation.
    static constexpr float opener[][6]={
        {0.017560f,-0.184050f,-0.031877f,-0.401340f,0.088576f,-0.017810f},
        {0.016000f,-0.186530f,-0.028459f,-0.399000f,0.092296f,-0.022936f},
        {0.013882f,-0.189636f,-0.025106f,-0.395823f,0.096954f,-0.027966f},
        {0.011201f,-0.193301f,-0.021908f,-0.391802f,0.102452f,-0.032763f},
        {0.008178f,-0.197165f,-0.018809f,-0.387267f,0.108247f,-0.037411f},
        {0.005487f,-0.200354f,-0.015748f,-0.383230f,0.113030f,-0.042003f},
    };
    static constexpr float follow[][6]={
        {-0.031618f,-0.119902f,0.128571f,-0.327574f,-0.007647f,-0.258481f},
        {-0.028162f,-0.110569f,0.128315f,-0.332757f,-0.021647f,-0.258098f},
        {-0.024916f,-0.101925f,0.127468f,-0.337626f,-0.034613f,-0.256826f},
        {-0.021873f,-0.094061f,0.126132f,-0.342190f,-0.046408f,-0.254822f},
        {-0.019028f,-0.087054f,0.124419f,-0.346458f,-0.056918f,-0.252253f},
        {-0.016361f,-0.080989f,0.122427f,-0.350458f,-0.066017f,-0.249265f},
        {-0.013860f,-0.075754f,0.120261f,-0.354210f,-0.073869f,-0.246016f},
        {-0.011591f,-0.071637f,0.118082f,-0.357613f,-0.080044f,-0.242748f},
        {-0.009282f,-0.068278f,0.115712f,-0.361077f,-0.085082f,-0.239193f},
        {-0.005915f,-0.065162f,0.112107f,-0.366128f,-0.089758f,-0.233786f},
        {-0.002769f,-0.063583f,0.108631f,-0.370846f,-0.092126f,-0.228571f},
        {0.000167f,-0.062866f,0.105289f,-0.375251f,-0.093201f,-0.223559f},
    };
    return followup?sampleFiendCapsule(fiendMoves[AriochArmB].contact,frame,follow):
                    sampleFiendCapsule(fiendMoves[AriochArmA].contact,frame,opener);
}
static FiendContact ariochGrabShape(float frame) {
    // Sigma 2 PC 1111 [0x350], selector 4, source neck 3. The fitted
    // receiver uses host upper-body 0 as the native anchor. Transform the
    // original neck capsule into that parent basis at each source sample.
    static constexpr float endpoints[][6]={
        {-.108870f,.168700f,.176928f,-.089636f,-.287278f,.241841f},
        {-.108834f,.172055f,.180138f,-.089008f,-.282527f,.254043f},
        {-.108837f,.175136f,.182960f,-.088618f,-.278056f,.264866f},
        {-.108817f,.177905f,.185430f,-.088302f,-.273949f,.274353f},
        {-.108793f,.180316f,.187523f,-.088099f,-.270317f,.282405f},
        {-.108733f,.182308f,.189237f,-.087927f,-.267278f,.288933f},
    };
    return sampleFiendCapsule(fiendMoves[AriochGrab].contact,frame,endpoints);
}
static bool fiendStrikePending(unsigned slot) {
    auto entry=fiendActor(slot);
    if(!entry)return false;
    return (entry->queued<FiendMotionCount&&fiendMoves[entry->queued].contact.radius)||
        (fiendMotionActive(slot,*entry)&&at<float>(state(slot),0x2680)<fiendMoves[entry->active].contact.end);
}
static bool fiendStrikePrepared(unsigned slot) {
    const auto entry=fiendActor(slot);
    if(!entry||!fiendMotionActive(slot,*entry))return false;
    const auto& contact=fiendMoves[entry->active].contact;
    const auto frame=at<float>(state(slot),0x2680);
    // The native allocator and attachments update before overlap. Start the
    // owned object after motion admission, before a two-frame contact window.
    return contact.radius>0&&std::isfinite(frame)&&frame>=1&&frame<contact.end;
}
static bool fiendUsesCombatRoot(FiendMotion motion) {
    return (motion>=MechReaction&&motion<=MechStrike)||motion==MechPursuit||shoulderMotion(motion)||ariochSawMotion(motion)||
        (motion>=CatReaction&&motion<=CatFollow)||motion==CatSeverReaction||
        (motion>=CatWindup&&motion<=CatLeftStop)||
        (motion>=CatRightArmLoop&&motion<=CatRightBrake)||
        (motion>=GallaRightReaction&&motion<=GallaHeadStrike)||motion==GallaLong||
        (motion>=GallaLeftStep&&motion<=GallaRunStop)||
        (motion>=SamuraiAdvance&&motion<=SamuraiEvadeExit)||motion==SamuraiLunge||motion==SamuraiCloseGrab;
}
static bool fiendMotionReady(FiendMotion which,Byte* a) {
    if(which>=FiendMotionCount||!fiendAssets[which].ready||!actionRecord||
       (fiendUsesCombatRoot(which)&&!originalMovementRoot))return false;
    const auto& spec=fiendMoves[which];
    const auto row=actionRecord(a,spec.action);
    return row&&at<uint16_t>(row,2)==spec.motion&&!at<uint16_t>(row,4);
}
static uint16_t queueFiendMotion(FiendActor& entry,FiendMotion which) {
    entry.queued=which;
    const auto& spec=fiendMoves[which];
    entry.action=spec.action;
    entry.motion=spec.motion;
    return spec.action;
}
static FiendMotion fiendReaction(const FiendActor& entry) {
    switch(entry.family){
    case FiendFamily::Mech: return MechReaction;
    case FiendFamily::Cat: return CatSeverReaction;
    case FiendFamily::Galla: return entry.wound==2?GallaRightReaction:GallaLeftReaction;
    case FiendFamily::Arioch: return entry.wound==16?AriochKneel:AriochReaction;
    case FiendFamily::Samurai: return entry.wound==4?SamuraiLeftSeverReaction:SamuraiSeverReaction;
    default: return FiendMotionCount;
    }
}
static bool fiendAttackRequest(FiendFamily f,unsigned request) {
    switch(f){
    case FiendFamily::Mech:
        // The original wounded soldier uses its 400 opener. Sigma 1 can
        // still request the intact 440/445 grab entries after arm loss.
        // Redirect only new entries. Active receivers retain their exit.
        return (request>=105&&request<=112)||request==116||request==119;
    case FiendFamily::Cat:
        // Live dark Cat Fiends also request 346. Its pinned row is
        // byte-identical to the ordinary 42 slash (local pose 400).
        return request==36||(request>=38&&request<=44)||request==346;
    case FiendFamily::Galla: return request>=60&&request<=70;
    case FiendFamily::Arioch: return request>=31&&request<=40;
    case FiendFamily::Samurai: return request>=54&&request<=73;
    default: return false;
    }
}
static bool fiendLocomotion(FiendFamily f,unsigned request) {
    switch(f){
    case FiendFamily::Mech: return request>=33&&request<=35;
    // Cat actions 14-18 are native facing adjustments within their own chain.
    case FiendFamily::Cat: return request>=5&&request<=13;
    case FiendFamily::Galla: return (request>=22&&request<=24)||(request>=30&&request<=38);
    case FiendFamily::Arioch: return request==5||(request>=14&&request<=16);
    case FiendFamily::Samurai: return request==11||request==13||request==15||(request>=21&&request<=41);
    default: return false;
    }
}
static FiendMotion fiendTravel(const FiendActor& entry,unsigned request) {
    switch(entry.family){
    case FiendFamily::Mech: return request==33?MechApproach:request==34?MechPursuit:MechStop;
    case FiendFamily::Cat: {
        static constexpr FiendMotion strafe[]={
            CatLeftStep,CatLeftLoop,CatLeftBrake,CatRightStep,CatRightLoop,CatRightBrake
        };
        if(request>=8&&request<=13)return strafe[request-8];
        if(request==6)return entry.wound==4?CatLeftArmLoop:CatRightArmLoop;
        if(entry.wound==4)return request==7?CatLeftStop:CatLeftApproach;
        return request==7?CatStop:CatApproach;
    }
    case FiendFamily::Galla: {
        if(request>=22&&request<=24){
            static constexpr FiendMotion running[]={GallaRunStart,GallaRunLoop,GallaRunStop};
            return running[request-22];
        }
        static constexpr FiendMotion moves[]={
            GallaApproach,GallaPursuit,GallaStop,
            GallaLeftStep,GallaLeftPursue,GallaLeftBrake,
            GallaRightStep,GallaRightPursue,GallaRightBrake,
        };
        return request>=30&&request<30+std::size(moves)?moves[request-30]:FiendMotionCount;
    }
    case FiendFamily::Arioch:
        if((entry.wound==2||entry.wound==4)&&request>=14&&request<=16)
            return request==14?AriochArmAdvance:request==15?AriochArmPursue:AriochArmBrake;
        return FiendMotionCount;
    case FiendFamily::Samurai:
        // The right-arm-wounded actor keeps the stock on-foot movement
        // chain through start, run and stop, like the two-arm-wounded actor.
        if(entry.wound==2)return FiendMotionCount;
        if(request==13)return SamuraiAdvance;
        if(request==15)return SamuraiBrake;
        return FiendMotionCount;
    default: return FiendMotionCount;
    }
}
static FiendMotion fiendAttack(const FiendActor& entry,unsigned request,float distance,unsigned slot) {
    // Limits are conservative Sigma 1 placement bounds derived from observed
    // commits. Original contact still has to reach Ryu in the actual pose.
    switch(entry.family){
    case FiendFamily::Mech: return distance<=2.1f?MechStrike:FiendMotionCount;
    case FiendFamily::Cat:
        if(entry.wound==2)return FiendMotionCount;
        return distance<=1.8f?(request==43||request==44?CatWindup:CatSwipe):FiendMotionCount;
    case FiendFamily::Galla:
        if(distance<=1.65f||(entry.wound==4&&distance<=3.7f))return GallaHeadStrike;
        if(entry.wound==2&&distance<=3.6f)return GallaArm;
        return distance<=4.6f?GallaLong:FiendMotionCount;
    case FiendFamily::Arioch:
        if(entry.wound==4){
            if(entry.equipmentPublished&&Ng2Blood::equipmentRendererReady()){
                if(request==33&&distance>=.8f&&distance<=3.6f)return AriochSawCharge;
                if(request==38&&distance>=.8f&&distance<=4.1f)return AriochSawSweep;
                if(request==31&&distance>1.9f&&distance<=4.1f)return AriochSawSlash;
            }
            return distance<=1.9f&&ariochHoldLoaded()?AriochGrab:FiendMotionCount;
        }
        return entry.wound==2&&distance<=2.6f?AriochArmA:FiendMotionCount;
    case FiendFamily::Samurai:
        if(entry.wound==4&&request==54&&distance<=1.2f&&fiendAssets[SamuraiSwordStrike].ready&&
           Wounds::ownedSamuraiSword(slot)<64)return SamuraiSwordStrike;
        if(entry.wound==2&&request==54&&distance<=1.2f&&variants[SamuraiClosePair].loaded&&
           fiendAssets[SamuraiCloseGrab].ready)return SamuraiCloseGrab;
        return FiendMotionCount;
    default: return FiendMotionCount;
    }
}
static bool groundFittedSamuraiPose(FiendMotion motion) {
    return motion==SamuraiLunge||motion==SamuraiEvade||motion==SamuraiEvadeExit;
}
static void noteFiendSeverReaction(unsigned slot,const Wounds::HitContext& hit,uint16_t sourceReaction) {
    const bool mechMarker=sourceReaction==83||sourceReaction==86;
    if(!mechMarker&&(!hit.unreactiveGallaOpening||
       (sourceReaction!=135&&sourceReaction!=136&&sourceReaction!=141)))return;
    const auto entry=fiendActor(slot);
    if(!entry||!entry->pendingReaction)return;
    if(mechMarker){
        // Original 300 publishes right-arm loss with a two-frame category
        // marker. Preserve the native hit and its grounded wounded exit.
        if(entry->family==FiendFamily::Mech&&entry->wound==2&&
           (Wounds::mechHeavyBladeContact(Wounds::Dabilahro,Wounds::Dabilahro,hit)||
            Wounds::mechFlailSweepContact(Wounds::VigoorianFlail,Wounds::VigoorianFlail,hit)||
            Wounds::mechDualSwordSecondStrike(Wounds::DualSwords,Wounds::DualSwords,hit)||
            Wounds::mechFlailArmCombo(hit)||Wounds::mechDualContinuation(hit)||Wounds::mechSwordContact(hit)||
            Wounds::flailExtensionPacket(hit)||Wounds::lunarFourthPacket(hit)))
            entry->pendingReaction=false;
        return;
    }
    if(entry->family!=FiendFamily::Galla||entry->wound!=(sourceReaction==136?4:2))return;
    // The Lunar source uses the two-frame category marker 265. Let
    // the native Gahrula action finish and enter its actual wounded route.
    if(sourceReaction==141)entry->pendingReaction=false;
    else entry->unreactiveSever=true;
}
static std::optional<uint16_t> filterFiendAction(Byte* a,uint16_t requested) {
    const auto slot=ActorLifetime::slotOf(a);
    const auto entry=fiendActor(slot);
    if(!entry)return requested;
    const auto row=actionRecord(a,requested);
    if(!row)return requested;
    // A second arm cut invalidates the prior single-arm attack lease.
    // The pinned rider bank still asks for its intact sword attacks here.
    // Keep native reactions and locomotion until a distinct armless donor is known.
    if(entry->family==FiendFamily::Samurai&&entry->wound==SamuraiBothArms){
        if(fiendAttackRequest(entry->family,requested)&&Wounds::groundedSamurai(slot)){
            if(!entry->loggedArmlessAttack){
                entry->loggedArmlessAttack=true;
                char line[112];
                snprintf(line,sizeof(line),"Armless samurai: slot=%u stock sword action=%u redirected to idle.",
                         slot,requested);
                logMessage(line);
            }
            return 0;
        }
        return requested;
    }
    if(entry->queued<FiendMotionCount&&requested==entry->action)return requested;
    const bool hit=row[6]==103||row[6]==108;
    const bool ordinary=requested==0||fiendLocomotion(entry->family,requested)||
        fiendAttackRequest(entry->family,requested);
    if(hit){
        entry->active=entry->queued=FiendMotionCount;
        entry->openerHit=false;
        auto reaction=FiendMotionCount;
        if(entry->pendingReaction)reaction=fiendReaction(*entry);
        else if(entry->family==FiendFamily::Cat)reaction=CatReaction;
        else if(entry->family==FiendFamily::Arioch&&entry->wound==16)reaction=AriochLowHit;
        if(row[6]==103&&fiendMotionReady(reaction,a)&&
           (entry->family==FiendFamily::Samurai?Wounds::groundedSamurai(slot):woundedGroundStep(a,0,0))){
            queueFiendMotion(*entry,reaction);
            // Use the actual native reaction request. Its fallback and hit
            // class still determine recovery and death.
            entry->action=requested;entry->motion=at<uint16_t>(row,2);
        }
        entry->pendingReaction=false;
        return requested;
    }
    // The verified no-stagger Galla opening can remove the right arm
    // without a native hit action. Use the next ordinary request to play
    // the original arm-loss reaction, after any native interrupt or pair.
    if(ordinary&&!pair.active&&entry->pendingReaction&&entry->unreactiveSever){
        const auto reaction=fiendReaction(*entry);
        if(fiendMotionReady(reaction,a)&&woundedGroundStep(a,0,0))
            return queueFiendMotion(*entry,reaction);
    }
    const bool idlePose=entry->active==SamuraiStance||entry->active==SamuraiLeftStance||entry->active==AriochLowIdle;
    const float frame=at<float>(state(slot),0x2680);
    const bool holdingMotion=ordinary&&!idlePose&&fiendMotionActive(slot,*entry)&&
        frame<(entry->active==CatWindup?41:fiendMoves[entry->active].frames);
    // A Cat can brake or enter pursuit out of its wounded advance.
    // The left-arm windup has its own mid-advance transition.
    const bool rightAdvance=entry->active==CatApproach||entry->active==CatRightArmLoop;
    const bool leftAdvance=entry->active==CatLeftApproach||entry->active==CatLeftArmLoop;
    const bool catForwardExit=(rightAdvance||leftAdvance)&&frame>=2&&
        (requested==7||(requested==6&&entry->action!=6));
    const bool leftAdvanceWindup=leftAdvance&&frame>=16&&(requested==43||requested==44);
    const bool catStrafing=entry->active>=CatLeftStep&&entry->active<=CatRightBrake;
    // A native request can advance or brake in the current lateral lane.
    // The World right-arm trace also went from 115 to forward 80 at frame 11.
    const bool catSideExit=catStrafing&&
        ((requested>entry->action&&requested<=13&&(requested-8)/3==(entry->action-8)/3)||
         (entry->active==CatRightStep&&frame>=11&&requested==5));
    // In the original left-arm recording the close slash starts on
    // frame 34 of 75. If there is no qualified attack, finish the pose.
    const bool samuraiExitSlash=entry->active==SamuraiEvadeExit&&frame>=34&&requested==54;
    // The source Arioch can commit an attack immediately out of its
    // advance. Let the native action request and contact guards decide.
    const bool ariochTravelExit=(entry->active==AriochArmAdvance||entry->active==AriochArmPursue)&&
        (requested==16||fiendAttackRequest(entry->family,requested));
    // Both observed wound sides can attack out of a native lateral step.
    const bool gallaSideAttack=(entry->active==GallaLeftStep||entry->active==GallaRightStep)&&
        fiendAttackRequest(entry->family,requested);
    const bool gallaRunExit=(entry->active==GallaRunStart||entry->active==GallaRunLoop)&&
        (requested==24||fiendAttackRequest(entry->family,requested));
    // World kind 29 attacks one to three frames into 24/102. Keep the
    // native attack request and its existing contact qualification.
    const bool mechBrakeAttack=entry->active==MechStop&&frame>fiendMoves[MechStop].start&&
        fiendAttackRequest(entry->family,requested);
    const bool mechPursuitBrake=entry->active==MechPursuit&&requested==35;
    if(holdingMotion&&!catForwardExit&&!leftAdvanceWindup&&!catSideExit&&!samuraiExitSlash&&
       !ariochTravelExit&&!gallaSideAttack&&!gallaRunExit&&!mechBrakeAttack&&!mechPursuitBrake)
        return std::nullopt;
    const bool samurai=entry->family==FiendFamily::Samurai;
    if(samurai&&requested==2){
        const auto recovery=entry->wound==4?SamuraiLeftRecovery:SamuraiRecovery;
        if(fiendMotionReady(recovery,a)&&Wounds::groundedSamurai(slot))return queueFiendMotion(*entry,recovery);
    }
    if(!ordinary)return requested;
    if(samurai){
        if(!Wounds::groundedSamurai(slot))return requested;
        if(requested==36&&fiendMotionReady(SamuraiEvade,a))
            return queueFiendMotion(*entry,SamuraiEvade);
        // Both recorded single-arm routes exit 74 through 75 on an
        // ordinary continuation. Native offense can take its own route.
        if(requested==0&&entry->active==SamuraiEvade&&
           fiendMotionActive(slot,*entry)&&fiendMotionReady(SamuraiEvadeExit,a))
            return queueFiendMotion(*entry,SamuraiEvadeExit);
        const bool rightSettle=entry->active==SamuraiRecovery||entry->active==SamuraiEvadeExit;
        if(requested==0&&entry->wound==2&&rightSettle&&
           fiendMotionActive(slot,*entry)&&fiendMotionReady(SamuraiRightSettle,a))
            return queueFiendMotion(*entry,SamuraiRightSettle);
        const auto stance=entry->wound==4?SamuraiLeftStance:SamuraiStance;
        if(requested==0&&entry->active==stance&&fiendMotionActive(slot,*entry)&&
           (stance==SamuraiStance||frame<fiendMoves[stance].frames))return std::nullopt;
        if(requested==0&&fiendMotionReady(stance,a))return queueFiendMotion(*entry,stance);
    }
    if(entry->family==FiendFamily::Arioch&&entry->wound==16){
        if(requested==0&&entry->active==AriochLowIdle&&fiendMotionActive(slot,*entry)&&
           at<float>(state(slot),0x2680)<fiendMoves[AriochLowIdle].frames)return std::nullopt;
        auto where=AriochLowB;
        if(!entry->started)where=AriochKneel;
        else if(requested==0)where=AriochLowIdle;
        // Source 111/152 can open into 106/160. An idle exit or a hit
        // recovery uses 107/161, which can repeat during continued pursuit.
        else if(entry->active==AriochKneel||(entry->active==AriochLowB&&requested==14))
            where=AriochLowA;
        if(fiendMotionReady(where,a)){
            if(woundedGroundStep(a,0,0))return queueFiendMotion(*entry,where);
            if(fiendAttackRequest(entry->family,requested))return std::nullopt;
        }
        return requested;
    }
    if(fiendLocomotion(entry->family,requested)){
        const auto where=fiendTravel(*entry,requested);
        if(fiendMotionReady(where,a)&&(samurai||woundedGroundStep(a,0,0)))return queueFiendMotion(*entry,where);
        if(holdingMotion)return std::nullopt;
        return requested;
    }
    if(fiendAttackRequest(entry->family,requested)){
        // These requests formerly opened the removed right-arm lunge.
        // An unsupported intact-arm attack must not take its place.
        if(entry->family==FiendFamily::Cat&&entry->wound==2)return 0;
        float x=0,z=0;
        const auto distance=woundedTargetDirection(a,x,z);
        const float facing=x*at<float>(a,0x20)+z*at<float>(a,0x28);
        const auto which=fiendAttack(*entry,requested,distance,slot);
        if(distance>0&&facing>.35f&&(!holdingMotion||!samuraiExitSlash||which==SamuraiSwordStrike)&&
           fiendMotionReady(which,a)&&(samurai||woundedGroundStep(a,0,0))&&
           (!fiendMoves[which].contact.radius||startWoundedStrike(slot)))
            return queueFiendMotion(*entry,which);
        if(holdingMotion&&!ariochTravelExit)return std::nullopt;
        if(samurai&&Wounds::ownedSamuraiSword(slot)>=64)return 0;
        // The retained arm's native offense still owns misses and requests
        // outside the source close grapple's placement.
        if(fiendContactOwner(slot)&&!(entry->family==FiendFamily::Arioch&&entry->wound==4))return 0;
    }
    return requested;
}
static void recordFiendStrikeDamage(unsigned slot,uint16_t before,uint16_t after){
    auto entry=fiendActor(slot);
    if(!entry||!fiendContact(slot))return;
    if(entry->active==AriochArmA)entry->openerHit=true;
    if(after<before){
        EquipmentTransform transform{};
        if(ariochSawMotion(entry->active)&&worldEquipmentJoint(actor(slot),11,transform))
            Ng2Blood::equipmentSparks(transform.data(),-.7f,true,true);
        if(shoulderMotion(entry->active)){
            const bool left=entry->active==MechShoulderA;
            if(mechShoulderTransform(slot,left?5:2,*entry,transform))
                Ng2Blood::equipmentSparks(transform.data(),(left?2.7f:-2.7f)*mechShoulderScale,false,true);
        }
    }
    const auto& move=fiendMoves[entry->active];
    char line[160];
    snprintf(line,sizeof(line),"Wounded fiend damage: parent=%u source=%u/%u Ryu HP %u -> %u.",
        slot,move.bank,move.pose,before,after);
    logMessage(line);
}
static std::optional<uint16_t> nextFiendStrike(unsigned slot){
    auto entry=fiendActor(slot);
    if(!entry||entry->queued<FiendMotionCount||!fiendMotionActive(slot,*entry))
        return std::nullopt;
    auto a=actor(slot);
    const float frame=at<float>(state(slot),0x2680);
    auto next=FiendMotionCount;
    float reach=0;
    // Kind 177's 43/421 prepares 44/422 without contact. The observed
    // last windup samples span frames 34–39 before the native transition.
    if(entry->active==CatWindup&&frame>=35&&frame<=40){
        next=CatFollow;
        reach=2.0f;
    }
    // World 47 enters 48/410 after its sampled 409 hit. Let the host
    // child retire before opening the second original contact.
    else if(entry->active==AriochArmA&&entry->openerHit&&frame>=80&&frame<=88){
        next=AriochArmB;
        reach=2.6f;
    }
    else if(entry->active==MechStrike&&frame>=35&&frame<=43&&mechShoulderAssetsLoaded()&&
            entry->equipmentPublished&&Ng2Blood::equipmentRendererReady()){
        next=MechShoulderA;
        reach=2.4f;
    }else if(entry->active==MechShoulderA&&frame>=34&&frame<=42&&entry->equipmentPublished&&
             Ng2Blood::equipmentRendererReady()){
        next=MechShoulderB;
        reach=2.4f;
    }else if(ariochSawMotion(entry->active)&&entry->equipmentPublished&&Ng2Blood::equipmentRendererReady()){
        // Original 38/400, 44/406 and 54/414 hand off at 60, 71 and
        // 102 respectively. Allow the native owned child to retire first.
        if(entry->active==AriochSawSlash&&frame>=60&&frame<=68){
            next=AriochSawSlashReturn;
            reach=4.1f;
        }else if(entry->active==AriochSawSweep&&frame>=71&&frame<=79){
            next=AriochSawSweepReturn;
            reach=4.1f;
        }else if(entry->active==AriochSawCharge&&frame>=102&&frame<=111){
            next=AriochSawExit;
        }
    }
    if(!fiendMotionReady(next,a))return std::nullopt;
    if(next==AriochSawExit){
        if(!woundedGroundStep(a,0,0))return std::nullopt;
        return queueFiendMotion(*entry,next);
    }
    float x=0,z=0;
    const auto distance=woundedTargetDirection(a,x,z);
    const auto facing=x*at<float>(a,0x20)+z*at<float>(a,0x28);
    if(!(distance>0&&distance<=reach&&facing>.35f)||!woundedGroundStep(a,0,0)||
       !startWoundedStrike(slot))return std::nullopt;
    entry->openerHit=false;
    return queueFiendMotion(*entry,next);
}
static void stopSamuraiSword(unsigned slot) {
    if(slot>=64)return;
    auto& weapon=samuraiSwords[slot];
    if(weapon.child>=64)return;
    if(weapon.active&&ActorLifetime::generation(slot)==weapon.parentGeneration)
        Wounds::controlSamuraiSword(slot,weapon.child,weapon.childGeneration,0);
    weapon={};
}
static void advanceSamuraiSword(unsigned slot) {
    if(slot>=64)return;
    auto& weapon=samuraiSwords[slot];
    if(weapon.child>=64)return;
    const auto entry=fiendActor(slot);
    if(!entry||entry->active!=SamuraiSwordStrike||!fiendMotionActive(slot,*entry)||
       ActorLifetime::generation(slot)!=weapon.parentGeneration||
       ActorLifetime::generation(weapon.child)!=weapon.childGeneration||
       Wounds::ownedSamuraiSword(slot)!=weapon.child){
        stopSamuraiSword(slot);
        return;
    }
    // Original 1237/400, child member 0: combat mode on at 23 and off at 26.
    const auto frame=at<float>(state(slot),0x2680);
    const bool active=frame>=23&&frame<26&&combat(actor(slot))[0x2c0];
    if(active!=weapon.active&&Wounds::controlSamuraiSword(slot,weapon.child,weapon.childGeneration,active?1:0))
        weapon.active=active;
}
static void initializeFiendMotion(Byte* a,Byte* s) {
    const auto slot=ActorLifetime::slotOf(a);
    stopSamuraiSword(slot);
    auto entry=fiendActor(slot);
    if(!entry)return;
    const auto which=entry->queued;
    if(ariochSawMotion(entry->active)&&!ariochSawMotion(which)){
        const auto frame=at<float>(s,0x2680);
        OtAudio::stopChainsaw(slot,entry->active==AriochSawExit||frame>=fiendMoves[entry->active].frames-1);
    }
    entry->queued=FiendMotionCount;
    entry->active=FiendMotionCount;
    entry->openerHit=false;
    if(which>=FiendMotionCount||at<uint16_t>(a,0x2818)!=entry->action||
        at<uint16_t>(a,0x2824)!=entry->motion||s[0x2691]!=fiendMoves[which].mode)return;
    auto& asset=fiendAssets[which];
    if(which==SamuraiSwordStrike){
        const auto sword=Wounds::ownedSamuraiSword(slot);
        if(sword>=64)return;
        samuraiSwords[slot]={ActorLifetime::generation(slot),ActorLifetime::generation(sword),sword,false};
    }
    entry->active=which;
    entry->audioCursor=0;
    entry->lastEffectFrame=0;
    entry->started=true;
    if(which==fiendReaction(*entry))entry->pendingReaction=false;
    entry->frame=static_cast<float>(fiendMoves[which].start);
    const auto word=which/64;
    const auto lease=leaseBit(which);
    fiendLeases[slot][word].fetch_or(lease,std::memory_order_release);
    at<uint16_t*>(s,0x25d0)=at<uint16_t*>(s,0x25e8)=asset.script.data();
    if(!(entry->loggedMotions[word]&lease)){
        entry->loggedMotions[word]|=lease;
        char line[160];
        snprintf(line,sizeof(line),"Wounded fiend: kind=%u slot=%u source=%u/%u native=%u/%u.",
            at<uint16_t>(a,0x2810),slot,fiendMoves[which].bank,fiendMoves[which].pose,entry->action,entry->motion);
        logMessage(line);
    }
}
static void* lookupFiendMotion(uint8_t slot,int16_t key) {
    const unsigned i=static_cast<unsigned>(key)-FiendKeyBase;
    if(slot>=64||i>=FiendMotionCount||
       !(fiendLeases[slot][i/64].load(std::memory_order_acquire)&leaseBit(i)))return nullptr;
    return fiendAssets[i].clip.bytes.data()+32;
}
static FiendActor* activeFiendCombatTravel(unsigned slot) {
    if(!fiendUsesCombatRoot(fiendActors[slot].active))return nullptr;
    auto entry=fiendActor(slot);
    if(!entry||!fiendUsesCombatRoot(entry->active)||!fiendMotionActive(slot,*entry)||
       state(slot)[0x2691]!=fiendMoves[entry->active].mode||
       (entry->family==FiendFamily::Samurai&&!combat(actor(slot))[0x2c0]))return nullptr;
    return entry;
}
static bool adaptFiendCombatTravel(Byte* a,unsigned slot,FiendActor& entry,Byte* basis,
                                 float& side,float& forward) {
    const auto& clip=fiendAssets[entry.active].clip;
    const float frame=at<float>(state(slot),0x2680);
    if(!std::isfinite(frame)||frame<1)return false;
    const float now=std::min(frame,static_cast<float>(clip.frames));
    const auto before=clipRootAt(clip,entry.frame),after=clipRootAt(clip,now);
    side=now>entry.frame?after[0]-before[0]:0;
    forward=now>entry.frame?after[1]-before[1]:0;
    entry.frame=now;
    // Each bound covers the largest authored one-frame step for that clip.
    float limit=.15f;
    switch(entry.active){
    case MechStrike:
    case MechShoulderA:
    case MechShoulderB: limit=.24f; break;
    case AriochSawCharge:
    case AriochSawExit:
    case AriochSawSlash:
    case AriochSawSlashReturn:
    case AriochSawSweep:
    case AriochSawSweepReturn: limit=.24f; break;
    case SamuraiSwordStrike: limit=.16f; break;
    case CatFollow:
    case CatRightArmLoop: limit=.27f; break;
    case CatSeverReaction: limit=.19f; break;
    case CatApproach:
    case CatStop: limit=.25f; break;
    case GallaArm: limit=.37f; break;
    case GallaHeadStrike: limit=.17f; break;
    case GallaLeftReaction:
    case GallaLong: limit=.19f; break;
    case GallaRunStart:
    case GallaRunLoop: limit=.25f; break;
    default: break;
    }
    if(std::abs(side)+std::abs(forward)>limit||
       ((side||forward)&&!woundedGroundStepWithin(a,side,forward,limit,basis))){
        side=0;
        forward=0;
    }
    return true;
}
static void updateFiendRoot(Byte* a,unsigned slot) {
    if(slot>=fiendActors.size()||fiendActors[slot].active>=FiendMotionCount||
       fiendUsesCombatRoot(fiendActors[slot].active))return;
    auto entry=fiendActor(slot);
    if(!entry||!fiendMotionActive(slot,*entry)||fiendUsesCombatRoot(entry->active))return;
    const auto& clip=fiendAssets[entry->active].clip;
    const float now=at<float>(state(slot),0x2680);
    if(!std::isfinite(now)||now<1)return;
    const auto before=clipRootAt(clip,entry->frame),after=clipRootAt(clip,now);
    entry->frame=now;
    const float dx=after[0]-before[0],dz=after[1]-before[1];
    const bool step=(dx||dz)&&std::abs(dx)+std::abs(dz)<=.15f&&
        (entry->active!=SamuraiLeftRecovery||Wounds::groundedSamurai(slot))&&woundedGroundStep(a,dx,dz);
    at<float>(a,0xf0)=step?dx:0;
    at<float>(a,0xf8)=step?dz:0;
    // loadClip has already removed authored horizontal travel from every
    // position channel. Cancel the native pose compensation for this delta.
    at<float>(a,0x940)=step?-dx:0;
    at<float>(a,0x948)=step?-dz:0;
}
static void cancelFiendMotion(unsigned slot) {
    stopSamuraiSword(slot);
    if(slot<64){
        if(ariochSawMotion(fiendActors[slot].active))OtAudio::stopChainsaw(slot);
        fiendActors[slot]=FiendActor{};
    }
}
static void tickFiendMotion(unsigned slot) {
    auto entry=fiendActor(slot);
    if(entry&&entry->pendingReaction&&++entry->reactionAge>60)entry->pendingReaction=false;
}
static void loadFiendMotions(const std::wstring& dir) {
    loadMechShoulderTracks(dir+L"\\ObliterationCombatData\\wounded-mech-shoulders.sge");
    for(unsigned i=0;i<FiendMotionCount;++i){
        if(i==RetiredCatRake)continue;
        const auto& spec=fiendMoves[i];
        auto& asset=fiendAssets[i];
        const uint16_t key=FiendKeyBase+i;
        asset.clip={key,spec.frames,spec.frames,static_cast<unsigned>(spec.mode?69:44),spec.mode};
        asset.script={3,key,spec.start,2,10,65535,0};
        const auto file=dir+L"\\ObliterationCombatData\\wounded-"+std::to_wstring(spec.bank)+L"-"+
            std::to_wstring(spec.pose)+L".sga";
        asset.ready=loadClip(file,asset.clip,spec.pose,spec.bank);
        fiendLoaded|=asset.ready;
    }
}
