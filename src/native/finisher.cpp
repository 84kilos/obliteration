// Original experimental implementation derived from local runtime observations.
// Dragon Sword with default Ryu and exact-model wound tracking.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <array>
#include <bitset>
#include <algorithm>
#include <string>
#include <filesystem>
#include <fstream>
#include "MinHook.h"
#include "finisher.h"
#include "wounds.h"
#include "wounded_behavior.h"
#include "wounded_contract.h"
#include "private_pose_keys.h"
#include "render_profile.h"
#include "memory_read.h"
#include "ot_camera.h"
#include "ot_camera_track.h"
#include "ot_audio.h"
#include "actor_lifetime.h"
#include "ng2_blood.h"

namespace Finisher {
using Byte=unsigned char;
static Byte* base;
static Logger logMessage;
static bool ready=false;
using WoundSpray=void(*)(Byte*);
static std::array<WoundSpray,2> redWoundSpray{},originalWoundSpray{};
template<unsigned Index> static void woundSpray(Byte* descriptor) {
    const auto emit=Wounds::severEffectDepth?redWoundSpray[Index]:originalWoundSpray[Index];
    emit(descriptor);
}
template<class T> static T& at(Byte* p,size_t offset=0) {return *reinterpret_cast<T*>(p+offset);}
using WoundParticleCopy=Byte*(*)(Byte*,const Byte*);
static WoundParticleCopy originalWoundParticleCopy=nullptr;
static void tintNativeWoundParticle(Byte* settings,const void* caller){
    if(!Wounds::severEffectGreen)return;
    // Only the two red sever emitters use this qualified copy path. The
    // native constructor's output is private to this particle submission.
    uint32_t expected=0;
    if(caller==base+0x54430b)expected=0x820000ff;
    else if(caller==base+0x544837)expected=0x800000ff;
    if(expected&&at<uint32_t>(settings,0x128)==expected)
        at<uint32_t>(settings,0x128)=(expected&0xff000000)|0x00127833;
}
static Byte* copyWoundParticle(Byte* destination,const Byte* source){
    const auto caller=__builtin_return_address(0);
    auto result=originalWoundParticleCopy(destination,source);
    if(result==destination)tintNativeWoundParticle(result,caller);
    return result;
}
static Byte* actor(unsigned slot) {return base+0xcc0ab0+slot*0x2890;}
static Byte* state(unsigned slot) {return base+0x3757570+slot*0x29a0;}
static Byte* stats(Byte* a) {return base+0xd63000+a[0x288c]*0x240;}
static Byte* combat(Byte* a) {return base+0xc1a210+a[0x288c]*4000;}
static bool humanoid(Byte* a) {return a[0x282a]==0 && a[0x288c]<32 && a[0x284b]==15;}
static bool finisherReceiver(Byte* a) {
    if(at<uint16_t>(a,0x2810)!=33)return humanoid(a);
    return a[0x282a]==0&&a[0x288c]<32&&a[0x284b]==22;
}
struct Clip {
    std::vector<Byte> bytes;
    std::vector<std::array<float,2>> root;
    std::array<uint16_t,8> script;
    std::array<uint16_t,11> weaponScript;
    unsigned frames;
    unsigned channels,mode;
    Clip(uint16_t key,unsigned count,unsigned pairDuration,unsigned fields=44,unsigned solver=0)
        : script{3,key,1,0,static_cast<uint16_t>(pairDuration+1),1,65535,0},
          // The native armed entry runs opcode 13 on inventory slot 0 in
          // mode 0. Restore the equipped weapon after projectile or sheath
          // actions without starting the stock swing's weapon hit windows.
          weaponScript{3,key,1,13,0,0,0,static_cast<uint16_t>(pairDuration+1),1,65535,0},
          frames(count),channels(fields),mode(solver) {}
};
struct Variant {
    uint8_t wound;
    unsigned source[2];
    Clip clips[2];
    unsigned impact;
    bool loaded=false;
    std::array<unsigned,2> banks{857,857};
    unsigned earlyHeadFrame=0;
    std::array<unsigned,4> limbFrames{};
    unsigned cameraAction=0;
    unsigned endFrame=0;
    bool headOnImpact=true;
    bool torsoOnImpact=false;
    bool fatalOnPairStart=false;
    unsigned audioAction=0;
    unsigned earlyTorsoFrame=0;
    unsigned audioTimeline() const {return audioAction?audioAction:cameraAction;}
    unsigned fatalFrame() const {
        // World TU3 records an early defeat for generic pairs. Sigma 1 can
        // recycle a zero-HP actor before the receiver publishes its tail.
        // Keep the authored effects and use the host-safe impact marker for
        // native defeat. The head-only pair waits for both terminal samples.
        return fatalOnPairStart&&wound==1?std::max(clips[0].frames,clips[1].frames):impact;
    }
    unsigned duration() const {return endFrame?endFrame:std::max({clips[0].frames,clips[1].frames,impact});}
};
// Wait beyond the longer pose: event evaluation comes before pose evaluation.
static Variant variants[]={
    {16,{9654,9655},{{PrivatePose::KneePlayer,108,108},{PrivatePose::KneeVictim,108,108}},64,false,{857,857},0,{},1218,0,true,false,true},
    {4,{9561,9562},{{PrivatePose::LeftArmPlayer,128,128},{PrivatePose::LeftArmVictim,127,128}},
        64,false,{857,857},0,{0,0,1,1},1210,0,true,false,true},
    {2,{9651,9652},{{PrivatePose::RightArmPlayer,123,160},{PrivatePose::RightArmVictim,160,160}},60,false,{857,857},0,{},1212,0,true,false,true},
    {16,{9567,9568},{{PrivatePose::HeavyKneePlayer,111,111},{PrivatePose::HeavyKneeVictim,86,111}},
        55,false,{857,857},0,{},1216,0,true,false,true},
    {2,{570,550},{{PrivatePose::MechArmPlayer,120,151},{PrivatePose::MechArmVictim,120,151}},62,false,{1180,1180},0,{},1286,151},
    {2,{9332,550},{{PrivatePose::CatArmPlayer,169,188},{PrivatePose::CatArmVictim,188,188}},
        187,false,{857,1114},104,{0,41,1},1178},
    {16,{561,562},{{PrivatePose::AriochKneePlayer,108,128},{PrivatePose::AriochKneeVictim,108,128}},
        64,false,{1118,1118},0,{},1290,128},
    {2,{9332,550},{{PrivatePose::AriochArmPlayer,169,195},{PrivatePose::AriochArmVictim,175,195}},
        194,false,{857,1118},103,{41,41,1},1178,195,true,false,false,2178},
    {1,{578,558},{{PrivatePose::MechHeadPlayer,113,155},{PrivatePose::MechHeadVictim,124,155}},
        154,false,{1180,1180},0,{},1288,155},
    {2,{601,602},{{PrivatePose::GallaArmPlayer,120,120},{PrivatePose::GallaArmVictim,109,120,69,1}},
        62,false,{1109,1109},0,{0,0,1,0},1278},
    {1,{9334,590},{{PrivatePose::AriochHeadPlayer,114,159},{PrivatePose::AriochHeadVictim,139,159}},
        158,false,{857,1118},0,{},1180,159,false,false,false,2180},
    {16,{576,575},{{PrivatePose::KneeGrabPlayer,80,80},{PrivatePose::KneeGrabAttacker,80,80}},
        0,false,{1096,1096},0,{},4102},
    {16,{578,577},{{PrivatePose::KneeGrabLoopPlayer,108,108},{PrivatePose::KneeGrabLoopAttacker,108,108}},
        0,false,{1096,1096},0,{},4103},
    {16,{582,581},{{PrivatePose::KneeGrabEscapePlayer,95,95},{PrivatePose::KneeGrabEscapeAttacker,61,95}},
        0,false,{1096,1096},0,{},4104},
    {16,{584,583},{{PrivatePose::KneeGrabThrowPlayer,95,95},{PrivatePose::KneeGrabThrowAttacker,63,95}},
        0,false,{1096,1096},0,{},4105},
    {2,{526,525},{{PrivatePose::ArmGrabPlayer,55,55},{PrivatePose::ArmGrabAttacker,55,55}},0,false,{1096,1096},0,{},3056},
    {2,{532,531},{{PrivatePose::ArmGrabFirstPlayer,85,85},{PrivatePose::ArmGrabFirstAttacker,85,85}},0,false,{1096,1096},0,{},4107},
    {2,{528,527},{{PrivatePose::ArmGrabSecondPlayer,80,80},{PrivatePose::ArmGrabSecondAttacker,80,80}},0,false,{1096,1096},0,{},4106},
    {2,{534,533},{{PrivatePose::ArmGrabFinalPlayer,184,175},{PrivatePose::ArmGrabFinalAttacker,170,175}},
        0,false,{1096,1096},0,{},4109,175},
    {2,{530,529},{{PrivatePose::ArmGrabEscapePlayer,92,104},{PrivatePose::ArmGrabEscapeAttacker,104,104}},
        0,false,{1096,1096},0,{},4108},
    {6,{9676,9677},{{PrivatePose::LunarArmPlayer,103,103},{PrivatePose::LunarArmVictim,93,103}},
        1,false,{864,864},0,{},1448,0,false},
    {16,{9682,9683},{{PrivatePose::LunarKneePlayer,110,126},{PrivatePose::LunarKneeVictim,126,126}},
        1,false,{864,864},0,{},1452,0,false},
    {4,{9621,9622},{{PrivatePose::DualLeftPlayer,100,100},{PrivatePose::DualLeftVictim,87,100}},
        38,false,{861,861},0,{2,0,9,0},1344},
    {2,{9630,9631},{{PrivatePose::DualRightPlayer,127,127},{PrivatePose::DualRightVictim,127,127}},
        52,false,{861,861},50,{},1346,0,true,true},
    {16,{9711,9712},{{PrivatePose::DualKneePlayer,125,134},{PrivatePose::DualKneeVictim,134,134}},
        77,false,{861,861},0,{0,7,0,0},1350},
    {16,{9667,9668},{{PrivatePose::FlailKneePlayer,96,96},{PrivatePose::FlailKneeVictim,90,96}},
        33,false,{858,858},0,{0,0,1,0},1428},
    {6,{8501,8502},{{PrivatePose::EnmaArmPlayer,131,131},{PrivatePose::EnmaArmVictim,111,131}},
        53,false,{866,866},0,{0,0,1,1},1472,0,false,true},
    {16,{9627,9628},{{PrivatePose::DualNeutralKneePlayer,120,120},{PrivatePose::DualNeutralKneeVictim,109,120}},
        50,false,{861,861},49,{48,0,0,0},1348,0,true,true},
    {16,{503,502},{{PrivatePose::KneeBlastPlayer,138,145},{PrivatePose::KneeBlastAttacker,145,145}},
        0,false,{1096,1096},0,{},4101,145},
    {6,{9661,9662},{{PrivatePose::FlailArmPlayer,115,125},{PrivatePose::FlailArmVictim,125,125}},
        69,false,{858,858},0,{0,0,1,1},1424},
    {16,{8506,8507},{{PrivatePose::EnmaKneePlayer,134,134},{PrivatePose::EnmaKneeVictim,134,134}},
        57,false,{866,866},0,{7,0,0,0},1474},
    {1,{9564,9565},{{PrivatePose::SwordHeadPlayer,112,112},{PrivatePose::SwordHeadVictim,77,112}},
        1,false,{857,857},0,{},1214,0,false,false,true},
    // World TU3 0x453 and 0x4b1. Keep the receiver alive until its
    // authored fatal command even when Ryu has already regained control.
    {1,{9334,590},{{PrivatePose::CatHeadPlayer,114,142},{PrivatePose::CatHeadVictim,142,142}},
        141,false,{857,1114},0,{},1180,0,false},
    {1,{604,605},{{PrivatePose::GallaHeadPlayer,113,153},{PrivatePose::GallaHeadVictim,141,153,69,1}},
        152,false,{1109,1109},0,{},1280,153,false},
    {1,{9679,9680},{{PrivatePose::LunarHeadPlayer,105,128},{PrivatePose::LunarHeadVictim,128,128}},
        1,false,{864,864},0,{},1450,0,false,false,true},
    {6,{577,557},{{PrivatePose::LunarMechArmPlayer,71,154},{PrivatePose::LunarMechArmVictim,124,154}},
        154,false,{1180,1180},0,{},1462,154,false},
    {1,{585,565},{{PrivatePose::LunarMechHeadPlayer,116,186},{PrivatePose::LunarMechHeadVictim,156,186}},
        186,false,{1180,1180},0,{},1464,186,false},
    {6,{637,638},{{PrivatePose::LunarGallaArmPlayer,71,124},{PrivatePose::LunarGallaArmVictim,124,124,69,1}},
        123,false,{1109,1109},0,{},1454,124,false},
    {1,{640,641},{{PrivatePose::LunarGallaHeadPlayer,116,156},{PrivatePose::LunarGallaHeadVictim,156,156,69,1}},
        155,false,{1109,1109},0,{},1456,156,false},
    {6,{7665,557},{{PrivatePose::LunarCatArmPlayer,116,125},{PrivatePose::LunarCatArmVictim,125,125}},
        124,false,{864,1114},0,{},1202,125,false},
    {1,{7667,597},{{PrivatePose::LunarCatHeadPlayer,102,139},{PrivatePose::LunarCatHeadVictim,139,139}},
        138,false,{864,1114},0,{},1204,139,false},
    {6,{7665,557},{{PrivatePose::LunarArioArmPlayer,116,144},{PrivatePose::LunarArioArmVictim,125,144}},
        144,false,{864,1118},0,{},1202,144,false,false,false,2202},
    {1,{7667,597},{{PrivatePose::LunarArioHeadPlayer,102,158},{PrivatePose::LunarArioHeadVictim,139,158}},
        158,false,{864,1118},0,{},1204,158,false,false,false,2204},
    {1,{9624,9625},{{PrivatePose::DualHeadPlayer,106,113},{PrivatePose::DualHeadVictim,113,113}},
        1,false,{861,861},0,{0,1,36,27},1352,113,false,false,true},
    {6,{571,551},{{PrivatePose::DualMechArmPlayer,117,142},{PrivatePose::DualMechArmVictim,112,142}},
        142,false,{1180,1180},0,{},1366,142,false},
    {1,{579,559},{{PrivatePose::DualMechHeadPlayer,99,148},{PrivatePose::DualMechHeadVictim,118,148}},
        148,false,{1180,1180},0,{},1368,148,false},
    {6,{619,620},{{PrivatePose::DualGallaArmPlayer,117,117},{PrivatePose::DualGallaArmVictim,93,117,69,1}},
        90,false,{1109,1109},0,{},1358,117,false},
    {1,{622,623},{{PrivatePose::DualGallaHeadPlayer,99,123},{PrivatePose::DualGallaHeadVictim,123,123,69,1}},
        122,false,{1109,1109},0,{},1360,123,false},
    {6,{6276,551},{{PrivatePose::DualCatArmPlayer,99,102},{PrivatePose::DualCatArmVictim,102,102}},
        101,false,{861,1114},0,{},1182,102,false},
    {1,{6278,591},{{PrivatePose::DualCatHeadPlayer,98,115},{PrivatePose::DualCatHeadVictim,115,115}},
        114,false,{861,1114},0,{},1184,115,false},
    {6,{6276,551},{{PrivatePose::DualArioArmPlayer,99,142},{PrivatePose::DualArioArmVictim,123,142}},
        142,false,{861,1118},0,{},1182,142,false,false,false,2182},
    {1,{6278,591},{{PrivatePose::DualArioHeadPlayer,98,134},{PrivatePose::DualArioHeadVictim,115,134}},
        134,false,{861,1118},0,{},1184,134,false,false,false,2184},
    {6,{575,555},{{PrivatePose::FlailMechArmPlayer,141,141},{PrivatePose::FlailMechArmVictim,109,141}},
        139,false,{1180,1180},0,{},1438,141,false},
    {1,{583,563},{{PrivatePose::FlailMechHeadPlayer,101,153},{PrivatePose::FlailMechHeadVictim,123,153}},
        153,false,{1180,1180},0,{},1440,153,false},
    {6,{643,644},{{PrivatePose::FlailGallaArmPlayer,141,141},{PrivatePose::FlailGallaArmVictim,99,141,69,1}},
        99,false,{1109,1109},0,{},1430,141,false},
    {1,{646,647},{{PrivatePose::FlailGallaHeadPlayer,101,127},{PrivatePose::FlailGallaHeadVictim,127,127,69,1}},
        127,false,{1109,1109},0,{},1432,127,false},
    {6,{9368,555},{{PrivatePose::FlailCatArmPlayer,141,141},{PrivatePose::FlailCatArmVictim,99,141}},
        98,false,{858,1114},0,{},1198,141,false},
    {1,{9370,595},{{PrivatePose::FlailCatHeadPlayer,127,129},{PrivatePose::FlailCatHeadVictim,129,129}},
        128,false,{858,1114},0,{},1200,129,false},
    {6,{9368,555},{{PrivatePose::FlailArioArmPlayer,141,141},{PrivatePose::FlailArioArmVictim,99,141}},
        118,false,{858,1118},0,{},1198,141,false,false,false,2198},
    {1,{9370,595},{{PrivatePose::FlailArioHeadPlayer,127,148},{PrivatePose::FlailArioHeadVictim,129,148}},
        148,false,{858,1118},0,{},1200,148,false,false,false,2200},
    {1,{8511,8512},{{PrivatePose::DabilahroHeadPlayer,174,174},{PrivatePose::DabilahroHeadVictim,124,174}},
        104,false,{866,866},0,{},1476,174,false,true},
    // World TU3 0x543: native head-only entry, left arm on frame 1 and both knees on frame 89.
    {1,{9664,9665},{{PrivatePose::FlailHeadPlayer,141,165},{PrivatePose::FlailHeadVictim,165,165}},
        1,false,{858,858},0,{0,1,89,89},1426,165,false,false,true},
    // World TU3 1391: the head is removed on 17, well before native defeat on 149.
    {16,{582,583},{{PrivatePose::LunarArioKneePlayer,110,150},{PrivatePose::LunarArioKneeVictim,130,150}},
        149,false,{1118,1118},17,{},1470,150,false},
    // World 1367 uses logical part 4 on frame 33 and publishes Arioch's head.
    {16,{579,580},{{PrivatePose::FlailArioKneePlayer,96,110},{PrivatePose::FlailArioKneeVictim,90,110}},
        109,false,{1118,1118},33,{},1446,110,false},
    // World 1291: the arm-category command cuts the head, then the live torso separates.
    {16,{573,574},{{PrivatePose::DualArioKneePlayer,120,125},{PrivatePose::DualArioKneeVictim,105,125}},
        124,false,{1118,1118},49,{},1370,125,false,false,false,0,50},
    // Sigma 2 PC 1479/1480: source Werewolf 117 publishes defeat at 142.
    {1,{8531,654},{{PrivatePose::DabilahroCatHeadPlayer,132,143},{PrivatePose::DabilahroCatHeadVictim,143,143}},
        142,false,{866,1114},0,{},1480,143,false},
    // Sigma 2 PC Enma/Arioch 1481/1482. The receiver cuts its head at 58
    // and writes zero HP at 123, separate from release and script completion.
    {16,{661,662},{{PrivatePose::DabilahroArioKneePlayer,132,134},{PrivatePose::DabilahroArioKneeVictim,124,134}},
        123,false,{1118,1118},58,{},1482,134,false},
    {6,{8521,650},{{PrivatePose::DabilahroMechArmPlayer,136,159},{PrivatePose::DabilahroMechArmVictim,119,159,44,0}},
        148,false,{866,1180},0,{},1478,159,false,false,false,2478},
    {1,{8531,654},{{PrivatePose::DabilahroMechHeadPlayer,132,177},{PrivatePose::DabilahroMechHeadVictim,137,177,44,0}},
        166,false,{866,1180},0,{},1480,177,false,false,false,2480},
    {6,{8521,650},{{PrivatePose::DabilahroGallaArmPlayer,136,141},{PrivatePose::DabilahroGallaArmVictim,131,141,69,1}},
        69,false,{866,1109},0,{},1478,141,false,false,false,3478},
    {1,{8531,654},{{PrivatePose::DabilahroGallaHeadPlayer,132,153},{PrivatePose::DabilahroGallaHeadVictim,143,153,69,1}},
        142,false,{866,1109},0,{},1480,153,false,false,false,3480},
    {6,{8521,650},{{PrivatePose::DabilahroCatArmPlayer,136,136},{PrivatePose::DabilahroCatArmVictim,109,136,44,0}},
        108,false,{866,1114},0,{},1478,136,false,false,false,4478},
    {6,{8521,650},{{PrivatePose::DabilahroArioArmPlayer,136,136},{PrivatePose::DabilahroArioArmVictim,109,136,44,0}},
        108,false,{866,1118},0,{},1478,136,false,false,false,5478},
    {1,{8531,654},{{PrivatePose::DabilahroArioHeadPlayer,132,153},{PrivatePose::DabilahroArioHeadVictim,143,153,44,0}},
        142,false,{866,1118},0,{},1480,153,false,false,false,5480},
    {16,{576,575},{{PrivatePose::SaiGrabPlayer,80,80},{PrivatePose::SaiGrabAttacker,80,80}},0,false,{1264,1264},0,{},4102},
    {16,{578,577},{{PrivatePose::SaiGrabLoopPlayer,108,108},{PrivatePose::SaiGrabLoopAttacker,108,108}},0,false,{1264,1264},0,{},4103},
    {16,{582,581},{{PrivatePose::SaiGrabEscapePlayer,95,95},{PrivatePose::SaiGrabEscapeAttacker,61,95}},0,false,{1264,1264},0,{},4104},
    {16,{503,502},{{PrivatePose::SaiBlastPlayer,138,145},{PrivatePose::SaiBlastAttacker,145,145}},0,false,{1264,1264},0,{},4101,145},
    {2,{526,525},{{PrivatePose::ClawArmPairedPlayer,150,159},{PrivatePose::ClawArmPairedAttacker,159,159}},0,false,{1092,1092},0,{},0,159,false,false,false,6525},
    {2,{511,510},{{PrivatePose::SamuraiArmPairedPlayer,165,165},{PrivatePose::SamuraiArmPairedAttacker,100,165}},0,false,{1237,1237},0,{},0,165,true,false,false,511},
    {16,{503,502},{{PrivatePose::ClawBlastPlayer,138,145},{PrivatePose::ClawBlastAttacker,145,145}},0,false,{1092,1092},0,{},4101,145,false,false,false,6502},
    {2,{526,525},{{PrivatePose::EnhancedClawArmPlayer,98,124},{PrivatePose::EnhancedClawArmAttacker,124,124}},0,false,{1335,1335},0,{},0,124,false,false,false,6526},
    {16,{571,570},{{PrivatePose::ClawHoldPlayer,58,58},{PrivatePose::ClawHoldAttacker,58,58}},0,false,{1092,1092},0,{},0,0,false,false,false,6570},
    {16,{575,574},{{PrivatePose::ClawHoldShortPlayer,58,58},{PrivatePose::ClawHoldShortAttacker,58,58}},0,false,{1092,1092},0,{},0,0,false,false,false,6574},
    {16,{573,572},{{PrivatePose::ClawHoldLongPlayer,68,68},{PrivatePose::ClawHoldLongAttacker,68,68}},0,false,{1092,1092},0,{},0,0,false,false,false,6572},
    {16,{577,576},{{PrivatePose::ClawHoldEscapePlayer,87,87},{PrivatePose::ClawHoldEscapeAttacker,85,87}},0,false,{1092,1092},0,{},0,0,false,false,false,6576},
    {16,{579,578},{{PrivatePose::ClawHoldBlastPlayer,161,150},{PrivatePose::ClawHoldBlastAttacker,152,150}},0,false,{1092,1092},0,{},0,150,false,false,false,6578},
    {16,{503,502},{{PrivatePose::EnhancedClawLowPairBase,138,145},{PrivatePose::EnhancedClawLowPairBase+1,145,145}},0,false,{1335,1335},0,{},4101,145,false,false,false,6503},
    {16,{571,570},{{PrivatePose::EnhancedClawLowPairBase+2,58,58},{PrivatePose::EnhancedClawLowPairBase+3,58,58}},0,false,{1335,1335},0,{},0,0,false,false,false,6570},
    {16,{575,574},{{PrivatePose::EnhancedClawLowPairBase+4,58,58},{PrivatePose::EnhancedClawLowPairBase+5,58,58}},0,false,{1335,1335},0,{},0,0,false,false,false,6574},
    {16,{573,572},{{PrivatePose::EnhancedClawLowPairBase+6,68,68},{PrivatePose::EnhancedClawLowPairBase+7,68,68}},0,false,{1335,1335},0,{},0,0,false,false,false,6572},
    {16,{577,576},{{PrivatePose::EnhancedClawLowPairBase+8,87,87},{PrivatePose::EnhancedClawLowPairBase+9,85,87}},0,false,{1335,1335},0,{},0,0,false,false,false,6577},
    {16,{579,578},{{PrivatePose::EnhancedClawLowPairBase+10,161,150},{PrivatePose::EnhancedClawLowPairBase+11,172,172}},0,false,{1335,1335},0,{},0,172,false,false,false,6579},
    {4,{501,500},{{PrivatePose::AriochHoldPoseBase,68,68},{PrivatePose::AriochHoldPoseBase+1,68,68}},0,false,{1118,1118},0,{},0,0,true,false,false,501},
    {4,{503,502},{{PrivatePose::AriochHoldPoseBase+2,50,50},{PrivatePose::AriochHoldPoseBase+3,50,50}},0,false,{1118,1118},0,{},0,0,true,false,false,503},
    {4,{505,504},{{PrivatePose::AriochHoldPoseBase+4,109,109},{PrivatePose::AriochHoldPoseBase+5,216,216}},0,false,{1118,1118},0,{},0,216,true,false,false,505},
    {2,{501,500},{{PrivatePose::SamuraiClosePlayer,137,137},{PrivatePose::SamuraiCloseAttacker,137,137}},0,false,{1237,1237},0,{},0,137,true,false,false,6501},
};

static bool useHeavyKneeOt=true;
static constexpr unsigned NoVariant=std::size(variants);
static constexpr unsigned MechArmVariant=4;
static constexpr unsigned CatArmVariant=5;
static constexpr unsigned AriochKneeVariant=6;
static constexpr unsigned AriochArmVariant=7;
static constexpr unsigned MechHeadVariant=8;
static constexpr unsigned GallaArmVariant=9;
static constexpr unsigned AriochHeadVariant=10;
static constexpr unsigned KneeGrabEntry=11,KneeGrabLoop=12,KneeGrabEscape=13,KneeGrabThrow=14;
static constexpr unsigned ArmGrabEntry=15,ArmGrabFirst=16,ArmGrabSecond=17,ArmGrabFinal=18,ArmGrabEscape=19;
static constexpr unsigned LunarArmVariant=20,LunarKneeVariant=21;
static constexpr unsigned DualLeftVariant=22,DualRightVariant=23,DualKneeVariant=24;
static constexpr unsigned FlailKneeVariant=25;
static constexpr unsigned DabilahroArmVariant=26;
static constexpr unsigned DualNeutralKneeVariant=27;
static constexpr unsigned KneeBlast=28;
static constexpr unsigned FlailArmVariant=29,DabilahroKneeVariant=30,SwordHeadVariant=31;
static constexpr unsigned CatHeadVariant=32,GallaHeadVariant=33;
static constexpr unsigned LunarHeadVariant=34,LunarMechArmVariant=35,LunarMechHeadVariant=36;
static constexpr unsigned LunarGallaArmVariant=37,LunarGallaHeadVariant=38;
static constexpr unsigned LunarCatArmVariant=39,LunarCatHeadVariant=40;
static constexpr unsigned LunarArioArmVariant=41,LunarArioHeadVariant=42;
static constexpr unsigned DualHeadVariant=43;
static constexpr unsigned DualMechArmVariant=44;
static constexpr unsigned DualMechHeadVariant=45;
static constexpr unsigned DualGallaArmVariant=46;
static constexpr unsigned DualGallaHeadVariant=47;
static constexpr unsigned DualCatArmVariant=48;
static constexpr unsigned DualCatHeadVariant=49;
static constexpr unsigned DualArioArmVariant=50;
static constexpr unsigned DualArioHeadVariant=51;
static constexpr unsigned FlailMechArmVariant=52;
static constexpr unsigned FlailMechHeadVariant=53;
static constexpr unsigned FlailGallaArmVariant=54;
static constexpr unsigned FlailGallaHeadVariant=55;
static constexpr unsigned FlailCatArmVariant=56;
static constexpr unsigned FlailCatHeadVariant=57;
static constexpr unsigned FlailArioArmVariant=58;
static constexpr unsigned FlailArioHeadVariant=59;
static constexpr unsigned DabilahroHeadVariant=60,FlailHeadVariant=61,LunarArioKneeVariant=62,FlailArioKneeVariant=63,DualArioKneeVariant=64;
static constexpr unsigned DabilahroCatHeadVariant=65,DabilahroArioKneeVariant=66;
static constexpr unsigned DabilahroMechArmVariant=67;
static constexpr unsigned DabilahroMechHeadVariant=68;
static constexpr unsigned DabilahroGallaArmVariant=69;
static constexpr unsigned DabilahroGallaHeadVariant=70;
static constexpr unsigned DabilahroCatArmVariant=71;
static constexpr unsigned DabilahroArioArmVariant=72;
static constexpr unsigned DabilahroArioHeadVariant=73;
static constexpr unsigned SaiGrabEntry=74,SaiGrabLoop=75,SaiGrabEscape=76,SaiBlast=77;
static constexpr unsigned ClawArmPair=78,SamuraiArmPair=79,ClawBlast=80,EnhancedClawArmPair=81;
static constexpr unsigned ClawArmFlashFrame=89,EnhancedClawArmFlashFrame=88,ClawArmBlastFrame=91;
static constexpr unsigned ClawArmFallDefeatFrame=126+32;
static constexpr unsigned SamuraiArmFlashFrame=96,SamuraiArmBlastFrame=100;
static constexpr unsigned ClawHoldEntry=82,ClawHoldShort=83,ClawHoldLong=84,ClawHoldEscape=85,ClawHoldBlast=86;
static constexpr unsigned ClawHoldFlashFrame=102,ClawHoldDefeatFrame=106,ClawHoldReleaseFrame=150;
static constexpr unsigned EnhancedClawBlast=87,EnhancedClawHoldEntry=88;
static constexpr unsigned EnhancedClawHoldOffset=EnhancedClawHoldEntry-ClawHoldEntry;
static constexpr unsigned AriochHoldEntry=ClawHoldBlast+EnhancedClawHoldOffset+1;
static constexpr unsigned AriochHoldLoop=AriochHoldEntry+1,AriochHoldEscape=AriochHoldEntry+2;
static constexpr unsigned SamuraiClosePair=AriochHoldEscape+1;
static_assert(SamuraiClosePair+1==NoVariant,"grapple indices track the variant table");
static bool clawArmGrapple(unsigned variant){return variant==ClawArmPair||variant==EnhancedClawArmPair;}
static bool singleArmGrapple(unsigned variant){return clawArmGrapple(variant)||variant==SamuraiArmPair;}
static bool gallaVariant(unsigned variant){
    return variant==GallaArmVariant||variant==GallaHeadVariant||
           variant==LunarGallaArmVariant||variant==LunarGallaHeadVariant||
           variant==DualGallaArmVariant||variant==DualGallaHeadVariant||
           variant==FlailGallaArmVariant||variant==FlailGallaHeadVariant||
           variant==DabilahroGallaArmVariant||variant==DabilahroGallaHeadVariant;
}
static constexpr unsigned ArmBlastFlashFrame=121,ArmBlastBreakFrame=126;
static constexpr unsigned ArmBladeReleaseFrame=32,ArmKunaiEquipFrame=49,ArmKunaiContactFrame=90;
static constexpr unsigned KneeBlastFlashFrame=76,KneeBlastBreakFrame=81,KneeBlastReleaseFrame=130;
static bool alternateSwordOtWeapon(uint16_t weapon){
    return Wounds::alternateSwordKind(weapon)||weapon==Wounds::WoodenSword;
}
static bool bluntOtWeapon(uint16_t weapon){return Wounds::bluntCutWeapon(weapon)||weapon==Wounds::WoodenSword;}
static constexpr uint16_t LunarWeapon=Wounds::LunarStaff,LunarIdle=1614;
static bool lunarOtWeapon(uint16_t weapon){return Wounds::lunarStaffKind(weapon);}
static constexpr uint16_t DualWeapon=Wounds::DualSwords,DualIdle=60;
static constexpr uint16_t FlailWeapon=Wounds::VigoorianFlail,NunchakuWeapon=Wounds::Nunchaku,FlailIdle=59;
static bool flailOtWeapon(uint16_t weapon){return Wounds::flailWeaponKind(weapon);}
static constexpr uint16_t DabilahroWeapon=Wounds::Dabilahro,FlawlessnessWeapon=Wounds::UnlaboredFlawlessness,
    DarkDragonBladeWeapon=Wounds::DarkDragonBlade;
static constexpr uint16_t HeavySwordIdle=0;
static bool adaptedEnmaWeapon(uint16_t weapon){
    return weapon==FlawlessnessWeapon||weapon==DarkDragonBladeWeapon;
}
static bool enmaOtWeapon(uint16_t weapon){
    return Wounds::heavyBladeKind(weapon);
}
static uint16_t playerIdleForWeapon(uint16_t weapon){
    if(lunarOtWeapon(weapon))return LunarIdle;
    if(weapon==DualWeapon)return DualIdle;
    if(flailOtWeapon(weapon))return FlailIdle;
    if(enmaOtWeapon(weapon))return HeavySwordIdle;
    return 58;
}
static bool saiGrapple(unsigned variant){return variant>=SaiGrabEntry&&variant<=SaiBlast;}
static bool enhancedClawHold(unsigned variant){
    return variant>=EnhancedClawHoldEntry&&variant<=ClawHoldBlast+EnhancedClawHoldOffset;
}
static unsigned clawHoldRole(unsigned variant){
    return enhancedClawHold(variant)?variant-EnhancedClawHoldOffset:variant;
}
static bool clawHoldGrapple(unsigned variant){
    const auto role=clawHoldRole(variant);
    return role>=ClawHoldEntry&&role<=ClawHoldBlast;
}
static bool clawHoldLoaded(bool enhanced=false){
    const auto offset=enhanced?EnhancedClawHoldOffset:0u;
    return std::all_of(variants+ClawHoldEntry+offset,variants+ClawHoldBlast+offset+1,
                       [](const Variant& v){return v.loaded;});
}
static unsigned grapplePhase(unsigned variant){
    const auto clawRole=clawHoldRole(variant);
    if(clawRole==ClawHoldEntry)return KneeGrabEntry;
    if(clawRole==ClawHoldShort||clawRole==ClawHoldLong)return KneeGrabLoop;
    if(clawRole==ClawHoldEscape)return KneeGrabEscape;
    if(variant==SaiBlast||variant==ClawBlast||variant==EnhancedClawBlast||clawRole==ClawHoldBlast)return KneeBlast;
    return saiGrapple(variant)?KneeGrabEntry+variant-SaiGrabEntry:variant;
}
static bool ariochHold(unsigned variant){return variant>=AriochHoldEntry&&variant<=AriochHoldEscape;}
static bool ariochHoldLoaded(){
    return std::all_of(variants+AriochHoldEntry,variants+AriochHoldEscape+1,
                       [](const Variant& variant){return variant.loaded;});
}
static bool grappleVariant(unsigned variant){
    const auto phase=grapplePhase(variant);
    return ariochHold(variant)||variant==SamuraiClosePair||singleArmGrapple(variant)||
        (phase>=KneeGrabEntry&&phase<=ArmGrabEscape)||phase==KneeBlast;
}
static bool saiGrapplesLoaded(){
    return variants[SaiGrabEntry].loaded&&variants[SaiGrabLoop].loaded&&
        variants[SaiGrabEscape].loaded&&variants[SaiBlast].loaded;
}
static bool lunarVariant(unsigned variant){
    return variant==LunarArmVariant||variant==LunarKneeVariant||variant==LunarArioKneeVariant||
           (variant>=LunarHeadVariant&&variant<=LunarArioHeadVariant);
}
static bool dualVariant(unsigned variant){
    return (variant>=DualLeftVariant&&variant<=DualKneeVariant)||variant==DualNeutralKneeVariant||variant==DualArioKneeVariant||
           (variant>=DualHeadVariant&&variant<=DualArioHeadVariant);
}
static bool flailVariant(unsigned variant){
    return variant==FlailKneeVariant||variant==FlailArmVariant||variant==FlailHeadVariant||variant==FlailArioKneeVariant||
           (variant>=FlailMechArmVariant&&variant<=FlailArioHeadVariant);
}
static bool dabilahroVariant(unsigned variant){
    return variant==DabilahroArmVariant||variant==DabilahroKneeVariant||
           variant==DabilahroHeadVariant||
           (variant>=DabilahroCatHeadVariant&&variant<=DabilahroArioHeadVariant);
}
static bool importedVariant(unsigned variant) {
    return lunarVariant(variant)||dualVariant(variant)||flailVariant(variant)||dabilahroVariant(variant);
}
static bool alternateSwordEntry(uint16_t action,const Byte* row) {
    // Stock Ryu's shared grounded sword Y and combo-heavy rows.
    // Full rows prevent a replaced action or light attack from borrowing an OT.
    std::array<uint16_t,6> expected{};
    switch(action){
    case 532:expected={58,535,0,523,0,0};break;    // XXY
    case 561:expected={1131,550,0,523,0,0};break; // XY
    case 589:expected={1131,550,0,548,0,0};break; // Native alternate XY row
    case 608:case 609:expected={613,460,0,767,0,0};break;
    case 610:case 611:expected={613,461,0,767,0,0};break;
    default:return false;
    }
    return memcmp(row,expected.data(),sizeof(expected))==0;
}
static bool stockHeavyRow(const Byte* row,uint16_t continuation,uint16_t motion,uint16_t command=767) {
    const std::array<uint16_t,6> expected{continuation,motion,0,command,0,0};
    return memcmp(row,expected.data(),sizeof(expected))==0;
}
static constexpr uint16_t StockGroundStabMotion=418;
static bool stockGroundStabEntry(uint16_t action,const Byte* row){
    return action==626&&row&&stockHeavyRow(row,58,StockGroundStabMotion,523);
}
static bool importedEntry(uint16_t weapon,uint16_t action,uint16_t motion,const Byte* row,bool released) {
    if(lunarOtWeapon(weapon)){
        const bool heavy=((action==1738||action==1739)&&motion==2140)||
            ((action==1740||action==1741)&&motion==2141);
        return heavy&&stockHeavyRow(row,1743,motion);
    }
    if(flailOtWeapon(weapon)){
        const bool heavy=((action==651||action==652)&&motion==1740)||
            ((action==653||action==654)&&motion==1741);
        // Sigma 1's Nunchaku heavy rows share this continuation and command
        // group. A released tap also needs an exact native heavy row.
        return heavy&&((weapon==FlailWeapon&&!released)||stockHeavyRow(row,657,motion));
    }
    if(enmaOtWeapon(weapon)){
        const bool heavy=(action==695||action==696)&&motion==1950;
        return heavy&&((!adaptedEnmaWeapon(weapon)&&!released)||stockHeavyRow(row,699,motion));
    }
    if(weapon!=DualWeapon)return false;
    if((action==1875&&motion==2740)||((action==1876||action==1877)&&motion==2741))
        return !released||stockHeavyRow(row,1879,motion);
    // The ordinary XY route commits 1920/2704 on a fresh Y. Its source
    // counterpart 1970/6245 owns the same arm and knee OT receiver rows.
    if(action!=1920||motion!=2704)return false;
    if(released)return stockHeavyRow(row,1131,motion,548);
    uint16_t fallback;
    memcpy(&fallback,row,sizeof(fallback));
    return fallback==1131&&row[6]==36&&row[7]==2;
}
static constexpr unsigned GrappleCameraActions[]={1004,0,1006,0,371,1009,1008,1011,1010};
static constexpr unsigned RightArmFinisher=2;
static constexpr unsigned RightArmLandingFrame=130;
static Clip combinedCollapseClip{PrivatePose::CombinedKneeCollapse,60,60};
static bool combinedCollapseLoaded=false;
static Clip clawCombinedCollapseClip{PrivatePose::ClawCombinedKneeCollapse,69,69};
static bool clawCombinedCollapseLoaded=false;
static const Clip& combinedClip(unsigned family){return family==1?clawCombinedCollapseClip:combinedCollapseClip;}
static constexpr unsigned CombinedCollapseLease=NoVariant,ClawCombinedCollapseLease=NoVariant+1;
static constexpr unsigned PoseLeaseWords=(ClawCombinedCollapseLease+64)/64;
static bool currentHeadWound(unsigned slot);

static bool stockSwordNinja(unsigned slot);
static bool nativeHeadCutAvailable(unsigned slot);
static bool ariochHeadCutAvailable(unsigned slot);
struct OtCut {
    unsigned frame=0;
    Wounds::Part part=Wounds::Head;
    Wounds::CutStyle style=Wounds::CutStyle::Standard;
};
using CutStyle=Wounds::CutStyle;
// Source command order within an original receiver. These are exact
// anatomy matches on the checked host rigs, not raw node-number copies.
static constexpr std::array<OtCut,3> enmaCuts[] {
    {{{3,Wounds::LeftLeg,CutStyle::MechFoot},{68,Wounds::Head},{117,Wounds::Torso,CutStyle::MechBody}}},
    {{{56,Wounds::RightArm,CutStyle::MechHand},{134,Wounds::Torso,CutStyle::MechBody}}},
    {{{3,Wounds::LeftLeg},{4,Wounds::RightLeg},{69,Wounds::Head}}},
    {{{56,Wounds::Torso,CutStyle::GallaWaist}}},
    {{{3,Wounds::LeftLeg},{69,Wounds::Head}}},
    {{{3,Wounds::RightLeg},{67,Wounds::Head}}},
    {{{56,Wounds::RightArm,CutStyle::ArioForearm}}},
};
static_assert(std::size(enmaCuts)==DabilahroArioHeadVariant-DabilahroMechArmVariant+1);
static const std::array<OtCut,3>* enmaEvents(unsigned variant){
    return variant>=DabilahroMechArmVariant&&variant<=DabilahroArioHeadVariant?
        &enmaCuts[variant-DabilahroMechArmVariant]:nullptr;
}
static unsigned enmaReceiverVariant(unsigned slot,uint16_t kind,uint8_t mask){
    if(kind==77&&mask==16)
        return variants[DabilahroArioKneeVariant].loaded&&ariochHeadCutAvailable(slot)?
            DabilahroArioKneeVariant:NoVariant;
    const bool head=kind==33?mask==1:!mask&&currentHeadWound(slot);
    const bool arm=(mask==2||mask==4)&&!currentHeadWound(slot);
    if(!head&&!arm)return NoVariant;
    unsigned variant=NoVariant;
    switch(kind){
    case 92:variant=head?DabilahroMechHeadVariant:DabilahroMechArmVariant;break;
    case 33:variant=head?DabilahroGallaHeadVariant:DabilahroGallaArmVariant;break;
    case 85:case 109:variant=head?DabilahroCatHeadVariant:DabilahroCatArmVariant;break;
    case 77:variant=head?DabilahroArioHeadVariant:DabilahroArioArmVariant;break;
    default:return NoVariant;
    }
    if(!variants[variant].loaded)return NoVariant;
    if(const auto events=enmaEvents(variant))for(const auto& cut:*events){
        if(!cut.frame)break;
        const bool ready=cut.part==Wounds::Head&&kind!=33?nativeHeadCutAvailable(slot):
            Wounds::pairedCutReady(slot,cut.part,cut.style);
        if(!ready)return NoVariant;
    }
    return variant;
}
struct ImportedReceiver {
    std::array<unsigned,2> lunar,dual,flail; // Arm and head route for each weapon.
};
static constexpr ImportedReceiver importedReceivers[]{
    {{LunarMechArmVariant,LunarMechHeadVariant},{DualMechArmVariant,DualMechHeadVariant},{FlailMechArmVariant,FlailMechHeadVariant}},
    {{LunarGallaArmVariant,LunarGallaHeadVariant},{DualGallaArmVariant,DualGallaHeadVariant},{FlailGallaArmVariant,FlailGallaHeadVariant}},
    {{LunarCatArmVariant,LunarCatHeadVariant},{DualCatArmVariant,DualCatHeadVariant},{FlailCatArmVariant,FlailCatHeadVariant}},
    {{LunarArioArmVariant,LunarArioHeadVariant},{DualArioArmVariant,DualArioHeadVariant},{FlailArioArmVariant,FlailArioHeadVariant}},
};
static const ImportedReceiver* importedReceiver(uint16_t kind){
    switch(kind){
    case 92:return &importedReceivers[0];
    case 33:return &importedReceivers[1];
    case 85:case 109:return &importedReceivers[2];
    case 77:return &importedReceivers[3];
    default:return nullptr;
    }
}
static unsigned importedReceiverVariant(unsigned slot,uint16_t kind,uint16_t weapon,uint8_t mask,
                                        const ImportedReceiver& receiver){
    const bool head=kind==33?mask==1:!mask&&currentHeadWound(slot);
    const bool arm=(mask==2||mask==4)&&!currentHeadWound(slot);
    if(kind==77&&mask==16&&!currentHeadWound(slot)){
        if(weapon==DualWeapon)
            return variants[DualArioKneeVariant].loaded&&ariochHeadCutAvailable(slot)&&Wounds::ariochTorsoReady(slot)?
                DualArioKneeVariant:NoVariant;
        const auto knee=lunarOtWeapon(weapon)?LunarArioKneeVariant:FlailArioKneeVariant;
        return variants[knee].loaded&&ariochHeadCutAvailable(slot)?knee:NoVariant;
    }
    if(!head&&!arm)return NoVariant;
    const auto& choices=lunarOtWeapon(weapon)?receiver.lunar:weapon==DualWeapon?receiver.dual:receiver.flail;
    const auto variant=choices[head];
    return variants[variant].loaded?variant:NoVariant;
}
static unsigned authoredVariantFor(unsigned slot,uint16_t entryMotion,uint8_t mask,bool headWound) {
    auto a=actor(slot);
    const auto kind=at<uint16_t>(a,0x2810);
    const bool disarmedKnee=mask==Wounds::DisarmedKneeWound&&!headWound;
    // Use a knee pair as the grounded fallback for this exact three-part
    // wound. All other combined states keep their existing source gates.
    if(disarmedKnee){
        const auto* rig=Wounds::profileForModel(at<Byte*>(a,0x26e8),kind);
        if(!rig||!Wounds::swordNinjaRig(*rig,kind))return NoVariant;
        mask=Wounds::LeftKneeWound;
    }
    if(mask&&((mask&(mask-1))||headWound))return NoVariant;
    const bool armWound=mask==2||mask==4;
    const auto weapon=at<uint16_t>(base,0xd63080);
    if(lunarOtWeapon(weapon)||weapon==DualWeapon||flailOtWeapon(weapon)||enmaOtWeapon(weapon)){
        const auto profile=Wounds::profileForModel(at<Byte*>(a,0x26e8),kind);
        if(!profile)return NoVariant;
        if(const auto* receiver=importedReceiver(profile->kind))
            return enmaOtWeapon(weapon)?enmaReceiverVariant(slot,profile->kind,mask):
                importedReceiverVariant(slot,profile->kind,weapon,mask,*receiver);
        const bool swordNinja=Wounds::swordNinjaRig(*profile,kind);
        // Grounded riders and the Dual-Sai rig can use the shared Lunar pose.
        const bool lunarArmReceiver=lunarOtWeapon(weapon)&&armWound&&
            (Wounds::samuraiKind(kind)||kind==Wounds::SamuraiMageKind);
        if(!swordNinja&&!lunarArmReceiver)return NoVariant;
        unsigned variant=NoVariant;
        if(lunarOtWeapon(weapon)){
            if(!mask&&currentHeadWound(slot)&&stockSwordNinja(slot))variant=LunarHeadVariant;
            else if(mask&&!currentHeadWound(slot)){
                if(mask==2||mask==4)variant=LunarArmVariant;
                else if(mask==16)variant=LunarKneeVariant;
            }
        }
        if(weapon==DualWeapon){
            if(!mask&&profile->name=="genin"&&stockSwordNinja(slot)&&currentHeadWound(slot))
                variant=DualHeadVariant;
            if(mask==4)variant=DualLeftVariant;
            if(mask==2)variant=DualRightVariant;
            if(mask==16){
                const bool neutral=entryMotion==2740||entryMotion==2741;
                variant=!disarmedKnee&&neutral&&variants[DualNeutralKneeVariant].loaded?DualNeutralKneeVariant:DualKneeVariant;
            }
        }
        if(flailOtWeapon(weapon)){
            if(!mask&&profile->name=="genin"&&stockSwordNinja(slot)&&currentHeadWound(slot))
                variant=FlailHeadVariant;
            else if(mask==16)variant=FlailKneeVariant;
            else if(mask==2||mask==4)variant=FlailArmVariant;
        }
        if(enmaOtWeapon(weapon)){
            if(!mask&&profile->name=="genin"&&stockSwordNinja(slot)&&currentHeadWound(slot))variant=DabilahroHeadVariant;
            else if(mask==16)variant=DabilahroKneeVariant;
            else if(mask==2||mask==4)variant=DabilahroArmVariant;
        }
        if(variant==NoVariant||!variants[variant].loaded)return NoVariant;
        // The alternate Dual paths still require their original torso/entry fit.
        // Flail and Dabilahro can finish with the receiver's own fitted cuts.
        if(!disarmedKnee&&profile->name!="genin"&&(variant==DualRightVariant||variant==DualNeutralKneeVariant||
            (variant==DualKneeVariant&&entryMotion!=2704)))
            return NoVariant;
        return variant;
    }
    if(kind==33) {
        if(!Wounds::profileForModel(at<Byte*>(a,0x26e8),33))return NoVariant;
        if(mask==1)return variants[GallaHeadVariant].loaded?GallaHeadVariant:NoVariant;
        return armWound&&variants[GallaArmVariant].loaded?GallaArmVariant:NoVariant;
    }
    if(headWound) {
        const auto profile=Wounds::profileForModel(at<Byte*>(a,0x26e8),kind);
        if(!profile)return NoVariant;
        if(profile->kind==92&&variants[MechHeadVariant].loaded)return MechHeadVariant;
        if(profile->kind==77&&variants[AriochHeadVariant].loaded)return AriochHeadVariant;
        if((profile->kind==85||profile->kind==109)&&variants[CatHeadVariant].loaded)return CatHeadVariant;
        if(variants[SwordHeadVariant].loaded&&WoundedContract::model(profile,kind)==&WoundedContract::Sword&&
           stockSwordNinja(slot))return SwordHeadVariant;
        return NoVariant;
    }
    const uint16_t receiverKind=kind>=129&&kind<=131?92:kind;
    if(importedReceiver(receiverKind)) {
        // These receivers have their own authored responses. A generic
        // selector entry cannot supply a missing response on their rig.
        const auto profile=Wounds::profileForModel(at<Byte*>(a,0x26e8),kind);
        if(!profile||profile->kind!=receiverKind)return NoVariant;
        if(mask==16&&receiverKind==77&&variants[AriochKneeVariant].loaded)return AriochKneeVariant;
        if(!armWound)return NoVariant;
        const unsigned arm=receiverKind==92?MechArmVariant:receiverKind==77?AriochArmVariant:CatArmVariant;
        return variants[arm].loaded?arm:NoVariant;
    }
    for(unsigned i=1;i<MechArmVariant;++i)
        if(variants[i].loaded&&variants[i].wound==mask) {
            // The original charge branch admits 9567/9568 before the swing.
            // Sigma 1's observed neutral-heavy charge entry is motion 461.
            if(variants[i].wound==16&&(!useHeavyKneeOt||entryMotion!=461))continue;
            return i;
        }
    return variants[0].loaded&&variants[0].wound==mask?0:NoVariant;
}
// A shared 15-bone pair can finish these receivers' existing wounds.
// The fitted route uses the same authored cut markers with the receiver's
// own model, cap assets and native head rule.
static unsigned fittedVariantFor(unsigned slot,uint16_t entryMotion,uint8_t mask) {
    const auto a=actor(slot);
    const auto kind=at<uint16_t>(a,0x2810);
    const auto profile=Wounds::profileForModel(at<Byte*>(a,0x26e8),kind);
    if(!profile||a[0x284b]!=15||profile->bones!=15||state(slot)[0x2691]!=0)return NoVariant;
    const bool knee=(mask&Wounds::LeftKneeWound)!=0;
    if(profile->kind==85||profile->kind==109){
        if(!knee)return NoVariant;
    }else{
        switch(profile->kind){
        case 13:case 14:case 17:case 19:case 22:case 23:case 40:case 46:
        case 68:case 94:case 95:case 107:case 108:case 128:break;
        default:return NoVariant;
        }
    }
    const unsigned arms=mask&6;
    if(!knee&&!arms)return NoVariant;
    const auto part=knee?Wounds::LeftLeg:(arms&4)?Wounds::LeftArm:Wounds::RightArm;
    if(!(profile->capParts&(1u<<part)))return NoVariant;
    const auto weapon=at<uint16_t>(base,0xd63080);
    unsigned variant=NoVariant;
    if(lunarOtWeapon(weapon))variant=knee?LunarKneeVariant:LunarArmVariant;
    else if(weapon==DualWeapon){
        if(knee)variant=entryMotion==2704||!variants[DualNeutralKneeVariant].loaded?
            DualKneeVariant:DualNeutralKneeVariant;
        else variant=(arms&4)?DualLeftVariant:DualRightVariant;
    }else if(flailOtWeapon(weapon))variant=knee?FlailKneeVariant:FlailArmVariant;
    else if(enmaOtWeapon(weapon))variant=knee?DabilahroKneeVariant:DabilahroArmVariant;
    else if(Wounds::dragonSwordKind(weapon)||alternateSwordOtWeapon(weapon)){
        if(!knee)variant=(arms&4)?1:RightArmFinisher;
        else if(useHeavyKneeOt&&entryMotion==461&&variants[3].loaded)variant=3;
        else if(entryMotion==460||entryMotion==461||entryMotion==535||entryMotion==550||
                entryMotion==StockGroundStabMotion)variant=0;
    }
    return variant!=NoVariant&&variants[variant].loaded?variant:NoVariant;
}

static unsigned variantFor(unsigned slot,uint16_t entryMotion,bool* fitted=nullptr) {
    if(fitted)*fitted=false;
    const auto mask=Wounds::woundMask(slot);
    const bool headWound=currentHeadWound(slot);
    if(!mask&&!headWound)return NoVariant;
    const auto authored=authoredVariantFor(slot,entryMotion,mask,headWound);
    if(authored!=NoVariant||headWound||!(mask&(6|Wounds::LeftKneeWound)))return authored;
    const auto variant=fittedVariantFor(slot,entryMotion,mask);
    if(fitted)*fitted=variant!=NoVariant;
    return variant;
}

struct Pair {
    bool active=false,begun=false,playerReleased=false,victimDone=false,hit=false;
    bool fittedReceiver=false;
    bool victimReleased=false;
    bool kneeEscapeLandingPending=false;
    uint16_t playerMotion=461,playerIdle=58,playerWeapon=0;
    unsigned pendingImpact=0;
    bool headApplied=false,torsoApplied=false,cutShown=false;
    uint8_t limbEvents=0,entryWound=0;
    std::array<size_t,2> audioCursor{};
    unsigned lastCutAudioFrame=0;
    float frame=1;
    unsigned slot=0,ticks=0,variant=0,grapplePhase=0;
    ULONGLONG startedAt=0,phaseStartedAt=0;
    Byte playerIndex=0,victimIndex=0;
    Byte victimSolver=0;
    uint16_t victimKind=14,victimDeathAction=45;
    uintptr_t playerResource=0,victimResource=0;
    uintptr_t playerModel=0,victimModel=0;
    uint64_t playerGeneration=0,victimGeneration=0;
    std::array<Byte,192> rotation{};
    std::array<float,3> origin{};
    std::array<float,3> grappleCameraOrigin{};
    std::array<std::array<float,2>,2> grapplePhaseOffset{};
    std::array<float,2> grappleClearFrame{},grappleStopFrame{};
    bool victimGrounded=false,checkedRightArmLanding=false;
    std::array<float,3> victimLandingPosition{};
};
static Pair pair;
struct GrappleRequest {
    unsigned attacker=0,updates=0;
    uint64_t attackerGeneration=0,playerGeneration=0;
    uintptr_t attackerModel=0,playerModel=0;
    uintptr_t attackerResource=0,playerResource=0;
    std::array<std::array<float,3>,2> contactRoots{};
    unsigned entry=KneeGrabEntry;
    unsigned entryContactDamage=0;
};
static GrappleRequest grappleRequest;
struct GrappleState {
    unsigned resistance=0,damageIndex=0,effectIndex=0,posed=0,clawHoldCycles=0;
    unsigned entryContactDamage=0,ariochLoopHits=0;
    unsigned blastFlashFrame=0;
    std::optional<std::array<float,3>> blastOrigin;
    bool blastIssued=false;
    bool playerDefeated=false;
};
static GrappleState grapple;
static constexpr unsigned GrappleResistanceGain=12,GrappleResistanceCap=90,GrappleEscapeThreshold=40;
static bool grappleActive(){return pair.active&&grappleVariant(pair.variant);}
static bool armGrappleActive(){return grappleActive()&&pair.variant>=ArmGrabEntry&&pair.variant<=ArmGrabEscape;}
static bool grappleEntry(unsigned variant){
    const auto phase=grapplePhase(variant);
    return variant==AriochHoldEntry||variant==SamuraiClosePair||singleArmGrapple(variant)||phase==KneeGrabEntry||phase==ArmGrabEntry||
        (phase==KneeBlast&&!clawHoldGrapple(variant));
}
struct FinisherRequest {
    unsigned slot=0;
    uint16_t action=0,motion=0;
    uint64_t playerGeneration=0,victimGeneration=0;
    uintptr_t playerModel=0,victimModel=0;
    ULONGLONG selectedAt=0;
    bool grounded=false;
    uint16_t weapon=0;
    uintptr_t playerResource=0;
};
static FinisherRequest finisherRequest;
struct HeavyIntent {
    ULONGLONG expires=0;
    uint64_t generation=0;
    uintptr_t model=0;
    uint16_t weapon=0;
    bool released=false;
};
static HeavyIntent heavyIntent;
// Let the native fatal action run its cleanup, but retain the imported corpse
// pose instead of replaying an unrelated upward death reaction.
struct CorpseNode {Byte* node=nullptr;std::array<float,16> matrix{};};
struct Corpse {bool grounded=false;unsigned slot=0,ticks=0,variant=0;Byte index=0,solver=0;uint16_t kind=14;uintptr_t resource=0,model=0;
    uint64_t generation=0;
    std::array<Byte,192> rotation{};std::array<float,3> position{};
    bool combinedCollapse=false,collapseSampled=false,terminalPublished=false;
    uint8_t combinedFamily=0;
    float collapseFrame=3;
    unsigned renderCount=0;
    std::array<CorpseNode,Wounds::MaxRenderNodes> renderNodes{};
};
static std::array<Corpse,64> corpses{};
static std::bitset<64> corpseSlots{};
static bool heldCorpse(unsigned slot);
// OPT replacement geometry is outside the imported 15-bone pose. Keep its
// transform attached to the original chest and remove the original head mesh.
struct HeadWound {Byte index=0;uintptr_t resource=0;Byte* model=nullptr;
    uint16_t kind=14;
    uint64_t generation=0;
    Byte* chest=nullptr;Byte* wounded=nullptr;Byte* head=nullptr;Byte* fragment=nullptr;Byte* seam=nullptr;
    Byte* crushedEffect=nullptr;Byte* crushedGeometry=nullptr;};
static std::array<HeadWound,64> headWounds{};
static std::bitset<64> headWoundSlots{};
// A queued private-key borrower may outlive pair cancellation. Keep its pose
// bytes leased, as the wounded-pose adapter already does; never retail-fallback
// an imported key merely because its actor reset between callbacks.
static std::array<std::array<std::atomic<uint64_t>,PoseLeaseWords>,64> poseLeases{};
static constexpr uint64_t leaseBit(unsigned index){return uint64_t{1}<<(index%64);}
static void publishPoseLease(unsigned slot,unsigned index){
    poseLeases[slot][index/64].fetch_or(leaseBit(index),std::memory_order_release);
}

static unsigned cooldown=0,finished=0;
static bool recoveryPending=false;
static uint64_t recoveryGeneration=0;
static uintptr_t recoveryModel=0;
static unsigned recoveryVariant=0;
static uint16_t recoveryAction=58;
static float recoveryFrame=0;
using VoidCall=void(*)();
using RootCall=void(*)(Byte*);
using Lookup=void*(*)(uint8_t,int16_t);
using Damage=uint8_t(*)(Byte*,uint8_t,uint16_t);
using DirectDamage=uint64_t(*)(Byte*,Byte*,uint8_t,float);
using ProjectileDamage=uint64_t(*)(Byte*,uint8_t,float);
using ReactionLookup=Byte*(*)(Byte*,Byte*,Byte*);
using SlotCall=void(*)(uint16_t);
using ActionCall=void(*)(Byte*,uint16_t);
using DrawCall=void(*)(Byte*,Byte*);
using ActorReset=void(*)(Byte*,char);
static ActorReset originalActorReset;
static void resetActor(Byte* actor,char mode){
    ActorLifetime::observeReset(actor);
    originalActorReset(actor,mode); // Exactly once, same native inputs/result.
}
static VoidCall originalInit,originalEvent,originalPose,originalWorldPose,originalCombatResults,originalMovementRoot;
static void(*originalModelPose)(Byte*);
static void(*originalChildAttachment)(Byte*,Byte*,Byte*);
static SlotCall originalActorLogic,originalTargeting;
static ActionCall originalActionChange;
static RootCall originalRoot;
static Lookup originalLookup;
static DirectDamage originalDirectDamage;
static ProjectileDamage originalProjectileDamage;
static ReactionLookup originalReactionLookup;
static int16_t(*originalStockCandidate)(int);
static Byte*(*originalConditionalData)(Byte*,uint8_t);
static thread_local Byte* skipStockCandidateBank=nullptr;
static std::array<Wounds::HitContext,64> incomingHits{};
struct FatalOpening {
    Wounds::HitContext contact{};
    Wounds::HitContext reaction{};
    uint64_t playerGeneration=0;
    bool confirmed=false;
    uint16_t equipped=0;
    bool sharedSword=false;

    void observeReaction(const Wounds::HitContext& hit){
        if(reaction.nativeReaction==65535&&Wounds::matchesFatalOpening(contact,hit))
            reaction=hit;
    }
};
static std::array<FatalOpening,64> fatalOpenings{};
static Damage damage;
static DrawCall originalDraw,originalShadow;
static OtCamera::Collision originalCameraCollision;
static OtCamera::Publisher originalCameraPublish;
static void(*resetPosition)(uint16_t);
static void(*setCombatAction)(uint16_t,uint16_t);
static void(*refreshSpatial)(Byte*);
using WorldSegment=uint8_t(*)(Byte*,const float*,const float*,float*,float*,void*,void*);
static WorldSegment worldSegment;
static Byte*(*actionRecord)(Byte*,uint16_t);
static void(*severPart)(Byte*,uint16_t,uint16_t,uint16_t);
static Byte*(*modelNode)(Byte*,uint32_t);

static bool readable(const Byte* p,size_t bytes) {
    while(bytes) {
        const auto span=NativeMemory::readableBytes(p);
        if(!span)return false;
        const auto count=std::min(bytes,span);
        p+=count;bytes-=count;
    }
    return true;
}
// Qualify actual models and their entire native action bank before using a
// family's carrier map. This does not enable that family's imported behavior.
static const WoundedContract::Actions* qualifiedWoundedActions(unsigned slot){
    RenderProfile::Scope profile(RenderProfile::FamilyGate);
    if(slot==0||slot>=64||!actionRecord)return nullptr;
    const auto a=actor(slot);if(!humanoid(a))return nullptr;
    const auto kind=at<uint16_t>(a,0x2810);const auto model=at<Byte*>(a,0x26e8);
    const auto generation=ActorLifetime::generation(slot);
    const auto resource=at<uintptr_t>(a,0x26d0),parameters=at<uintptr_t>(a,0x26e0);
    const auto rows=actionRecord(a,0);
    struct BankLease {
        uint64_t generation=0;uintptr_t resource=0,parameters=0,model=0,rows=0;
        uint16_t kind=65535;const WoundedContract::Actions* contract=nullptr;bool valid=false;
        const Wounds::WoundProfile* profile=nullptr;Byte* rawModel=nullptr;
    };
    static std::array<BankLease,64> leases{};auto& lease=leases[slot];
    const bool same=lease.kind==kind&&lease.generation==generation&&lease.resource==resource&&
        lease.parameters==parameters&&lease.model==reinterpret_cast<uintptr_t>(model)&&
        lease.rows==reinterpret_cast<uintptr_t>(rows);
    if(same&&lease.valid){
        // The native actor generation owns these already-validated immutable
        // model/bank allocations. Repeating VirtualQuery in every AI/pose
        // callback cost milliseconds per call on the real game heap. Keep
        // checking the raw binding, exact model metadata and native row bounds;
        // a new allocation/identity takes the full readable/hash path.
        const auto raw=model?at<Byte*>(model):nullptr;
        const auto p=lease.profile;const auto contract=lease.contract;
        if(raw==lease.rawModel&&raw&&p&&contract){
        if(memcmp(raw,"TMC\0",4)||((kind!=14||p->name!="genin")&&at<uint32_t>(raw,16)!=p->modelSize)||
           memcmp(raw+80,p->name.data(),p->name.size())||raw[80+p->name.size()]||
           actionRecord(a,contract->count-1)!=rows+(contract->count-1)*12||actionRecord(a,contract->count))return nullptr;
        return contract;
        }
    }
    const auto p=Wounds::profileForModel(model,kind);
    const auto contract=WoundedContract::model(p,kind);
    if(!contract||!rows||!readable(rows,contract->count*12)||
       actionRecord(a,contract->count-1)!=rows+(contract->count-1)*12||actionRecord(a,contract->count))return nullptr;
    if(!same||lease.contract!=contract||lease.rawModel!=at<Byte*>(model)||lease.profile!=p){
        lease={generation,resource,parameters,reinterpret_cast<uintptr_t>(model),reinterpret_cast<uintptr_t>(rows),
            kind,contract,WoundedContract::validate(*contract,rows,contract->count),p,at<Byte*>(model)};
    }
    return lease.valid?contract:nullptr;
}
static bool stockSwordNinja(unsigned slot){
    if(slot==0||slot>=64||!humanoid(actor(slot)))return false;
    if(at<uint16_t>(actor(slot),0x2810)==14)return true; // Existing accepted Brown Ninja path.
    return qualifiedWoundedActions(slot)==&WoundedContract::Sword;
}

// The native sever routine assumes the requested part has a rule. Validate
// the owned model's head rule before calling it; missing rules are unsafe.
struct HeadRule {
    uint16_t body=0,fragment=0,seam=0xffff;
};
static bool headRule(Byte* a,const Wounds::WoundProfile& profile,HeadRule& result) {
    auto model=at<Byte*>(a,0x26e8);
    if(!readable(model,0x20))return false;
    auto raw=at<Byte*>(model);
    if(!readable(raw,0xc0)||memcmp(raw,"TMC\0\0\0\0\0",8)||
       at<uint32_t>(raw,8)!=0x10000)return false;
    size_t size=at<uint32_t>(raw,0x10),table=at<uint32_t>(raw,0x20);
    unsigned count=at<uint32_t>(raw,0x14);
    if(size<0xc0||size>4*1024*1024||count>64||!count||
       table>size||count*4>size-table||0x90+count*4>size||!readable(raw,size))return false;
    Byte* misc=nullptr;
    for(unsigned i=0;i<count;i++)if(at<uint32_t>(raw,0x90+i*4)==0x20) {
        size_t off=at<uint32_t>(raw,table+i*4);
        if(off>size||size-off<0x30)return false;
        misc=raw+off;break;
    }
    if(!misc||memcmp(misc,"MISCDATA",8))return false;
    size_t off=static_cast<size_t>(misc-raw),length=at<uint32_t>(misc,0x10);
    unsigned children=at<uint32_t>(misc,0x14);size_t childTable=at<uint32_t>(misc,0x20);
    if(length<0x30||length>size-off||children<7||children>64||
       childTable>length||children*4>length-childTable)return false;
    size_t ruleOffset=at<uint32_t>(misc,childTable+6*4);
    if(ruleOffset>length||length-ruleOffset<40)return false;
    auto rule=misc+ruleOffset;
    // One stock head rule with exactly one body variant and detached part.
    if(at<uint16_t>(rule)!=1||at<uint16_t>(rule,2)!=1||at<uint16_t>(rule,16)!=1||
       at<uint16_t>(rule,22)!=1||at<uint16_t>(rule,26)!=1||
       at<uint16_t>(rule,38)!=4)return false;
    result.body=at<uint16_t>(rule,34);result.fragment=at<uint16_t>(rule,36);
    if(result.body<15||result.body>=profile.count||profile.parents[result.body]!=0||
       result.fragment<15||result.fragment>=profile.count||profile.parents[result.fragment]!=1||
       !modelNode(model+16,0)||!modelNode(model+16,1)||
       !modelNode(model+16,result.body)||!modelNode(model+16,result.fragment))return false;
    for(unsigned node=15;node<profile.count;++node) {
        if(node==result.fragment||profile.parents[node]!=1)continue;
        if(result.seam!=0xffff)return false;
        result.seam=static_cast<uint16_t>(node);
    }
    return true;
}

static bool ariochHeadCutAvailable(unsigned slot){
    return at<uint16_t>(actor(slot),0x2810)==77&&nativeHeadCutAvailable(slot);
}
static bool nativeHeadCutAvailable(unsigned slot){
    auto a=actor(slot);
    const auto* profile=Wounds::profileForModel(at<Byte*>(a,0x26e8),at<uint16_t>(a,0x2810));
    HeadRule rule;
    return profile&&a[0x284d]&&severPart&&modelNode&&headRule(a,*profile,rule);
}
static bool currentHeadWound(unsigned slot) {
    if(slot>=headWounds.size()||!headWoundSlots[slot])return false;
    const auto& w=headWounds[slot];
    auto a=actor(slot);
    if(ActorLifetime::generation(slot)!=w.generation||!humanoid(a)||a[0x288c]!=w.index||at<uintptr_t>(a,0x26d0)!=w.resource||
       at<Byte*>(a,0x26e8)!=w.model||a[0x284d]||at<uint16_t>(a,0x2810)!=w.kind) {
        headWoundSlots.reset(slot);return false;
    }
    return true;
}
static bool updateHeadWound(unsigned slot) {
    if(!currentHeadWound(slot))return false;
    auto& w=headWounds[slot];
    memcpy(w.wounded,w.chest,64);
    w.chest[0xed]=0;w.wounded[0xed]=1;
    w.head[0xed]=0;w.fragment[0xed]=0;if(w.seam)w.seam[0xed]=0;
    return true;
}
static bool prepareDraw(Byte* node) {
    const auto active=(headWoundSlots|corpseSlots).to_ullong()&~1ull;
    if(!active)return true;
    const auto id=at<uint32_t>(node,0xe8);
    for(auto pending=active;pending;pending&=pending-1){
        const auto slot=static_cast<unsigned>(__builtin_ctzll(pending));
        const auto& w=headWounds[slot];
        if(headWoundSlots[slot]){
            if(Wounds::nativeDetachedNode(node,w.crushedEffect,actor(slot),w.crushedGeometry)&&currentHeadWound(slot))
                return false;
            if(node==w.chest||node==w.wounded||node==w.head||node==w.fragment||node==w.seam)
                updateHeadWound(slot);
        }
        const auto& c=corpses[slot];
        if(corpseSlots[slot]&&id<c.renderCount&&node==c.renderNodes[id].node&&heldCorpse(slot))
            memcpy(node,c.renderNodes[id].matrix.data(),64);
    }
    return true;
}
static void drawNode(Byte* node,Byte* options) {
    if(!RenderProfile::enabled){
        if(!prepareDraw(node))return;
        if(auto submitted=Wounds::prepareDraw(node)){
            originalDraw(submitted,options);
            Wounds::drawExtra(node,options,originalDraw);
        }
        return;
    }
    auto start=RenderProfile::now();if(!prepareDraw(node))return;auto submitted=Wounds::prepareDraw(node);
    auto prepared=RenderProfile::now();if(submitted)originalDraw(submitted,options);
    auto native=RenderProfile::now();if(submitted)Wounds::drawExtra(node,options,originalDraw);
    auto extra=RenderProfile::now();
    RenderProfile::record(RenderProfile::Prepare,start,prepared);
    RenderProfile::record(RenderProfile::Native,prepared,native);
    RenderProfile::record(RenderProfile::Extras,native,extra);
}
static void shadowNode(Byte* node,Byte* options) {
    if(!RenderProfile::enabled){
        if(!prepareDraw(node))return;
        if(auto submitted=Wounds::prepareDraw(node,false))originalShadow(submitted,options);
        return;
    }
    auto start=RenderProfile::now();if(!prepareDraw(node))return;auto submitted=Wounds::prepareDraw(node,false);
    auto prepared=RenderProfile::now();if(submitted)originalShadow(submitted,options);auto native=RenderProfile::now();
    RenderProfile::record(RenderProfile::ShadowPrepare,start,prepared);
    RenderProfile::record(RenderProfile::ShadowNative,prepared,native);
}

static uint32_t word(const std::vector<Byte>& b,size_t offset) {
    uint32_t v;memcpy(&v,b.data()+offset,4);return v;
}
static bool loadClip(const std::wstring& path,Clip& clip,unsigned id,unsigned bank=857) {
    const size_t header=32+4*clip.channels;
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(f==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};
    if(!GetFileSizeEx(f,&size)||size.QuadPart<static_cast<LONGLONG>(header)||size.QuadPart>1024*1024){CloseHandle(f);return false;}
    clip.bytes.resize(static_cast<size_t>(size.QuadPart));DWORD n=0;
    bool ok=ReadFile(f,clip.bytes.data(),static_cast<DWORD>(clip.bytes.size()),&n,nullptr)&&n==clip.bytes.size();
    CloseHandle(f);
    auto& b=clip.bytes;
    if(!ok || memcmp(b.data(),"SGA1",4) || word(b,4)!=1 || word(b,8)!=clip.channels || word(b,12)!=clip.frames ||
       word(b,16)!=bank || word(b,20)!=id || word(b,24)!=32 || word(b,28)!=clip.mode)return false;
    clip.root.resize(clip.frames);
    std::vector<std::array<int32_t,69>> samples(clip.frames);
    for(unsigned channel=0;channel<clip.channels;channel++) {
        const size_t field=32+4*channel;
        const uint32_t relative=word(b,field);
        if(!(relative&0x80000000))return false;
        // The converter emits positive, aligned, in-buffer displacements only.
        size_t offset=field+(relative&0x7fffffff);
        if(offset<header || offset%4 || offset+4>b.size())return false;
        bool ended=false;int32_t held=0;
        for(unsigned frame=0;frame<clip.frames;frame++) {
            if(!ended) {
                if(offset+4>b.size())return false;
                uint16_t a,c;memcpy(&a,b.data()+offset,2);memcpy(&c,b.data()+offset+2,2);
                const auto flags=a&0x0fff;
                if(flags!=0 && flags!=5)return false;
                int32_t raw=static_cast<int32_t>((a>>12)*65536u+c);
                if(raw&0x80000)raw-=0x100000;
                held=raw;
                ended=flags==0;offset+=4;
            }
            samples[frame][channel]=held;
            if(channel==0 || channel==2)clip.root[frame][channel/2]=static_cast<float>(held)/10000.0f;
        }
        if(!ended)return false;
    }
    const bool samuraiFall=bank==1237&&id==511;
    const bool clawHoldFall=(bank==1092||bank==1335)&&(id==578||id==579);
    const bool blastFall=(bank==1096&&(id==533||id==534||id==502||id==503))||
        ((bank==1092||bank==1335||bank==1264)&&(id==502||id==503));
    if((blastFall||samuraiFall||clawHoldFall)&&clip.mode==0&&clip.channels==44){
        // The source blast exports an uninterrupted ballistic fall. On a
        // supported host floor, keep that launch and stop the descent when
        // the lowest authored body target reaches the ground plane.
        constexpr unsigned verticalTargets[]{1,13,21,29,37};
        const unsigned first=clawHoldFall?ClawHoldDefeatFrame:samuraiFall?SamuraiArmBlastFrame:
            (id==502||id==503?KneeBlastBreakFrame:125);
        for(unsigned frame=first;frame<clip.frames;++frame){
            auto& pose=samples[frame];
            int32_t floor=0;
            for(unsigned channel:verticalTargets)floor=std::min(floor,pose[channel]);
            for(unsigned channel:verticalTargets)pose[channel]-=floor;
        }
    }
    // The humanoid solver consumes absolute root and hand/foot targets.
    // Move every translation target into the same in-place X/Z coordinates,
    // preserving target-minus-root exactly in integer quantized space.
    // Rebuild the private buffer so held/short tracks remain valid too.
    b.resize(header);
    for(unsigned channel=0;channel<clip.channels;channel++) {
        const size_t field=32+4*channel;
        uint32_t relative=0x80000000u|static_cast<uint32_t>(b.size()-field);
        memcpy(b.data()+field,&relative,4);
        unsigned axis=3;
        if(channel==0||channel==2)axis=channel;
        if(!clip.mode)
            for(unsigned start:{12u,20u,28u,36u})
                if(channel==start||channel==start+2)axis=channel-start;
        for(unsigned frame=0;frame<clip.frames;frame++) {
            int32_t value=samples[frame][channel];
            if(axis!=3)value-=samples[frame][axis];
            if(value< -524288||value>524287)return false;
            uint32_t raw=static_cast<uint32_t>(value)&0xfffff;
            uint16_t keys[2]={static_cast<uint16_t>((raw>>16)<<12|(frame+1==clip.frames?0:5)),
                              static_cast<uint16_t>(raw)};
            size_t offset=b.size();b.resize(offset+4);memcpy(b.data()+offset,keys,4);
        }
    }
    return true;
}

static bool playerCanStartOt() {
    auto p=actor(0);
    const auto weapon=at<uint16_t>(base,0xd63080);
    const auto loaded=[](unsigned first,unsigned last){
        return std::any_of(variants+first,variants+last+1,[](const Variant& v){return v.loaded;});
    };
    const bool available=Wounds::dragonSwordKind(weapon)||alternateSwordOtWeapon(weapon)||
        (lunarOtWeapon(weapon)&&(variants[LunarArmVariant].loaded||variants[LunarKneeVariant].loaded||
            variants[LunarArioKneeVariant].loaded||loaded(LunarHeadVariant,LunarArioHeadVariant)))||
        (weapon==DualWeapon&&(variants[DualLeftVariant].loaded||variants[DualRightVariant].loaded||
            variants[DualKneeVariant].loaded||variants[DualNeutralKneeVariant].loaded||
            variants[DualArioKneeVariant].loaded||loaded(DualHeadVariant,DualArioHeadVariant)))||
        (flailOtWeapon(weapon)&&(variants[FlailKneeVariant].loaded||variants[FlailArmVariant].loaded||
            variants[FlailHeadVariant].loaded||variants[FlailArioKneeVariant].loaded||
            loaded(FlailMechArmVariant,FlailArioHeadVariant)))||
        (enmaOtWeapon(weapon)&&(variants[DabilahroArmVariant].loaded||variants[DabilahroKneeVariant].loaded||
            variants[DabilahroHeadVariant].loaded||variants[DabilahroCatHeadVariant].loaded||
            variants[DabilahroArioKneeVariant].loaded||loaded(DabilahroMechArmVariant,DabilahroArioHeadVariant)));
    return ready&&!pair.active&&!cooldown&&humanoid(p)&&at<uint16_t>(p,0x2810)==0&&
        available&&at<uint16_t>(stats(p),0x76);
}
static constexpr float TargetRangeSquared=4.0f*4.0f;
static bool woundedGroundStep(Byte* a,float side,float forward);
static bool shallowFloorSupport(Byte* a){
    const auto cs=combat(a);
    return cs[0x2c0]&&cs[0xd83]!=1&&at<int32_t>(cs,0x2d0)<0x2aab;
}
static bool clearOtApproach(Byte* player,Byte* victim) {
    if(!worldSegment)return false;
    alignas(16) float from[4]={at<float>(player,0x8c0),at<float>(player,0x8c4)+0.55f,at<float>(player,0x8c8),1};
    alignas(16) float to[4]={at<float>(victim,0x8c0),at<float>(victim,0x8c4)+0.55f,at<float>(victim,0x8c8),1};
    alignas(16) float hit[4]={},normal[4]={};
    return worldSegment(player,from,to,hit,normal,nullptr,nullptr)!=0xff;
}
static bool validTarget(unsigned slot,bool grounded,float& distance,uint16_t entryMotion) {
    auto a=actor(slot);
    if(!finisherReceiver(a))return false;
    const auto deathAction=Wounds::otDeathAction(at<uint16_t>(a,0x2810));
    if(deathAction==0xffff)return false;
    auto s=stats(a);
    if(!s[0xde]||!at<uint16_t>(s,0x76)||!at<uint16_t>(s,0x74))return false;
    const auto variant=variantFor(slot,entryMotion);
    if(variant==NoVariant||(gallaVariant(variant)&&state(slot)[0x2691]!=1))return false;
    auto death=actionRecord(a,deathAction);
    if(!death||at<uint16_t>(death,2)!=9)return false;
    auto p=actor(0);
    float dx=at<float>(a,0x8c0)-at<float>(p,0x8c0);
    float dy=at<float>(a,0x8c4)-at<float>(p,0x8c4);
    float dz=at<float>(a,0x8c8)-at<float>(p,0x8c8);
    distance=dx*dx+dz*dz;
    if(!std::isfinite(distance)||distance>=TargetRangeSquared||!std::isfinite(dy)||fabsf(dy)>=0.9f)return false;
    if(Wounds::samuraiKind(at<uint16_t>(a,0x2810))&&!Wounds::groundedSamurai(slot))return false;
    // The native action's posture describes its stock animation. The
    // owned knee clip and actual terrain decide whether this receiver is low.
    const bool low=WoundedBehavior::hasLowKneePose(slot);
    const auto mask=Wounds::woundMask(slot);
    const bool combinedKnee=(mask&Wounds::LeftKneeWound)&&(mask&~Wounds::LeftKneeWound);
    if((grounded||combinedKnee)&&a[0x2835]!=3&&!low)return false;
    if(low&&!woundedGroundStep(a,0,0))return false;
    if(a[0x2835]==3&&!shallowFloorSupport(a))return false;
    return (distance<3.25f*3.25f&&fabsf(dy)<0.75f)||clearOtApproach(p,a);
}
static int chooseTarget(bool grounded=false,uint16_t entryMotion=461,uint64_t rejected=0) {
    if(!playerCanStartOt())return -1;
    float best=TargetRangeSquared;int found=-1;
    for(unsigned slot=1;slot<64;slot++) {
        if(rejected&(uint64_t{1}<<slot))continue;
        float distance;
        if(validTarget(slot,grounded,distance,entryMotion)&&distance<best){found=static_cast<int>(slot);best=distance;}
    }
    return found;
}
static int choosePrioritizedTarget(uint16_t motion,uint64_t rejected,bool& grounded) {
    const int target=chooseTarget(true,motion,rejected);
    grounded=target>=0;
    return grounded||motion==StockGroundStabMotion?target:chooseTarget(false,motion,rejected);
}
static bool observeHeavyIntent(Byte* p) {
    const unsigned group=combat(p)[0];
    const auto weapon=at<uint16_t>(base,0xd63080);
    if(group>=4||!playerCanStartOt()){heavyIntent={};return false;}
    auto input=base+0xc16db0+group*0x1c8;
    // The decoder maps A/B/X/Y to 0x10/20/40/80. A prior X may still
    // be held during X followed by Y. The only new face input must be Y.
    const auto edge=at<uint32_t>(input,0x10)&0xf0;
    const auto held=at<uint32_t>(input,0x08)&0xb0;
    if((held&0x30)||(edge&&edge!=0x80)){
        heavyIntent={};
        return false;
    }
    const auto now=GetTickCount64();
    const auto generation=ActorLifetime::generation(0);
    const auto model=at<uintptr_t>(p,0x26e8);
    if(edge==0x80&&held==0x80)heavyIntent={now+120,generation,model,weapon};
    if(heavyIntent.expires<=now||heavyIntent.generation!=generation||heavyIntent.model!=model||
       heavyIntent.weapon!=weapon){
        heavyIntent={};
        return false;
    }
    heavyIntent.released=held!=0x80;
    return true;
}
static bool playerActionContext(Byte* p) {
    return at<Byte*>(base,0xc18188)==p&&at<uint16_t>(base,0xc17fa4)==0;
}
static void rememberFinisherAttack(Byte* p,uint16_t selected,bool heavy,bool released) {
    finisherRequest={};
    const auto weapon=at<uint16_t>(base,0xd63080);
    if(!heavy||!playerCanStartOt()||selected==0xffff||p[0x2835]!=0||!combat(p)[0x2c0])return;
    auto def=actionRecord(p,selected);
    if(!def||at<uint16_t>(def,4)!=0)return;
    const auto motion=at<uint16_t>(def,2);
    if(alternateSwordOtWeapon(weapon)){
        if(!alternateSwordEntry(selected,def))return;
    }else if(Wounds::dragonSwordKind(weapon)){
        if(motion<400||motion>=600)return;
        const bool stab=stockGroundStabEntry(selected,def);
        if(motion==StockGroundStabMotion&&!stab)return;
        const bool knownSwordRelease=(selected==610&&motion==461)||(selected==561&&motion==550)||
            (selected==532&&motion==535);
        if(released&&!knownSwordRelease&&!stab&&!alternateSwordEntry(selected,def))return;
    }else if(!importedEntry(weapon,selected,motion,def,released))return;
    heavyIntent={};
    bool grounded=false;
    const int slot=choosePrioritizedTarget(motion,0,grounded);
    if(released&&RenderProfile::enabled){
        char line[120];
        snprintf(line,sizeof(line),"Finisher input: released Y native action=%u motion=%u target=%d",
                 selected,motion,slot);
        logMessage(line);
    }
    // The native action commit owns input consumption and transition flags.
    // Replace its animation only when its matching motion initializes.
    const auto target=slot>=0?static_cast<unsigned>(slot):0;
    finisherRequest={target,selected,motion,ActorLifetime::generation(0),
        target?ActorLifetime::generation(target):0,at<uintptr_t>(p,0x26e8),
        target?at<uintptr_t>(actor(target),0x26e8):0,GetTickCount64(),grounded,weapon,
        at<uintptr_t>(p,0x26d0)};
}
static int takeFinisherTarget(Byte* p,uint16_t motion,bool* grounded=nullptr,uint64_t* rejectedOut=nullptr) {
    const auto request=finisherRequest;
    finisherRequest={};
    if(!request.motion||!playerCanStartOt()||request.weapon!=at<uint16_t>(base,0xd63080)||
       request.action!=at<uint16_t>(p,0x2818)||request.motion!=motion||
       GetTickCount64()-request.selectedAt>250||ActorLifetime::generation(0)!=request.playerGeneration||
        at<uintptr_t>(p,0x26e8)!=request.playerModel||at<uintptr_t>(p,0x26d0)!=request.playerResource)return -1;
    uint64_t rejected=0;
    if(request.slot) {
        const auto victim=actor(request.slot);
        if(ActorLifetime::generation(request.slot)!=request.victimGeneration||
           at<uintptr_t>(victim,0x26e8)!=request.victimModel)rejected=uint64_t{1}<<request.slot;
        else {
            float distance;
            if(validTarget(request.slot,motion==StockGroundStabMotion,distance,motion)){
                if(victim[0x2835]==3||WoundedBehavior::hasLowKneePose(request.slot)){
                    if(grounded)*grounded=true;
                    return static_cast<int>(request.slot);
                }
                // Support and posture can change before the native motion begins.
                const int fallen=chooseTarget(true,motion);
                if(grounded)*grounded=fallen>=0;
                return fallen>=0?fallen:static_cast<int>(request.slot);
            }
        }
    }
    if(rejectedOut)*rejectedOut=rejected;
    bool onFloor=false;
    const int target=choosePrioritizedTarget(motion,rejected,onFloor);
    if(grounded)*grounded=onFloor;
    return target;
}
static bool playerValid() {
    auto p=actor(0);
    return humanoid(p)&&ActorLifetime::generation(0)==pair.playerGeneration&&
        at<uint16_t>(p,0x2810)==0&&p[0x288c]==pair.playerIndex&&
        at<uintptr_t>(p,0x26d0)==pair.playerResource&&at<uintptr_t>(p,0x26e8)==pair.playerModel;
}
static bool victimValid() {
    if(pair.slot==0||pair.slot>=64)return false;
    auto v=actor(pair.slot);
    return finisherReceiver(v)&&ActorLifetime::generation(pair.slot)==pair.victimGeneration&&
        at<uint16_t>(v,0x2810)==pair.victimKind&&v[0x288c]==pair.victimIndex&&
        at<uintptr_t>(v,0x26d0)==pair.victimResource&&at<uintptr_t>(v,0x26e8)==pair.victimModel;
}
static bool participantsValid() {
    const bool ownsWeapon=importedVariant(pair.variant)||
        (!grappleVariant(pair.variant)&&alternateSwordOtWeapon(pair.playerWeapon));
    const bool attackerReleased=(pair.variant==SamuraiArmPair||clawHoldRole(pair.variant)==ClawHoldBlast)&&pair.hit&&pair.victimReleased;
    return playerValid()&&(attackerReleased||victimValid())&&
        (!ownsWeapon||at<uint16_t>(base,0xd63080)==pair.playerWeapon);
}
static void capturePair(unsigned slot,unsigned variant,bool fittedReceiver=false) {
    pair=Pair{};pair.slot=slot;pair.variant=variant;pair.startedAt=GetTickCount64();
    pair.fittedReceiver=fittedReceiver;
    const auto p=actor(0),v=actor(slot);
    pair.playerIndex=p[0x288c];pair.victimIndex=v[0x288c];pair.victimKind=at<uint16_t>(v,0x2810);
    pair.victimDeathAction=Wounds::otDeathAction(pair.victimKind);
    pair.playerResource=at<uintptr_t>(p,0x26d0);pair.victimResource=at<uintptr_t>(v,0x26d0);
    pair.playerModel=at<uintptr_t>(p,0x26e8);pair.victimModel=at<uintptr_t>(v,0x26e8);
    pair.playerGeneration=ActorLifetime::generation(0);pair.victimGeneration=ActorLifetime::generation(slot);
    pair.playerWeapon=at<uint16_t>(base,0xd63080);
    if(!grappleVariant(variant)){
        pair.entryWound=Wounds::woundMask(slot);
        if(pair.entryWound==Wounds::DisarmedKneeWound||(fittedReceiver&&variants[variant].wound==16))
            pair.entryWound=Wounds::LeftKneeWound;
        else if(fittedReceiver&&(pair.entryWound&6))pair.entryWound=(pair.entryWound&4)?4:2;
    }
    pair.playerIdle=playerIdleForWeapon(pair.playerWeapon);
}
static void facePair(float dx,float dz,Pair& placement=pair) {
    const float length=std::hypot(dx,dz);
    if(!(length>0.01f)||!std::isfinite(length))return;
    dx/=length;dz/=length;
    const float rotation[16]={dz,0,-dx,0,0,1,0,0,dx,0,dz,0,0,0,0,1};
    for(unsigned k=0;k<3;k++)memcpy(placement.rotation.data()+k*64,rotation,64);
}
static bool pairedSlot(unsigned slot) {
    return pair.active&&(slot==0?!pair.playerReleased:slot==pair.slot&&!pair.victimReleased);
}
static std::array<float,3> positionOf(Byte* a);
static float kneeBlastShotVisibility(const std::array<float,3>& eye,const std::array<float,3>& focus){
    const float x=focus[0]-eye[0],z=focus[2]-eye[2];
    const float length2=x*x+z*z;
    if(!(length2>0.04f))return 1;
    float visibility=1;
    // Only a live third actor between the lens and the paired actors can
    // soften this shot. Keep the source track when the frame is unobstructed.
    for(unsigned slot=1;slot<64;++slot){
        if(slot==pair.slot)continue;
        const auto a=actor(slot);
        if(!finisherReceiver(a)||!at<uint16_t>(stats(a),0x76))continue;
        const auto p=positionOf(a);
        const float dx=p[0]-eye[0],dz=p[2]-eye[2];
        const float t=(dx*x+dz*z)/length2;
        if(t< -0.12f||t>0.88f)continue;
        const float y=eye[1]+t*(focus[1]-eye[1]);
        if(y<p[1]-0.2f||y>p[1]+2.2f)continue;
        const float distance=std::hypot(dx-t*x,dz-t*z);
        visibility=std::min(visibility,std::clamp((distance-0.85f)/0.65f,0.0f,1.0f));
    }
    return visibility;
}
static bool cameraPair(OtCamera::PairState& result) {
    const bool grapple=grappleActive();
    if(!ready||!pairedSlot(0)||!pairedSlot(pair.slot)||!participantsValid()||
       (!at<uint16_t>(stats(actor(0)),0x76)&&!(grapple&&Finisher::grapple.playerDefeated))||
       GetTickCount64()-(grapple?pair.phaseStartedAt:pair.startedAt)>(grapple?10000:4000)||
       !std::isfinite(pair.frame)||pair.frame<1)return false;
    const auto& variant=variants[pair.variant];
    const auto phase=grapplePhase(pair.variant);
    const auto sourceAction=phase==KneeBlast?1002u:
        grapple?GrappleCameraActions[phase-KneeGrabEntry]:variant.cameraAction;
    const auto binding=OtCameraTrack::bindingFor(sourceAction);
    const bool continuous=pair.variant==ArmGrabEntry||pair.variant==ArmGrabFirst||pair.variant==ArmGrabSecond;
    if(!binding||(!continuous&&pair.frame>=binding->endFrame()+1))return false;
    // A scene/reset can preserve actor addresses and resources while replacing
    // animation state. The camera owns only these two currently paired clips.
    const bool enteringNextPhase=grapple&&pair.grapplePhase>1&&Finisher::grapple.posed!=3;
    if(!enteringNextPhase&&(at<uint16_t>(state(0),0x25f6)!=variant.clips[0].script[1]||
       at<uint16_t>(state(pair.slot),0x25f6)!=variant.clips[1].script[1]))return false;
    result.stamp=pair.startedAt;result.frame=pair.frame;result.origin=pair.origin;
    result.sourceAction=binding->action;
    if(grapple)result.shotVisibility=kneeBlastShotVisibility;
    if(grapple){
        // The shared source camera captures the attacker frame at admission for
        // each phase. A later change in its actor root cannot move that shot.
        result.stamp=(uint64_t{1}<<63)|(pair.startedAt*128+pair.grapplePhase);
        result.origin=pair.grappleCameraOrigin;
        result.phaseEnd=variant.duration();
        result.continuous=continuous;
        if(continuous||pair.variant==ArmGrabFinal||pair.variant==ArmGrabEscape)
            result.grappleSequence=pair.startedAt;
    }
    std::memcpy(result.basis.data(),pair.rotation.data(),64);
    return true;
}
static void cameraCollision(Byte* view){OtCamera::collision(view,originalCameraCollision);}
static bool gameplayBloodView(){
    auto view=base+0xc5ae20;
    return view[0xb34]&&view[0xb35]==0&&view[0xb36]==1&&!view[0x9c0];
}
static uint64_t cameraPublish(uint32_t index){
    RenderProfile::Scope profile(RenderProfile::PairCamera,index==0&&pair.active);
    const auto result=OtCamera::publish(index,originalCameraPublish);
    if(index==0&&result)Ng2Blood::publishView(gameplayBloodView());
    return result;
}
static bool bloodAnchor(unsigned slot,uint64_t generation,uintptr_t model,unsigned socket,float* matrix){
    if(socket<Wounds::PartCount)return Wounds::readBleedSocket(slot,generation,model,socket,matrix);
    if(socket!=Wounds::PartCount||!slot||slot>=64||ActorLifetime::generation(slot)!=generation)return false;
    auto victim=actor(slot);
    if(!finisherReceiver(victim)||at<uintptr_t>(victim,0x26e8)!=model||!readable(reinterpret_cast<Byte*>(model),32))
        return false;
    const auto anchor=modelNode(reinterpret_cast<Byte*>(model)+16,0);
    if(!readable(anchor,64)||ActorLifetime::generation(slot)!=generation)return false;
    memcpy(matrix,anchor,64);
    return true;
}
static bool protectedActor(Byte* a) {
    return participantsValid() && ((a==actor(0)&&pairedSlot(0))||(a==actor(pair.slot)&&pairedSlot(pair.slot)));
}
static bool currentCorpse(unsigned slot) {
    if(slot>=corpses.size()||!corpseSlots[slot])return false;
    const auto& c=corpses[slot];auto a=actor(slot);
    if(ActorLifetime::generation(slot)!=c.generation||!finisherReceiver(a)||a[0x288c]!=c.index||at<uintptr_t>(a,0x26d0)!=c.resource||at<uintptr_t>(a,0x26e8)!=c.model||
       at<uint16_t>(stats(a),0x76)||at<uint16_t>(a,0x2810)!=c.kind) {
        corpseSlots.reset(slot);return false;
    }
    return true;
}
static bool heldCorpse(unsigned slot) {
    return currentCorpse(slot)&&(corpses[slot].grounded||corpses[slot].ticks<=240);
}
static bool finishedOtCorpse(unsigned slot) {
    if(slot==0||slot>=corpses.size())return false;
    const auto& c=corpses[slot];
    // Attack eligibility lasts through the native fade, independent of the
    // fallback timer for the imported pose on an unsupported floor.
    return corpseSlots[slot]&&!c.combinedCollapse&&!grappleVariant(c.variant)&&currentCorpse(slot);
}
static bool landingHeight(Byte* victim,std::array<float,3>& position,float drop=1.0f,
                          bool* occupied=nullptr);
static bool corpseLandingHeight(Byte* victim,std::array<float,3>& position,float drop,
                                bool retryOnlyWhenOccupied=false) {
    bool occupied=false;
    if(landingHeight(victim,position,drop,&occupied))return true;
    if(retryOnlyWhenOccupied&&!occupied)return false;
    // The center ray can hit another actor first. Check the corpse's
    // footprint at the handoff. Adjacent samples must agree on the floor.
    static constexpr std::array<float,2> offsets[]={{0.22f,0},{-0.22f,0},{0,0.22f},{0,-0.22f}};
    std::array<float,4> heights{};
    unsigned count=0;
    for(const auto& offset:offsets){
        auto candidate=position;
        candidate[0]+=offset[0];candidate[2]+=offset[1];
        if(landingHeight(victim,candidate,drop))heights[count++]=candidate[1];
    }
    for(unsigned i=0;i<count;i++){
        for(unsigned j=i+1;j<count;j++){
            if(std::abs(heights[i]-heights[j])<=0.15f){
                position[1]=(heights[i]+heights[j])*0.5f;
                return true;
            }
        }
    }
    return false;
}

static void captureCorpseNodes(Corpse& c) {
    if(!modelNode)return;
    auto model=reinterpret_cast<Byte*>(c.model);
    auto profile=Wounds::profileForModel(model,c.kind);
    if(!profile||profile->count>c.renderNodes.size())return;
    // After a torso cut, node 0 belongs to the detached section. Using that
    // hidden transform as support shifts the visible lower body into the floor.
    const auto torso=Wounds::partForRig(*profile,Wounds::Torso);
    const bool torsoDetached=(Wounds::woundMask(c.slot)&(1u<<torso.category))!=0;
    const unsigned anchorId=torsoDetached?torso.bodyAnchor:c.kind==33?1:0;
    if(anchorId>=profile->count)return;
    const auto trunk=modelNode(model+16,anchorId);
    if(!readable(trunk,64))return;
    const float x=at<float>(trunk,0x30)-c.position[0];
    const float z=at<float>(trunk,0x38)-c.position[2];
    const float up=std::hypot(at<float>(trunk,0x10),at<float>(trunk,0x14),at<float>(trunk,0x18));
    if(!(x*x+z*z<=16.0f&&up>0.25f))return;
    const float trunkY=at<float>(trunk,0x34);
    std::array<float,3> floor{at<float>(trunk,0x30),trunkY,at<float>(trunk,0x38)};
    const bool torsoSupport=corpseLandingHeight(actor(c.slot),floor,c.grounded?2.75f:0.65f);
    if(!c.grounded&&(!torsoSupport||floor[1]>c.position[1]+0.15f))return;
    // Keep a landed body aligned to its verified root floor when the
    // torso probe hits a ledge on a different level.
    const bool sameLevel=std::abs(floor[1]-c.position[1])<=0.15f;
    const float groundY=torsoSupport&&(!c.grounded||sameLevel)?floor[1]:c.position[1];
    const float y=trunkY-groundY;
    if(!(y>=-0.75f&&y<=2.75f))return;
    const float verticalShift=(y>=-0.35f&&y<=0.45f)?0.0f:0.22f-y;
    for(unsigned id=0;id<profile->count;id++){
        auto node=modelNode(model+16,id);
        if(!readable(node,0x1e0)||at<uint32_t>(node,0xe8)!=id)continue;
        auto& held=c.renderNodes[id];
        memcpy(held.matrix.data(),node,64);
        held.matrix[13]+=verticalShift;
        if(std::all_of(held.matrix.begin(),held.matrix.end(),[](float v){return std::isfinite(v);}))
            held.node=node;
    }
    if(c.renderNodes[anchorId].node){
        c.renderCount=profile->count;
        if(!c.grounded&&torsoSupport){
            c.position[1]=groundY;
            c.grounded=true;
        }
    }
}
static void alignCorpse(unsigned slot);
static void alignPairedModel(unsigned slot);
static void modelPose(Byte* a) {
    RenderProfile::Scope profile(RenderProfile::ModelTotal);
    const auto slot=ActorLifetime::slotOf(a);
    RenderProfile::Scope pairedProfile(RenderProfile::PairModel,pairedSlot(slot));
    const bool grounded=heldCorpse(slot)&&corpses[slot].grounded;
    // Native actor updates can rewrite the world position between the
    // authored pose pass and mesh submission. Model pose reads that position
    // when constructing rigid matrices and connector palettes.
    if(grounded)alignCorpse(slot);
    else if(pairedSlot(slot))alignPairedModel(slot);
    std::array<float,16> beforeBasis{};
    std::array<float,4> beforeLocal{};
    const bool trace=RenderProfile::enabled&&slot==0&&grappleActive();
    if(trace){memcpy(beforeBasis.data(),a,64);memcpy(beforeLocal.data(),a+0xf0,16);}
    {RenderProfile::Scope nativeProfile(RenderProfile::ModelNative);originalModelPose(a);}
    if(trace&&grappleActive()&&playerValid()){
        static unsigned phase=0,next=0;
        if(phase!=pair.grapplePhase){phase=pair.grapplePhase;next=0;}
        const float frame=at<float>(state(0),0x2680);
        if(frame>=next&&modelNode){
            next=static_cast<unsigned>(frame)+15;
            auto node=modelNode(reinterpret_cast<Byte*>(pair.playerModel)+16,0);
            if(readable(node,64)){
                char line[640];
                snprintf(line,sizeof(line),"Pair equipment trace: phase=%u frame=%.2f root=%.4f,%.4f local=%.4f,%.4f local_after=%.4f,%.4f world=%.4f,%.4f mesh=%.4f,%.4f heading_before=%.4f,%.4f heading_after=%.4f,%.4f callback=%llx",
                    pair.variant,frame,at<float>(a,0x8c0),at<float>(a,0x8c8),
                    beforeLocal[0],beforeLocal[2],at<float>(a,0xf0),at<float>(a,0xf8),
                    at<float>(a,0x950),at<float>(a,0x958),at<float>(node,0x30),at<float>(node,0x38),
                    beforeBasis[8],beforeBasis[10],at<float>(a,0x20),at<float>(a,0x28),
                    static_cast<unsigned long long>(at<uintptr_t>(a,0x26f8)-reinterpret_cast<uintptr_t>(base)));
                logMessage(line);
            }
        }
    }
    // The node matrices above are the inputs to native mesh submission. The
    // animation sampler only has joint-local results and may see last frame's nodes.
    if(heldCorpse(slot)&&corpses[slot].terminalPublished&&!corpses[slot].renderCount){
        auto& c=corpses[slot];
        captureCorpseNodes(c);
        if(c.renderCount){
            alignCorpse(slot);
            char line[112];snprintf(line,sizeof(line),"Corpse model retained: slot=%u nodes=%u floor=%.3f",
                slot,c.renderCount,c.position[1]);
            logMessage(line);
        }
    }
}
static void alignCorpse(unsigned slot) {
    auto& c=corpses[slot];auto a=actor(slot);auto cs=combat(a);
    if(!c.grounded)return;
    memcpy(a,c.rotation.data(),c.rotation.size());
    // Imported tracks are already in-place. Native root travel accumulates
    // in 940 and the pose decoder subtracts it from every absolute target.
    // A leftover charge/stagger offset otherwise shifts the entire victim
    // until fatal-action initialization clears it, producing a visible snap.
    memset(a+0x940,0,16);
    for(unsigned j=0;j<3;j++) {
        for(size_t off:{0x8c0,0x8d0,0x8e0})at<float>(a,off+j*4)=c.position[j];
        for(size_t off:{0xe10,0xed0,0xee0,0xf20,0xf70})at<float>(cs,off+j*4)=c.position[j];
    }
}
static std::array<float,3> pairedPosition(unsigned slot,unsigned sample,const Pair& placement=pair) {
    const unsigned role=slot==0?0:1;
    const auto& root=variants[placement.variant].clips[role].root[sample];
    auto position=placement.origin;
    for(unsigned j:{0u,2u}) {
        float side,forward;
        memcpy(&side,placement.rotation.data()+j*4,sizeof(side));
        memcpy(&forward,placement.rotation.data()+32+j*4,sizeof(forward));
        position[j]+=side*root[0]+forward*root[1];
    }
    if(grappleVariant(placement.variant)&&!grappleEntry(placement.variant)){
        // The actors can change sides in the struggle without turning their bodies.
        // Carry their terminal positions briefly, then follow the next authored paths.
        const float t=std::min(sample/12.0f,1.0f);
        const float carry=1-t*t*(3-2*t);
        position[0]+=carry*placement.grapplePhaseOffset[role][0];
        position[2]+=carry*placement.grapplePhaseOffset[role][1];
    }
    return position;
}

static std::array<float,2> clipRootAt(const Clip& clip,float frame) {
    const float sample=std::clamp(frame-1,0.0f,static_cast<float>(clip.frames-1));
    const auto lower=static_cast<unsigned>(sample);
    auto root=clip.root[lower];
    if(lower+1<clip.frames)
        for(unsigned j=0;j<2;j++)root[j]+=(clip.root[lower+1][j]-root[j])*(sample-lower);
    return root;
}
static std::array<float,3> pairedPositionAt(unsigned slot,float frame,const Pair& placement=pair) {
    const unsigned role=slot==0?0:1;
    const auto& clip=variants[placement.variant].clips[role];
    if(placement.grappleStopFrame[role])frame=std::min(frame,placement.grappleStopFrame[role]);
    const float sample=std::clamp(frame-1,0.0f,static_cast<float>(clip.frames-1));
    const auto lower=static_cast<unsigned>(sample);
    auto position=pairedPosition(slot,lower,placement);
    if(lower+1<clip.frames){
        const auto upper=pairedPosition(slot,lower+1,placement);
        for(unsigned j:{0u,2u})position[j]+=(upper[j]-position[j])*(sample-lower);
    }
    return position;
}
static bool landingHeight(Byte* victim,std::array<float,3>& position,float drop,bool* occupied) {
    if(!worldSegment||!std::isfinite(position[0])||!std::isfinite(position[1])||!std::isfinite(position[2]))return false;
    // Start just above the grounded entry height. A higher ledge overlapping
    // the endpoint horizontally must not pull the finishing pose upward.
    alignas(16) float from[4]={position[0],position[1]+0.15f,position[2],1.0f};
    alignas(16) float to[4]={position[0],position[1]-drop,position[2],1.0f};
    alignas(16) float hit[4]={},normal[4]={};
    // The native movement query returns 0xff for world terrain, 1..64
    // for actor support. A body under this victim is not a landing surface.
    const auto support=worldSegment(victim,from,to,hit,normal,nullptr,nullptr);
    if(occupied)*occupied=support>=1&&support<=64;
    if(support!=0xff||
       !std::isfinite(hit[1])||hit[1]<to[1]||hit[1]>from[1]||!(normal[1]>=0.5f))return false;
    position[1]=hit[1];
    return true;
}
static bool supportsFeet(Byte* victim) {
    std::array<float,3> feet{
        at<float>(victim,0x8c0),at<float>(victim,0x8c4),at<float>(victim,0x8c8)
    };
    return corpseLandingHeight(victim,feet,0.23f,true);
}
static bool woundedGroundStepWithin(Byte* a,float side,float forward,float travelLimit,Byte* basis=nullptr) {
    RenderProfile::Scope profile(RenderProfile::WoundedTerrain);
    std::array<float,3> floor{
        at<float>(a,0x8c0),at<float>(a,0x8c4),at<float>(a,0x8c8)
    };
    // Another actor can cover the origin probe during a close hit. Neighboring
    // terrain can corroborate the floor, while a clear miss remains a gap.
    if(!corpseLandingHeight(a,floor,0.23f,true))return false;
    if(side==0&&forward==0)return true;

    if(!basis)basis=a;
    const float dx=side*at<float>(basis,0)+forward*at<float>(basis,0x20);
    const float dz=side*at<float>(basis,8)+forward*at<float>(basis,0x28);
    const float length=std::hypot(dx,dz);
    if(!std::isfinite(length)||length>travelLimit)return false;
    if(length<0.00001f)return true;
    auto destination=floor;
    destination[0]+=dx;
    destination[2]+=dz;
    if(!landingHeight(a,destination,0.18f)||std::abs(destination[1]-floor[1])>0.12f)return false;

    // Keep the leading edge of the low actor clear of walls and other actors.
    constexpr float clearance=0.2f;
    alignas(16) float from[]={floor[0],floor[1]+0.22f,floor[2],1.0f};
    alignas(16) float to[]={destination[0]+dx*clearance/length,destination[1]+0.22f,
                           destination[2]+dz*clearance/length,1.0f};
    alignas(16) float hit[4]={},normal[4]={};
    return worldSegment(a,from,to,hit,normal,nullptr,nullptr)==0;
}

static bool woundedGroundStep(Byte* a,float side,float forward) {
    return woundedGroundStepWithin(a,side,forward,.15f);
}

static void advanceCombinedCollapse(Corpse& c) {
    const auto& clip=combinedClip(c.combinedFamily);
    if(!c.collapseSampled||c.collapseFrame>=clip.frames)return;
    const auto delta=at<float>(base,0xc60238);
    if(!(delta>0&&delta<=4))return;
    const auto frame=std::min(c.collapseFrame+delta,static_cast<float>(clip.frames));
    const auto previous=clipRootAt(clip,c.collapseFrame),next=clipRootAt(clip,frame);
    c.collapseFrame=frame;
    const auto a=actor(c.slot);
    const float side=next[0]-previous[0],forward=next[1]-previous[1];
    if(c.grounded&&woundedGroundStep(a,side,forward)){
        for(unsigned j:{0u,2u}){
            float basisX,basisZ;
            memcpy(&basisX,c.rotation.data()+4*j,4);
            memcpy(&basisZ,c.rotation.data()+32+4*j,4);
            c.position[j]+=side*basisX+forward*basisZ;
        }
    }
}
static float woundedTargetDirection(Byte* a,float& directionX,float& directionZ) {
    const auto p=actor(0);
    if(p[0x282a]!=0||p[0x288c]>=32||!at<uint16_t>(stats(p),0x76))return 0.0f;
    const float x=at<float>(p,0x8c0)-at<float>(a,0x8c0);
    const float z=at<float>(p,0x8c8)-at<float>(a,0x8c8);
    const float y=at<float>(p,0x8c4)-at<float>(a,0x8c4);
    const float distance=std::hypot(x,z);
    if(!(distance>0.01f&&distance<WoundedBehavior::StockKneeShurikenReach&&std::abs(y)<0.7f))return 0.0f;
    directionX=x/distance;directionZ=z/distance;
    return distance;
}

// Genin's model-less kind 3/action 197 object supplies native melee ownership.
// Only its collision input during our private pose uses the imported shape.
using ChildMode=uint64_t(*)(uint8_t,uint8_t,uint16_t);
using AttackOverlap=uint8_t(*)(uint8_t,uint8_t,Byte*,const void*,Byte*,const void*,uint8_t,
    uint8_t,uint8_t,Byte*,const void*,Byte*,const void*,uint8_t,float*,float*);
static ChildMode setWoundedChild;
using ExplicitChildMode=uint64_t(*)(uint8_t,uint8_t,uint16_t,uint16_t,float*);
using ResidentAsset=Byte*(*)(uint16_t,uint8_t,uint16_t,uint32_t,uint8_t);
static ExplicitChildMode requestIncendiaryChild;
static ResidentAsset findResidentAsset;
static constexpr uint16_t IncendiaryKind=8;
static constexpr uint8_t IncendiaryThrowMode=1;
static AttackOverlap originalAttackOverlap;
static std::array<uint32_t,30> woundedShapes{};
static std::array<uint32_t,11> clawArmShape{};
static std::array<uint32_t,8> clawLowShape{};
static bool clawLowShapeReady=false;
static std::array<uint32_t,8> enhancedClawLowShape{};
static bool enhancedClawLowShapeReady=false;
static bool clawArmShapeReady=false;
static std::array<uint32_t,8> kneeBlastShape{};
static std::array<uint32_t,9> shurikenShape{};
static constexpr uint16_t WoundedBodySlot=12, WoundedBodyAction=197;
struct WoundedProjectile {
    alignas(16) std::array<float,4> tip{},sweep{},velocity{};
    uint64_t playerGeneration=0;
    unsigned ticks=0;
    bool stopped=false;
};
struct WoundedChild {
    unsigned parent=64;
    uint64_t parentGeneration=0,childGeneration=0;
    uint8_t handle=255;
    bool consumed=false,retiring=false;
    unsigned clawKickStage=0;
    bool queryLogged=false,activeQueryLogged=false,geometryQueryLogged=false;
    WoundedBehavior::Strike contact=WoundedBehavior::Strike::None;
    WoundedProjectile projectile{};
    size_t audioCursor=0;
};
static std::array<WoundedChild,64> woundedChildren{};
enum class WoundedBodyRequestPhase : uint8_t {Empty, Waiting, Submitted};
struct PendingWoundedBody {
    uint64_t generation=0;
    WoundedBodyRequestPhase phase=WoundedBodyRequestPhase::Empty;
};
static std::array<PendingWoundedBody,64> pendingWoundedBodies{};


static bool sameWoundedChild(unsigned slot,const WoundedChild& entry){
    if(entry.parent>=64||ActorLifetime::generation(slot)!=entry.childGeneration)return false;
    const auto a=actor(slot);
    return a[0x282a]==2&&a[0x283c]==entry.parent&&a[0x282d]==entry.handle&&
        at<uint16_t>(a,0x2810)==3;
}

struct NativeWoundedCatalog {
    Byte* original=nullptr;
    size_t firstRegion=0;
    explicit operator bool() const {return original!=nullptr;}
};
static NativeWoundedCatalog nativeWoundedCatalog(){
    RenderProfile::Scope profile(RenderProfile::BodyCatalogRead,RenderProfile::intervalEnabled);
    const auto catalog=at<Byte*>(base,0xb489b0);
    if(at<uint32_t>(base,0xb489cc)==2||!catalog)return {};
    size_t bytes;
    {
        RenderProfile::Scope query(RenderProfile::BodyCatalogQuery,RenderProfile::intervalEnabled);
        bytes=NativeMemory::readableBytes(catalog);
    }
    const auto readableEntry=[&](size_t offset,size_t size){
        if(offset<=bytes&&size<=bytes-offset)return true;
        RenderProfile::Scope query(RenderProfile::BodyCatalogQuery,RenderProfile::intervalEnabled);
        return readable(catalog+offset,size);
    };
    if(!bytes||!readableEntry(0,8))return {};
    const auto table=at<uint32_t>(catalog,4);
    if(table<8||table>0x40000||!readableEntry(table,60))return {};
    const auto row=at<uint32_t>(catalog,table+14*4);
    if(row<8||row>=table||table-row<6||!readableEntry(row,6)||
       catalog[row]!=3||at<uint16_t>(catalog,row+2)!=WoundedBodyAction)return {};
    return {catalog,bytes};
}
static bool nativeWoundedBodyReady(){return static_cast<bool>(nativeWoundedCatalog());}

static bool nativeIncendiaryReady(unsigned parent){
    if(!requestIncendiaryChild||!findResidentAsset||pair.active||parent==0||parent>=64)return false;
    const auto owner=actor(parent);
    if(owner[0x282a]!=0||owner[0x288c]>=32||combat(owner)[0x660]||combat(owner)[0x6e0]||
       Wounds::woundMask(parent)!=(1u<<Wounds::partProfiles[Wounds::LeftLeg].category)||
       qualifiedWoundedActions(parent)!=&WoundedContract::EnhancedClaw)return false;
    if(at<uint32_t>(base,0xb4893c)==2||at<uint32_t>(base,0xb4899c)==2||
       at<uint32_t>(base,0xb489cc)==2||at<uint32_t>(base,0xdf62c0)<=IncendiaryKind)return false;
    const auto dependencies=at<Byte*>(base,0xb48920);
    // The native asset lookup dereferences this catalog before it can report
    // an unavailable asset. Both original catalog revisions use these rows.
    constexpr uint16_t authoredDependencies[]{2178,1386,5239,65535,2888};
    if(!readable(dependencies,0x7125)||at<uint32_t>(dependencies,0)!=0x60||
       at<uint32_t>(dependencies,0x70)!=0x70e0||
       at<uint32_t>(dependencies,0x7120)!=0x58a8||dependencies[0x7124]!=1||
       memcmp(dependencies+0x58a8,authoredDependencies,sizeof(authoredDependencies)))return false;
    const auto items=at<Byte*>(base,0xb48980);
    const auto actions=at<Byte*>(base,0xb489b0);
    // Exact resident catalogs 3216/3217 and their kind8, mode1/action7 records.
    if(!readable(items,0x7c10)||at<uint32_t>(items,4*IncendiaryKind)!=0x7c00||items[0x7c08]!=1||
       !readable(actions,0x3720)||at<uint32_t>(actions,0)!=8||at<uint32_t>(actions,12)!=0x3714||
       at<uint32_t>(actions,0x3714)!=0x88||at<uint32_t>(actions,0x3718)!=0x1b9a)return false;
    constexpr Byte modeRow[]{1,0,7,0,0,0};
    constexpr Byte actionRow[]{1,0,0,0,1,0,0,1,0,0};
    if(memcmp(actions+0x1ba0,modeRow,sizeof(modeRow))||memcmp(actions+0xce,actionRow,sizeof(actionRow)))return false;
    // Native kind lookup may recycle a matching child. Wait for its normal
    // sticky fuse and retirement before allowing another from this parent.
    for(unsigned slot=0;slot<64;++slot){
        const auto child=actor(slot);
        if(child[0x282a]==2&&child[0x283c]==parent&&at<uint16_t>(child,0x2810)==IncendiaryKind)
            return false;
    }
    const auto asset=findResidentAsset(0xffff,2,IncendiaryKind,0,0);
    if(!readable(asset,0x1c))return false;
    // The resident asset is a package. Follow the same raw item locator
    // as the native cache before allowing allocation of the projectile.
    const auto directory=at<uint32_t>(asset,0x18);
    if(directory<0x1c||directory>0x40000||!readable(asset+directory,8))return false;
    const auto offset=at<uint32_t>(asset+directory,4);
    if(offset<0x1c||offset>0x80000)return false;
    const auto item=asset+offset;
    if(!readable(item,16)||memcmp(item,"itm_dat2",8)||at<uint32_t>(item,12)!=2432)return false;
    // Require the resident projectile model as well as its item parameters.
    return findResidentAsset(0xffff,2,IncendiaryKind,0,1)!=nullptr;
}

static void launchClawIncendiary(unsigned parent){
    // The stock command supplies no external transform for actor-owned
    // children. Native item code owns collision, fuse, damage and cleanup.
    requestIncendiaryChild(static_cast<uint8_t>(parent),IncendiaryThrowMode,IncendiaryKind,0,nullptr);
}

#include "fiend_wounded.inl"

static bool authoredWoundedParentKind(unsigned kind){
    return kind==68||kind==83||kind==17||kind==22||kind==95||kind==23||
        fiendFamily(static_cast<uint16_t>(kind))!=FiendFamily::None;
}
static bool woundedBodyParent(unsigned parent){
    if(stockSwordNinja(parent)||fiendContactOwner(parent))return true;
    const auto contract=qualifiedWoundedActions(parent);
    if(contract==&WoundedContract::Sai){
        const auto wound=Wounds::woundMask(parent);
        return saiGrapplesLoaded()&&(wound==16||wound==18);
    }
    return clawArmShapeReady&&(contract==&WoundedContract::Claw||contract==&WoundedContract::EnhancedClaw);
}
using ChildBindingLookup=uint64_t(*)(Byte**,int16_t,uint16_t);
static ChildBindingLookup originalChildBindingLookup=nullptr;
struct BodyBindingRequest {unsigned parent=64;uint64_t generation=0;unsigned child=64;uint64_t childGeneration=0;};
using ChildBindingInitialize=void(*)(uint8_t,uint16_t);
static ChildBindingInitialize originalChildBindingInitialize=nullptr;
static thread_local BodyBindingRequest bodyBindingRequest{};
static uint64_t woundedBodyBinding(Byte** cursor,int16_t action,uint16_t parent){
    const auto start=cursor?*cursor:nullptr;
    uint64_t result;
    {
        RenderProfile::Scope profile(RenderProfile::BodyBindingNative,RenderProfile::intervalEnabled&&
            action==WoundedBodyAction&&bodyBindingRequest.parent==parent);
        result=originalChildBindingLookup(cursor,action,parent);
    }
    if(result||!cursor||!start||action!=WoundedBodyAction||parent>=64||
       bodyBindingRequest.parent!=parent||bodyBindingRequest.generation!=ActorLifetime::generation(parent)||
       !woundedBodyParent(parent))return result;
    if(bodyBindingRequest.child<64){
        const auto slot=bodyBindingRequest.child;const auto& owned=woundedChildren[slot];
        if(owned.parent!=parent||owned.parentGeneration!=bodyBindingRequest.generation||owned.retiring||
           owned.childGeneration!=bodyBindingRequest.childGeneration||!sameWoundedChild(slot,owned))return result;
    }
    const auto kind=at<uint16_t>(actor(parent),0x2810);
    if(!authoredWoundedParentKind(kind))return result;
    // This is a new mod binding for the existing native body-attack object.
    // Copy no state from another actor: parent identity, constructor capacity,
    // resource readiness, ownership and real collision stay with the engine.
    // The original2181 list must contain the exact unmodified Genin row.
    static constexpr std::array<Byte,36> originalRow{197,0,14,0,0,255};
    RenderProfile::Scope profile(RenderProfile::BodyBinding);
    static const auto parentRows=[](){
        std::array<std::array<Byte,72>,136> rows{};
        for(unsigned i=0;i<rows.size();++i){rows[i][0]=197;rows[i][2]=static_cast<Byte>(i);rows[i][5]=255;}
        return rows;
    }();
    const auto first=reinterpret_cast<uintptr_t>(start),last=reinterpret_cast<uintptr_t>(*cursor);
    // The native lookup advanced across a contiguous table. Validate the
    // whole span before reading it. A per-row VirtualQuery puts repeated
    // kernel calls directly on the contact frame.
    const auto span=last-first;
    if(last<=first||span>4096*36||span%36||!readable(start,span))return result;
    // Most callbacks see the same stock binding layout. Recheck the last
    // successful offset against this call's readable span and exact bytes.
    // Catalog replacement, relocation or removal still takes the full scan.
    static thread_local size_t sourceOffset=0;
    if(sourceOffset>=span||memcmp(start+sourceOffset,originalRow.data(),originalRow.size())){
        size_t offset=0;
        while(offset<span&&memcmp(start+offset,originalRow.data(),originalRow.size()))offset+=originalRow.size();
        if(offset==span)return result;
        sourceOffset=offset;
    }
    if(reinterpret_cast<uintptr_t>(*cursor)!=last)return result;
    *cursor=const_cast<Byte*>(parentRows[kind].data());
    return 1;
}

static void initializeOwnedBodyBinding(uint8_t slot,uint16_t action){
    const auto prior=bodyBindingRequest;
    if(slot>0&&slot<64){
        const auto& owned=woundedChildren[slot];
        if(owned.parent>0&&owned.parent<64&&!owned.retiring&&sameWoundedChild(slot,owned)&&
           owned.parentGeneration==ActorLifetime::generation(owned.parent)&&
           at<uint16_t>(actor(slot),0x2818)==WoundedBodyAction&&(action==0||action==WoundedBodyAction)){
            // Native5b43c0 resolves attachment data again on first child update.
            // Keep the authored binding scoped to this actual owned object,
            // not every action197 request made for the same parent.
            bodyBindingRequest={owned.parent,owned.parentGeneration,slot,owned.childGeneration};
        }
    }
    originalChildBindingInitialize(slot,action);
    bodyBindingRequest=prior;
}

static const Byte* authoredBodyCatalog(unsigned kind,const Byte* original,size_t firstRegion=0){
    constexpr unsigned KindCount=136,RouteBytes=32*6;
    struct CatalogDefinition { unsigned table,size; uint32_t hash; };
    static constexpr CatalogDefinition definitions[]{
        {16212,16756,0x6132f11bu}, // Original3217, Ninja Trials and story.
        {17376,17920,0xdf514c7fu}, // Original6348, Speed Master Survival.
    };
    if(kind>=KindCount||!authoredWoundedParentKind(kind)||!original)return nullptr;
    const auto bytes=firstRegion?firstRegion:NativeMemory::readableBytes(original);
    if(!bytes||(bytes<8&&!readable(original,8)))return nullptr;
    const auto Table=at<uint32_t>(const_cast<Byte*>(original),4);
    const auto definition=std::find_if(std::begin(definitions),std::end(definitions),
        [Table](const CatalogDefinition& data){return data.table==Table;});
    if(definition==std::end(definitions)||
       (bytes<definition->size&&!readable(original,definition->size)))return nullptr;
    const auto Size=definition->size;
    struct AuthoredCatalogs {
        std::vector<Byte> source;
        std::array<std::vector<Byte>,KindCount> routes;
    };
    static std::array<AuthoredCatalogs,std::size(definitions)> catalogs;
    auto& revision=catalogs[definition-std::begin(definitions)];
    {
        RenderProfile::Scope profile(RenderProfile::BodyCatalogBytes,RenderProfile::intervalEnabled);
        if(revision.source.empty()){
            uint32_t hash=2166136261u;
            for(unsigned i=0;i<Size;++i)hash=(hash^original[i])*16777619u;
            if(hash!=definition->hash)return nullptr;
            revision.source.assign(original,original+Size);
        }else if(memcmp(revision.source.data(),original,Size))return nullptr;
    }
    const auto originalRoute=at<uint32_t>(const_cast<Byte*>(original),Table+kind*4);
    if(originalRoute&&(originalRoute<8||originalRoute>Table-RouteBytes))return nullptr;
    auto& catalog=revision.routes[kind];
    if(catalog.empty()){
        catalog.resize(Size+RouteBytes);
        memcpy(catalog.data(),original,Table);
        if(originalRoute)memcpy(catalog.data()+Table,original+originalRoute,RouteBytes);
        else memset(catalog.data()+Table,0,RouteBytes);
        catalog[Table]=3;at<uint16_t>(catalog.data(),Table+2)=WoundedBodyAction;
        memcpy(catalog.data()+Table+RouteBytes,original+Table,Size-Table);
        at<uint32_t>(catalog.data(),4)=Table+RouteBytes;
        at<uint32_t>(catalog.data(),Table+RouteBytes+kind*4)=Table;
    }
    return catalog.data();
}
static uint64_t requestWoundedBody(unsigned parent,uint8_t mode){
    const auto dispatch=[parent,mode]{
        RenderProfile::Scope profile(RenderProfile::BodyNativeDispatch);
        return setWoundedChild(static_cast<uint8_t>(parent),mode,WoundedBodySlot);
    };
    const auto kind=at<uint16_t>(actor(parent),0x2810);
    const bool needsAuthoredRoute=authoredWoundedParentKind(kind);
    if(needsAuthoredRoute){
        RenderProfile::Scope profile(RenderProfile::BodyOwnerCheck,RenderProfile::intervalEnabled);
        if(!woundedBodyParent(parent))return 0xffffffffu;
    }
    auto& table=at<Byte*>(base,0xb489b0);
    Byte* original;
    const Byte* authored=nullptr;
    {
        RenderProfile::Scope profile(RenderProfile::BodyCatalog,RenderProfile::intervalEnabled);
        const auto catalog=nativeWoundedCatalog();
        if(!catalog||!setWoundedChild)return 0xffffffffu;
        original=catalog.original;
        // Use the same readable span for the exact authored checks inside
        // this synchronous native request.
        if(needsAuthoredRoute)authored=authoredBodyCatalog(kind,original,catalog.firstRegion);
        if(needsAuthoredRoute&&(!authored||table!=original||at<uint32_t>(base,0xb489cc)==2))
            return 0xffffffffu;
    }
    if(!needsAuthoredRoute)return dispatch();
    // Register the new parent route as private mod data only for this native
    // request. Every existing route is byte-identical. Native availability,
    // allocation, owned-child reuse, binding and retirement still execute.
    table=const_cast<Byte*>(authored);
    const auto result=dispatch();
    if(table==authored)table=original; // Never clobber a native resource reload.
    return result;
}

static bool createWoundedStrike(unsigned parent){
    if(pair.active)return false;
    RenderProfile::Scope profile(RenderProfile::WoundedSpawn);
    for(unsigned i=1;i<64;i++){
        const auto a=actor(i);
        if(a[0x282a]==2&&a[0x283c]==parent&&at<uint16_t>(a,0x2810)==3&&
           at<uint16_t>(a,0x2818)==WoundedBodyAction)return false;
    }
    const auto stamp=ActorLifetime::generation(parent);
    const auto priorBindingRequest=bodyBindingRequest;
    bodyBindingRequest={parent,stamp};
    const auto handle=requestWoundedBody(parent,1);
    bodyBindingRequest=priorBindingRequest;
    if(handle>=255){
        static bool reported=false;
        if(!reported){
            logMessage("Wounded attack waiting: native body-attack object could not be created.");
            reported=true;
        }
        return false;
    }
    for(unsigned i=1;i<64;i++){
        WoundedChild entry{};
        entry.parent=parent;entry.parentGeneration=stamp;entry.childGeneration=ActorLifetime::generation(i);
        entry.handle=static_cast<uint8_t>(handle);
        if(sameWoundedChild(i,entry)){
            woundedChildren[i]=entry;
            static std::array<uint64_t,64> reported{};
            if(reported[parent]!=stamp){
                reported[parent]=stamp;
                char line[160];snprintf(line,sizeof(line),"Wounded native body created: parent=%u kind=%u child=%u handle=%u child_action=%u.",
                    parent,at<uint16_t>(actor(parent),0x2810),i,entry.handle,at<uint16_t>(actor(i),0x2818));logMessage(line);
            }
            return at<uint16_t>(actor(i),0x2818)==WoundedBodyAction;
        }
    }
    return false;
}


static bool startWoundedStrike(unsigned parent){
    RenderProfile::Scope scope(RenderProfile::BodyAdmission,RenderProfile::intervalEnabled);
    if(parent==0||parent>=64||pair.active)return false;
    for(unsigned i=1;i<64;++i){
        const auto child=actor(i);
        if(child[0x282a]==2&&child[0x283c]==parent&&at<uint16_t>(child,0x2810)==3&&
           at<uint16_t>(child,0x2818)==WoundedBodyAction)return false;
    }
    if(!nativeWoundedBodyReady()||!woundedBodyParent(parent))return false;
    pendingWoundedBodies[parent]={ActorLifetime::generation(parent),WoundedBodyRequestPhase::Waiting};
    return true;
}
static bool ownsWoundedStrike(unsigned parent){
    if(parent>=64||pair.active)return false;
    const auto generation=ActorLifetime::generation(parent);
    for(unsigned slot=1;slot<64;++slot){
        const auto& entry=woundedChildren[slot];
        if(!entry.retiring&&entry.parent==parent&&entry.parentGeneration==generation&&
           sameWoundedChild(slot,entry)&&at<uint16_t>(actor(slot),0x2818)==WoundedBodyAction)return true;
    }
    return false;
}
static void advanceWoundedBodyRequests(){
    for(unsigned parent=1;parent<64;++parent){
        auto& pending=pendingWoundedBodies[parent];
        if(pending.phase==WoundedBodyRequestPhase::Empty)continue;
        if(pending.generation!=ActorLifetime::generation(parent)||
           (!WoundedBehavior::strikeInProgress(parent)&&!fiendStrikePending(parent))){
            pending={};continue;
        }
        // Original1096/688 creates its contact child at39, not at pose startup.
        // Other imported strikes likewise own their precise source contact window.
        // Allocate once on that window; native refusal stays a missed request.
        if(pending.phase==WoundedBodyRequestPhase::Waiting&&(WoundedBehavior::activeStrike(parent)!=WoundedBehavior::Strike::None||
           fiendStrikePrepared(parent)||WoundedBehavior::clawKickStage(parent))){
            pending.phase=WoundedBodyRequestPhase::Submitted;
            createWoundedStrike(parent);
        }
    }
}

static void stopWoundedKatana(unsigned parent){
    if(setWoundedChild&&Wounds::ownedNinjaKatana(parent)<64)
        setWoundedChild(static_cast<uint8_t>(parent),0,0);
}

static void retireWoundedChildren(){
    if(!setWoundedChild)return;
    for(unsigned i=1;i<64;i++){
        auto& entry=woundedChildren[i];
        if(entry.parent>=64)continue;
        if(!sameWoundedChild(i,entry)){
            entry={};
            continue;
        }
        if(entry.retiring||ActorLifetime::generation(entry.parent)!=entry.parentGeneration)continue;
        if(entry.projectile.ticks&&!entry.consumed)continue;
        if(!entry.projectile.ticks&&!pair.active&&
           (WoundedBehavior::strikeInProgress(entry.parent)||fiendStrikePending(entry.parent)))continue;
        // The native stop finds its object by parent and action. Our handle,
        // generation and owner still match before asking it to retire.
        RenderProfile::Scope profile(RenderProfile::BodyRetire);
        entry.retiring=requestWoundedBody(entry.parent,4)==entry.handle;
    }
}

static bool woundedAttackAnchor(Byte* parent,Byte* child,unsigned bone,bool hand,std::array<float,16>& local,
                                 std::array<float,4>& world){
    const auto parentBasis=reinterpret_cast<const float*>(parent);
    const auto childBasis=reinterpret_cast<const float*>(child);
    const auto joint=reinterpret_cast<const float*>(parent+(3+bone)*64);
    const auto parentPosition=reinterpret_cast<const float*>(parent+0x8c0);
    const auto childPosition=reinterpret_cast<const float*>(child+0x8c0);
    // Attachment 43 on the source hand child has zero Euler angles.
    constexpr float handOffset[]{0.071f,0,0.0245f};
    float basis[3][3]{};
    for(unsigned row=0;row<3;row++)
        for(unsigned x=0;x<3;x++)
            for(unsigned k=0;k<3;k++)basis[row][x]+=joint[row*4+k]*parentBasis[k*4+x];
    for(unsigned x=0;x<3;x++){
        world[x]=parentPosition[x];
        for(unsigned k=0;k<3;k++)
            world[x]+=joint[12+k]*parentBasis[k*4+x]+(hand?handOffset[k]*basis[k][x]:0);
    }
    world[3]=1;
    for(unsigned row=0;row<3;row++){
        float length=0;
        for(unsigned x=0;x<3;x++){
            length+=childBasis[row*4+x]*childBasis[row*4+x];
            local[12+row]+=(world[x]-childPosition[x])*childBasis[row*4+x];
            for(unsigned k=0;k<3;k++)local[k*4+row]+=basis[k][x]*childBasis[row*4+x];
        }
        if(!(length>0.9f&&length<1.1f)||!(std::abs(world[row]-parentPosition[row])<4))return false;
    }
    local[15]=1;
    return std::all_of(local.begin(),local.end(),[](float value){return std::isfinite(value);});
}

static void advanceWoundedProjectiles(){
    if(!setWoundedChild)return;
    for(unsigned slot=1;slot<64;++slot){
        auto& entry=woundedChildren[slot];
        if(!sameWoundedChild(slot,entry)||entry.consumed||entry.retiring||
           ActorLifetime::generation(entry.parent)!=entry.parentGeneration)continue;
        auto parent=actor(entry.parent),child=actor(slot);
        auto& shot=entry.projectile;
        if(!shot.ticks){
            if(pair.active||at<uint16_t>(child,0x2818)!=WoundedBodyAction||
               Wounds::ownedNinjaKatana(entry.parent)>=64)continue;
            const float frame=WoundedBehavior::stockKneeShurikenFrame(entry.parent);
            if(!(frame>=25&&frame<29))continue;
            OtAudio::advance(1000,1,frame,0,entry.audioCursor);
            if(!child[0x2838]||frame<26)continue;
            alignas(16) std::array<float,16> attachment{};
            if(!woundedAttackAnchor(parent,child,5,false,attachment,shot.tip))continue;
            const auto x=at<float>(parent,0x20),z=at<float>(parent,0x28);
            const float length=std::hypot(x,z);
            if(!(length>0.5f&&length<1.5f))continue;
            constexpr float speed=0.59996986f;
            shot.velocity={speed*x/length,0.00599970f,speed*z/length,0};
            shot.playerGeneration=ActorLifetime::generation(0);
            shot.ticks=1;
            char line[104];snprintf(line,sizeof(line),"Stock knee shuriken launched: parent=%u child=%u source frame 26.",entry.parent,slot);
            logMessage(line);
            continue;
        }
        if(shot.stopped||shot.ticks>=85||ActorLifetime::generation(0)!=shot.playerGeneration){
            entry.consumed=true;
            continue;
        }
        alignas(16) auto next=shot.tip;
        for(unsigned axis=0;axis<3;++axis)next[axis]+=shot.velocity[axis];
        alignas(16) std::array<float,4> surface{},normal{};
        shot.stopped=worldSegment(parent,shot.tip.data(),next.data(),surface.data(),normal.data(),nullptr,nullptr)==0xff;
        if(shot.stopped){
            float distanceSquared=0;
            for(unsigned axis=0;axis<3;++axis){
                const float d=surface[axis]-shot.tip[axis];
                distanceSquared+=d*d;
            }
            if(!(distanceSquared<=0.601f*0.601f)){entry.consumed=true;continue;}
            std::copy_n(surface.begin(),3,next.begin());
        }
        for(unsigned axis=0;axis<3;++axis)shot.sweep[axis]=next[axis]-shot.tip[axis];
        shot.tip=next;
        ++shot.ticks;
    }
}

static void appendWoundedProjectileViews(Ng2Blood::PropScene& views){
    const auto generation=ActorLifetime::generation(0);
    for(unsigned slot=1;slot<64&&views.count<views.objects.size();++slot){
        const auto& entry=woundedChildren[slot];
        const auto& shot=entry.projectile;
        if(!shot.ticks||entry.consumed||entry.retiring||shot.playerGeneration!=generation||
           !sameWoundedChild(slot,entry))continue;
        const float theta=static_cast<float>(shot.ticks-1)*0.52359878f;
        const float c=std::cos(theta),s=std::sin(theta);
        views.objects[views.count++]={Ng2Blood::Shuriken,
            {c,0,-s,0,0,1,0,0,s,0,c,0,shot.tip[0],shot.tip[1],shot.tip[2],1}};
    }
}

static uint8_t woundedAttackOverlap(uint8_t group,uint8_t slot,Byte* source,const void* directory,Byte* node,
    const void* shapes,uint8_t count,uint8_t targetGroup,uint8_t targetSlot,Byte* target,const void* targetDirectory,
    Byte* targetNode,const void* targetShapes,uint8_t targetCount,float* point,float* normal){
    auto pass=[&](const void* geometry,uint8_t size){
        return originalAttackOverlap(group,slot,source,directory,node,geometry,size,targetGroup,targetSlot,
            target,targetDirectory,targetNode,targetShapes,targetCount,point,normal);
    };
    if(group==2&&targetGroup==3&&targetSlot<corpses.size()&&target==actor(targetSlot)&&
       finishedOtCorpse(targetSlot))return 0;
    if(group==2&&((source&&Wounds::blocksWeapon(source))||
       (targetGroup==3&&target&&Wounds::blocksWeapon(target))))return 0;
    if(group!=2||slot>=64||source!=actor(slot)||!sameWoundedChild(slot,woundedChildren[slot]))
        return pass(shapes,count);
    RenderProfile::Scope profile(RenderProfile::WoundedContact);
    auto& entry=woundedChildren[slot];
    const auto activeContact=WoundedBehavior::activeStrike(entry.parent);
    if(!entry.queryLogged||(activeContact!=WoundedBehavior::Strike::None&&!entry.activeQueryLogged)){
        entry.queryLogged=true;entry.activeQueryLogged=activeContact!=WoundedBehavior::Strike::None;
        char line[256];snprintf(line,sizeof(line),"Wounded native overlap query: parent=%u child=%u target_group=%u target=%u action=%u enabled=%u source_contact=%u frame=%.2f source_count=%u target_count=%u.",
            entry.parent,slot,targetGroup,targetSlot,at<uint16_t>(source,0x2818),source[0x2838],unsigned(activeContact),
            at<float>(state(entry.parent),0x2680),count,targetCount);logMessage(line);
    }
    if(pair.active||targetGroup!=3||targetSlot!=0||target!=actor(0)||entry.retiring||
       ActorLifetime::generation(entry.parent)!=entry.parentGeneration||
       at<uint16_t>(source,0x2818)!=WoundedBodyAction||!source[0x2838]||!targetShapes||!targetCount)return 0;
    const auto kickStage=WoundedBehavior::clawKickStage(entry.parent);
    if(kickStage&&entry.clawKickStage!=kickStage){
        entry.clawKickStage=kickStage;
        entry.consumed=false;
    }
    if(entry.consumed)return 0;
    const auto& shot=entry.projectile;
    if(shot.ticks){
        if(shot.ticks<2||shot.playerGeneration!=ActorLifetime::generation(0))return 0;
        // The host's real projectile query sweeps current origin minus
        // the movement delta. Supply only the trajectory of this owned child.
        std::array<float,4> nativePosition{},nativeDelta{};
        std::memcpy(nativePosition.data(),source+0x8c0,16);
        std::memcpy(nativeDelta.data(),source+0x8f0,16);
        std::memcpy(source+0x8c0,shot.tip.data(),16);
        std::memcpy(source+0x8f0,shot.sweep.data(),16);
        const auto hit=pass(shurikenShape.data(),1);
        if(!sameWoundedChild(slot,entry))return 0;
        std::memcpy(source+0x8c0,nativePosition.data(),16);
        std::memcpy(source+0x8f0,nativeDelta.data(),16);
        entry.consumed=hit!=0;
        if(hit)entry.contact=WoundedBehavior::Strike::Shuriken;
        return hit;
    }
    const auto anchoredContact=[&](unsigned bone,const void* shape,const EquipmentTransform* equipment=nullptr)->uint8_t{
        alignas(16) std::array<float,16> local{};
        alignas(16) std::array<float,4> origin{},hitPoint{},surface{};
        const auto parent=actor(entry.parent);
        if(equipment){
            const auto basis=reinterpret_cast<const float*>(source);
            const auto position=reinterpret_cast<const float*>(source+0x8c0);
            for(unsigned i=0;i<3;++i){
                origin[i]=(*equipment)[12+i];
                float norm=0;
                for(unsigned axis=0;axis<3;++axis){
                    const float component=basis[i*4+axis];
                    norm+=component*component;
                    local[12+i]+=((*equipment)[12+axis]-position[axis])*component;
                    for(unsigned row=0;row<3;++row)local[4*row+i]+=(*equipment)[4*row+axis]*component;
                }
                if(!(norm>.9f&&norm<1.1f))return 0;
            }
            origin[3]=local[15]=1;
            if(!std::all_of(local.begin(),local.end(),[](float v){return std::isfinite(v);}))return 0;
        }else if(!woundedAttackAnchor(parent,source,bone,false,local,origin))return 0;
        alignas(16) float end[]={at<float>(target,0x8c0),at<float>(target,0x8c4)+.6f,at<float>(target,0x8c8),1};
        if(worldSegment(parent,origin.data(),end,hitPoint.data(),surface.data(),nullptr,nullptr)==0xff)return 0;
        auto joint=source+0xc0;
        std::array<Byte,64> previous{};
        memcpy(previous.data(),joint,previous.size());
        memcpy(joint,local.data(),previous.size());
        const auto hit=pass(shape,1);
        if(!sameWoundedChild(slot,entry))return 0;
        memcpy(joint,previous.data(),previous.size());
        entry.consumed=hit!=0;
        return hit;
    };
    if(activeContact==WoundedBehavior::Strike::ClawKick&&kickStage){
        // PC 1089, selectors 3/4. The standard claw publishes a 0.5
        // radius sphere on its matching right/left foot. Route through the
        // same native hit query as every other owned body attack.
        static constexpr std::array<uint32_t,8> foot{0x91000001,0,0,0xbdcccccd,0x3dcccccd,
            0x3f000000,0x3f000000,0};
        return anchoredContact(kickStage==2?3:9,foot.data());
    }
    if(const auto contact=fiendContact(entry.parent)){
        struct Shape {
            uint32_t type,node;
            std::array<float,3> start,end;
            float radiusA,radiusB;
            uint32_t endOfShape;
        };
        struct Sphere {
            uint32_t type,node;
            std::array<float,3> center;
            float radiusA,radiusB;
            uint32_t endOfShape;
        };
        const bool arioch=contact==&fiendMoves[AriochGrab].contact;
        const bool ariochOpener=contact==&fiendMoves[AriochArmA].contact;
        const bool ariochFollow=contact==&fiendMoves[AriochArmB].contact;
        const float frame=at<float>(state(entry.parent),0x2680);
        auto collision=*contact;
        if(arioch)collision=ariochGrabShape(frame);
        else if(ariochOpener||ariochFollow)collision=ariochHipShape(ariochFollow,frame);
        EquipmentTransform gear{};
        const auto owner=fiendActor(entry.parent);
        if(!owner)return 0;
        const bool shoulder=shoulderMotion(owner->active);
        const bool saw=ariochSawMotion(owner->active);
        if(shoulder){
            if(!mechShoulderTransform(entry.parent,collision.bone-21,*owner,gear))return 0;
            collision.radius*=mechShoulderScale;
            for(auto* end:{&collision.a,&collision.b})for(auto& value:*end)value*=mechShoulderScale;
        }
        if(saw&&!worldEquipmentJoint(actor(entry.parent),collision.bone,gear))return 0;
        const Shape shape{0x91000002,0,collision.a,collision.b,collision.radius,collision.radius,0};
        const Sphere sphere{0x91000001,0,collision.a,collision.radius,collision.radius,0};
        const auto hit=anchoredContact(collision.bone,collision.sphere?static_cast<const void*>(&sphere):&shape,
                                       shoulder||saw?&gear:nullptr);
        if(hit){
            if(contact==&fiendMoves[SamuraiCloseGrab].contact)entry.contact=WoundedBehavior::Strike::SamuraiClose;
            else if(arioch)entry.contact=WoundedBehavior::Strike::AriochGrab;
            char line[132];
            snprintf(line,sizeof(line),"Wounded fiend native contact: parent=%u child=%u frame=%.2f.",
                entry.parent,slot,at<float>(state(entry.parent),0x2680));
            logMessage(line);
        }
        return hit;
    }
    const auto strike=WoundedBehavior::activeStrike(entry.parent);
    if(strike==WoundedBehavior::Strike::None||strike==WoundedBehavior::Strike::Shuriken)return 0;

    if(strike==WoundedBehavior::Strike::Claw){
        if(!clawArmShapeReady||!woundedBodyParent(entry.parent))return 0;
        // Original1089 selector5 is a root-bound box (255 -> host32). The exact
        // native owned child197 is attached to its actual parent's root by
        // the qualified binding; do not substitute Brown Ninja's hand bone5.
        const auto hit=pass(clawArmShape.data(),1);
        entry.consumed=hit!=0;
        entry.contact=entry.consumed?strike:WoundedBehavior::Strike::None;
        if(!entry.geometryQueryLogged){
            char line[192];snprintf(line,sizeof(line),"Claw wounded source contact: parent=%u child=%u hit=%u source_frame=%.2f selector=5 root_box=1.",
                entry.parent,slot,unsigned(hit),at<float>(state(entry.parent),0x2680));logMessage(line);
            entry.geometryQueryLogged=true;
        }
        return hit;
    }

    const bool hand=strike==WoundedBehavior::Strike::Hand;
    alignas(16) std::array<float,16> local{};
    alignas(16) std::array<float,4> origin{};
    const auto parent=actor(entry.parent);
    const bool clawLow=strike==WoundedBehavior::Strike::ClawLowBlast||strike==WoundedBehavior::Strike::ClawLowHold;
    if(clawLow){
        const bool enhanced=qualifiedWoundedActions(entry.parent)==&WoundedContract::EnhancedClaw;
        if(enhanced?!enhancedClawLowShapeReady:!clawLowShapeReady)return 0;
        const auto& shape=enhanced?enhancedClawLowShape:clawLowShape;
        const auto hit=anchoredContact(5,shape.data());
        if(hit)entry.contact=strike;
        return hit;
    }
    const bool blast=strike==WoundedBehavior::Strike::Blast;
    if(!woundedAttackAnchor(parent,source,hand||blast?5:1,hand,local,origin))return 0;
    alignas(16) float end[]={at<float>(target,0x8c0),at<float>(target,0x8c4)+0.6f,
                             at<float>(target,0x8c8),1};
    alignas(16) float impact[4]{},surface[4]{};
    const auto obstructed=worldSegment(parent,origin.data(),end,impact,surface,nullptr,nullptr)==0xff;
    if(obstructed){
        if(!entry.geometryQueryLogged){logMessage("Wounded source contact query: native world segment obstructed.");entry.geometryQueryLogged=true;}return 0;
    }

    // The unrendered child's node 0 is local to its own root. Restore the
    // native node immediately after the call; contact records keep the child.
    auto joint=source+0xc0;
    std::array<Byte,64> saved{};
    memcpy(saved.data(),joint,saved.size());
    memcpy(joint,local.data(),saved.size());
    const auto hit=pass(blast?kneeBlastShape.data():
                        woundedShapes.data()+(hand?0:22),hand?2:1);
    memcpy(joint,saved.data(),saved.size());
    if(!entry.geometryQueryLogged){
        char line[256];snprintf(line,sizeof(line),"Wounded source geometry query: parent=%u child=%u strike=%u hit=%u frame=%.2f anchor=%.3f,%.3f,%.3f target=%.3f,%.3f,%.3f.",
            entry.parent,slot,unsigned(strike),unsigned(hit),at<float>(state(entry.parent),0x2680),
            origin[0],origin[1],origin[2],end[0],end[1],end[2]);logMessage(line);
        entry.geometryQueryLogged=true;
    }
    entry.consumed=hit!=0;
    entry.contact=entry.consumed?strike:WoundedBehavior::Strike::None;
    return hit;
}
static void placePairedTransform(unsigned slot,const std::array<float,3>& position) {
    auto a=actor(slot),cs=combat(a);
    memcpy(a,pair.rotation.data(),pair.rotation.size());
    memset(a+0x940,0,16);
    // Keep world travel consistent across the transition solver's copies.
    // Authored vertical motion lives in the pose targets, not in X/Z travel.
    for(unsigned j=0;j<3;j++) {
        for(size_t off:{0x8c0,0x8d0,0x8e0})at<float>(a,off+j*4)=position[j];
        for(size_t off:{0xe10,0xed0,0xee0,0xf20,0xf70})at<float>(cs,off+j*4)=position[j];
    }
}
static void alignPairedModel(unsigned slot) {
    if(!participantsValid())return;
    const auto s=state(slot);
    const auto& clip=variants[pair.variant].clips[slot==0?0:1];
    if(s[0x25f8]||at<uint16_t>(s,0x25f6)!=clip.script[1])return;
    const float frame=at<float>(s,0x2680);
    if(!std::isfinite(frame)||frame<1||frame>clip.frames)return;
    // The other participant may already have advanced the shared clock.
    // Publish this actor at the exact sample already used by its joints.
    if(grappleActive())placePairedTransform(slot,pairedPositionAt(slot,frame));
    else if(slot==pair.slot&&pair.victimGrounded)placePairedTransform(slot,pair.victimLandingPosition);
    else placePairedTransform(slot,pairedPosition(slot,static_cast<unsigned>(frame)-1));
}
static bool attachedToPairedPlayer(Byte* parent,Byte* child,const Byte* binding) {
    if(parent!=actor(0)||!pairedSlot(0)||ActorLifetime::slotOf(child)>=64||
       child[0x282a]!=2||child[0x283c]!=0||!participantsValid())return false;
    const auto bones=parent[0x284b];
    if(child[0x283f]<bones)return true;
    // A combined item can have a root attachment of 255 and separate native
    // links for its pieces. The same routine binds those to Ryu's joints.
    constexpr unsigned linkedBones=0xea1,linkCount=32;
    return readable(binding,linkedBones+linkCount)&&binding[linkedBones-1]&&
        std::any_of(binding+linkedBones,binding+linkedBones+linkCount,
                    [bones](Byte bone){return bone<bones;});
}
static void childAttachment(Byte* parent,Byte* child,Byte* binding) {
    // Native separation can move the player between pose and attachment.
    // Use the sampled pose's root and heading for both the item and Ryu.
    if(attachedToPairedPlayer(parent,child,binding))alignPairedModel(0);
    originalChildAttachment(parent,child,binding);
}
static void align(unsigned slot,bool landing=false) {
    auto a=actor(slot),s=state(slot);
    const float frame=grappleActive()?pair.frame:at<float>(s,0x10);
    if(!std::isfinite(frame))return;
    const auto& clip=variants[pair.variant].clips[slot==0?0:1];
    unsigned f=static_cast<unsigned>(std::clamp(frame,1.0f,static_cast<float>(clip.frames)))-1;
    auto position=grappleActive()?pairedPositionAt(slot,frame):pairedPosition(slot,f);
    if(slot==pair.slot&&!grappleActive()) {
        // The 9652 receiver reaches the floor well before the animation ends.
        // Retain the validated support through the tail and the native fade.
        const bool rightArmLanded=pair.variant==RightArmFinisher&&pair.hit&&
            !pair.checkedRightArmLanding&&f+1>=RightArmLandingFrame;
        if(landing&&!pair.victimGrounded&&!pair.victimDone&&(rightArmLanded||f+1==clip.frames)) {
            if(rightArmLanded)pair.checkedRightArmLanding=true;
            pair.victimGrounded=corpseLandingHeight(a,position,0.75f);
            pair.victimLandingPosition=position;
        }
        if(pair.victimGrounded)position=pair.victimLandingPosition;
    }
    placePairedTransform(slot,position);
}
static void releasePlayer(bool blend) {
    if(pair.playerReleased)return;
    pair.playerReleased=true;
    if(!playerValid())return;
    const bool alive=at<uint16_t>(stats(actor(0)),0x76)!=0;
    const bool blast=pair.variant==ArmGrabFinal||singleArmGrapple(pair.variant)||grapplePhase(pair.variant)==KneeBlast;
    bool downed=false;
    if((blast||pair.variant==AriochHoldEscape||pair.variant==SamuraiClosePair||(!alive&&grappleVariant(pair.variant)))&&actionRecord){
        // Exact default Ryu's native prone state. Its living branch owns
        // get-up/escape; zero HP lets the native defeat UI proceed directly.
        // Do not restart the old heavy script or send a falling Ryu to idle.
        const auto row=actionRecord(actor(0),1397);
        downed=row&&at<uint16_t>(row)==1397&&at<uint16_t>(row,2)==392&&
            !at<uint16_t>(row,4)&&row[6]==155&&row[7]==255;
    }
    if(!alive&&!downed)return;
    recoveryPending=blend||downed;
    recoveryFrame=at<float>(state(0),0x2680);
    recoveryGeneration=pair.playerGeneration;
    recoveryModel=pair.playerModel;
    recoveryVariant=pair.variant;
    recoveryAction=downed?1397:pair.playerIdle;
    setCombatAction(0,recoveryAction);
}
static void releaseGrappleAttacker(bool completedKneeEscape=false) {
    if(pair.victimReleased)return;
    pair.victimReleased=true;
    if(victimValid()){
        auto a=actor(pair.slot);
        WoundedBehavior::cancel(pair.slot);
        const bool alive=at<uint16_t>(stats(a),0x76)!=0;
        // The terminal paired pose is published inside the animation solver.
        // Start the next action from the attacker's ordinary actor update.
        if(completedKneeEscape&&alive&&WoundedBehavior::hasStockKneeEscape(pair.slot))
            pair.kneeEscapeLandingPending=true;
        else {
            if(alive&&pair.variant==SamuraiClosePair){
                const auto current=fiendActor(pair.slot);
                if(current&&current->wound==2&&Wounds::groundedSamurai(pair.slot)&&fiendMotionReady(SamuraiRightSettle,a))
                    queueFiendMotion(*current,SamuraiRightSettle);
            }
            setCombatAction(static_cast<uint16_t>(pair.slot),alive?0:pair.victimDeathAction);
        }
    }
}
static void applyKneeEscapeLanding(unsigned slot) {
    if(!pair.kneeEscapeLandingPending||slot!=pair.slot)return;
    pair.kneeEscapeLandingPending=false;
    if(!victimValid())return;
    const auto a=actor(slot);
    if(!at<uint16_t>(stats(a),0x76)){
        setCombatAction(static_cast<uint16_t>(slot),pair.victimDeathAction);
        return;
    }
    // Leave a real hit or relation queued by the host on the actor.
    if(combat(a)[0x660]||combat(a)[0x6e0])return;
    const bool queued=WoundedBehavior::queueKneeEscapeLanding(slot);
    logMessage(queued?"Knee escape: original landing queued on actor update.":
                      "Knee escape: stock landing unavailable on actor update.");
    setCombatAction(static_cast<uint16_t>(slot),0);
}
static void endGrapple(const char* reason,bool blend) {
    const bool defeated=playerValid()&&!at<uint16_t>(stats(actor(0)),0x76);
    OtAudio::cancel(pair.startedAt);
    pair.active=false;
    grapple={};
    releasePlayer(blend);
    if(defeated&&playerValid())actor(0)[0x2846]=1;
    releaseGrappleAttacker();
    logMessage(reason);
}
static void abortPair(const char* reason) {
    if(grappleActive()){endGrapple(reason,false);return;}
    OtAudio::cancel(pair.startedAt);
    pair.active=false;cooldown=45;
    releasePlayer(false);
    if(victimValid()) {
        auto victim=actor(pair.slot);
        at<float>(victim,0x2804)=1.0f;
        if(!at<uint16_t>(stats(victim),0x76))setCombatAction(static_cast<uint16_t>(pair.slot),pair.victimDeathAction);
        else victim[0x2846]=1;
    }
    logMessage(reason);
}

static void recordGrappleInput() {
    const unsigned group=combat(actor(0))[0];
    if(group>=4)return;
    const auto input=base+0xc16db0+group*0x1c8;
    const unsigned magnitude=at<uint16_t>(input,0x22);
    const unsigned previousMagnitude=at<uint16_t>(input,0x24);
    const unsigned heading=at<uint16_t>(input,0x60)+0x2000u;
    const unsigned previousHeading=at<uint16_t>(input,0x64)+0x2000u;
    const bool pressed=(at<uint32_t>(input,0x10)&0xf0)!=0;
    const bool fullDeflection=magnitude>=100&&previousMagnitude<100;
    const bool directionChanged=magnitude>24&&previousMagnitude>24&&
        ((heading^previousHeading)&0xc000)!=0;
    if(ariochHold(pair.variant)){
        // Calibrated against the captured compound breakout. Count one
        // fresh gesture per update, never a held direction or button.
        if(pressed||fullDeflection||directionChanged)grapple.resistance=std::min(grapple.resistance+1,3u);
        return;
    }
    if(saiGrapple(pair.variant)||clawHoldGrapple(pair.variant)){
        // Observed input used alternating directions in the hold. Count
        // a fresh gesture once, with separate tested thresholds by family.
        const auto threshold=clawHoldGrapple(pair.variant)?4u:3u;
        if(fullDeflection||directionChanged)grapple.resistance=std::min(grapple.resistance+1,threshold);
        return;
    }
    // Sigma 2 treats these as independent inputs. A held button or a stationary
    // stick contributes only on its first sample.
    const unsigned gestures=pressed+fullDeflection+directionChanged;
    const auto before=grapple.resistance;
    grapple.resistance=std::min(before+gestures*GrappleResistanceGain,GrappleResistanceCap);
    if(grapple.resistance==before&&before)--grapple.resistance;
}

enum class GrappleObstruction { None, Floor, Path };
enum class FloorProbe { Center, OccupiedFootprint, Footprint };

static GrappleObstruction grappleObstruction(unsigned slot,const std::array<float,3>& start,
                                             const std::array<float,3>& target,FloorProbe probe=FloorProbe::Center) {
    auto a=actor(slot);
    auto floor=target;
    const bool supported=probe==FloorProbe::Center?landingHeight(a,floor,0.25f):
        corpseLandingHeight(a,floor,0.25f,probe==FloorProbe::OccupiedFootprint);
    if(!supported||std::abs(floor[1]-target[1])>0.25f)return GrappleObstruction::Floor;
    alignas(16) const float from[]={start[0],start[1]+0.45f,start[2],1};
    alignas(16) const float to[]={target[0],target[1]+0.45f,target[2],1};
    if(std::hypot(from[0]-to[0],from[2]-to[2])<0.001f)return GrappleObstruction::None;
    alignas(16) float hit[4]{},normal[4]{};
    return worldSegment(a,from,to,hit,normal,nullptr,nullptr)==0xff?
        GrappleObstruction::Path:GrappleObstruction::None;
}

static std::array<float,3> positionOf(Byte* a) {
    return {at<float>(a,0x8c0),at<float>(a,0x8c4),at<float>(a,0x8c8)};
}

static bool grappleFootprint(unsigned slot,const std::array<float,3>& target) {
    // A root ray above the floor misses the dojo's low wooden border. Check
    // the body's width at floor and torso height before committing the pair.
    for(const float height:{0.10f,0.45f})for(const auto& offset:
        std::array<std::array<float,2>,4>{{{0.28f,0},{-0.28f,0},{0,0.28f},{0,-0.28f}}}){
        alignas(16) const float from[]={target[0],target[1]+height,target[2],1};
        alignas(16) const float to[]={target[0]+offset[0],target[1]+height,target[2]+offset[1],1};
        alignas(16) float hit[4]{},normal[4]{};
        if(worldSegment(actor(slot),from,to,hit,normal,nullptr,nullptr)==0xff)return false;
    }
    return true;
}
static bool grapplePlacement(unsigned slot,const std::array<float,3>& target,FloorProbe probe=FloorProbe::Center) {
    return grappleObstruction(slot,positionOf(actor(slot)),target,probe)==GrappleObstruction::None&&
           grappleFootprint(slot,target);
}

static double pairPreflightMilliseconds(LONGLONG start){
    static const auto frequency=[](){
        LARGE_INTEGER value{};
        QueryPerformanceFrequency(&value);
        return value.QuadPart;
    }();
    return frequency>0?1000.0*(RenderProfile::now()-start)/frequency:0.0;
}

// Sparse body-width probes supplement the root segments. A pair already
// beside a wall can keep its clearance, but must not move deeper into it.
static constexpr float OtBodyRadius=0.28f;
using OtFootprint=std::array<float,8>;
static OtFootprint otFootprint(unsigned slot,const std::array<float,3>& position) {
    OtFootprint distances{};
    size_t i=0;
    for(const float height:{0.12f,0.65f})for(const auto& direction:
        std::array<std::array<float,2>,4>{{{1,0},{-1,0},{0,1},{0,-1}}}){
        alignas(16) const float from[]={position[0],position[1]+height,position[2],1};
        alignas(16) const float to[]={from[0]+direction[0]*OtBodyRadius,from[1],
                                     from[2]+direction[1]*OtBodyRadius,1};
        alignas(16) float hit[4]{},normal[4]{};
        float clearance=OtBodyRadius;
        if(worldSegment(actor(slot),from,to,hit,normal,nullptr,nullptr)==0xff){
            const float distance=direction[0]*(hit[0]-from[0])+direction[1]*(hit[2]-from[2]);
            clearance=std::isfinite(distance)?std::clamp(distance,0.0f,OtBodyRadius):0.0f;
        }
        distances[i++]=clearance;
    }
    return distances;
}
static bool clearFinisherPath(const Pair& placement,const std::array<OtFootprint,2>& originClearance,
                              const std::array<std::array<float,3>,2>& roots) {
    for(unsigned slot:{0u,placement.slot}){
        const auto& clip=variants[placement.variant].clips[slot==0?0:1];
        auto from=roots[slot!=0];
        auto lastFootprint=from;
        const auto& baseline=originClearance[slot!=0];
        for(unsigned sample=0;;sample=std::min(sample+4,clip.frames-1)){
            const auto to=pairedPosition(slot,sample,placement);
            // Repeated root samples share the same already-checked floor.
            if((sample==0||to!=from)&&
               grappleObstruction(slot,from,to,FloorProbe::Footprint)!=GrappleObstruction::None)return false;
            const float dx=to[0]-lastFootprint[0],dz=to[2]-lastFootprint[2];
            if(to!=lastFootprint&&(sample==0||sample==clip.frames-1||dx*dx+dz*dz>=OtBodyRadius*OtBodyRadius)){
                const auto footprint=otFootprint(slot,to);
                for(size_t i=0;i<baseline.size();++i)
                    if(footprint[i]+0.02f<baseline[i])return false;
                lastFootprint=to;
            }
            if(sample==clip.frames-1)break;
            from=to;
        }
    }
    return true;
}
static bool clearFinisherPath(const Pair& placement,const std::array<OtFootprint,2>& originClearance) {
    return clearFinisherPath(placement,originClearance,{positionOf(actor(0)),positionOf(actor(placement.slot))});
}

static bool fitFinisherTerrain(Pair& placement,float dx,float dz) {
    if(!(std::hypot(dx,dz)>0.01f)||!std::isfinite(dx)||!std::isfinite(dz))return false;
    const std::array roots{positionOf(actor(0)),positionOf(actor(placement.slot))};
    const std::array originClearance{otFootprint(0,roots[0]),otFootprint(placement.slot,roots[1])};
    facePair(dx,dz,placement);
    if(clearFinisherPath(placement,originClearance))return true;

    constexpr float degrees=0.0174532925199433f;
    const auto faceTurn=[&](int turn){
        const float sine=std::sin(turn*degrees),cosine=std::cos(turn*degrees);
        facePair(dx*cosine+dz*sine,dz*cosine-dx*sine,placement);
    };
    // The unobstructed original facing is preferred. For wall fallbacks,
    // check the orientation that moves the two actors least on entry first.
    // Each option still has to pass the full existing terrain preflight.
    constexpr std::array turns{-45,45,-90,90,-135,135,180};
    std::array<std::pair<float,size_t>,turns.size()> candidates{};
    for(size_t i=0;i<turns.size();++i){
        faceTurn(turns[i]);
        float shift=0;
        for(unsigned role:{0u,1u}){
            const auto start=pairedPosition(role?placement.slot:0,0,placement);
            const float x=start[0]-roots[role][0],z=start[2]-roots[role][2];
            shift+=x*x+z*z;
        }
        candidates[i]={std::isfinite(shift)?shift:HUGE_VALF,i};
    }
    std::sort(candidates.begin(),candidates.end());
    for(const auto& candidate:candidates){
        const auto turn=turns[candidate.second];
        faceTurn(turn);
        if(!clearFinisherPath(placement,originClearance))continue;
        char line[112];
        snprintf(line,sizeof(line),"Finisher terrain: slot=%u rotated paired path by %d degrees.",placement.slot,turn);
        logMessage(line);
        return true;
    }
    return false;
}

struct FlailApproachPreview {
    float originalReceiverShift=0,approachReceiverShift=0,playerHandoffShift=0;
};
static std::optional<FlailApproachPreview> previewFlailArmEntry(const Pair& selected,const char** failure=nullptr) {
    const auto reject=[failure](const char* reason)->std::optional<FlailApproachPreview>{
        if(failure)*failure=reason;
        return {};
    };
    if(selected.variant!=FlailArmVariant||selected.playerWeapon!=FlailWeapon||selected.victimKind!=14||
       !selected.slot||selected.slot>=64||!worldSegment)return reject("unverified carrier");
    const auto player=actor(0);
    const auto target=positionOf(actor(selected.slot));
    auto start=positionOf(player);
    const float dx=target[0]-start[0],dz=target[2]-start[2];
    const float distance=std::hypot(dx,dz);
    if(!(distance>=.95f&&distance<=2.0f)||std::abs(target[1]-start[1])>.30f)
        return reject("source range or height");
    if(!landingHeight(player,start,.18f))return reject("initial floor");
    const float forwardX=dx/distance,forwardZ=dz/distance;
    // Source 858/9660, frames 1ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â‚¬Å¡Ã‚Â¬Ãƒâ€¦Ã‚Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã†â€™Ãƒâ€šÃ‚Â¢ÃƒÆ’Ã‚Â¢ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡Ãƒâ€šÃ‚Â¬ÃƒÆ’Ã¢â‚¬Â¦ÃƒÂ¢Ã¢â€šÂ¬Ã…â€œ10, expressed in the initial target bearing.
    // These are sampled world placements, not the unblended raw pose channels.
    constexpr std::array<std::array<float,2>,9> sourceSteps{{
        {-.0323570f,-.0070783f},{-.1062255f,.0735443f},{-.1405994f,.0766274f},
        {-.2165393f,.1617029f},{-.2847337f,.2645546f},{-.3487034f,.3786640f},
        {-.4175231f,.4925797f},{-.4772414f,.6397462f},{-.5435646f,.7168560f}
    }};
    const auto baseline=otFootprint(0,start);
    auto previous=start;
    for(const auto& offset:sourceSteps){
        std::array<float,3> next{
            start[0]+offset[0]*forwardZ+offset[1]*forwardX,previous[1],
            start[2]-offset[0]*forwardX+offset[1]*forwardZ
        };
        if(!landingHeight(player,next,.18f)||std::abs(next[1]-previous[1])>.12f)
            return reject("approach floor");
        alignas(16) const float from[]{previous[0],previous[1]+.45f,previous[2],1};
        alignas(16) const float to[]{next[0],next[1]+.45f,next[2],1};
        alignas(16) float hit[4]{},normal[4]{};
        if(worldSegment(player,from,to,hit,normal,nullptr,nullptr)!=0)return reject("approach segment");
        const auto clearance=otFootprint(0,next);
        for(size_t i=0;i<baseline.size();++i)
            if(clearance[i]+.02f<baseline[i])return reject("approach clearance");
        previous=next;
    }
    auto handoff=selected;
    handoff.origin=previous;
    facePair(target[0]-previous[0],target[2]-previous[2],handoff);
    const std::array clearances{otFootprint(0,previous),otFootprint(selected.slot,target)};
    if(!clearFinisherPath(handoff,clearances,{previous,target}))return reject("paired handoff");
    const auto offset=[](const auto& a,const auto& b){return std::hypot(a[0]-b[0],a[2]-b[2]);};
    return FlailApproachPreview{
        offset(pairedPosition(selected.slot,0,selected),target),
        offset(pairedPosition(selected.slot,0,handoff),target),
        offset(pairedPosition(0,0,handoff),previous)
    };
}

static bool supportGrappleSample(unsigned slot,float frame) {
    const auto phase=grapplePhase(pair.variant);
    if(phase>=KneeGrabEntry&&phase<=KneeGrabThrow)
        return grapplePlacement(slot,pairedPositionAt(slot,frame),FloorProbe::OccupiedFootprint);
    const bool escape=pair.variant==ArmGrabEscape;
    const bool clawFall=pair.variant==ClawArmPair;
    if(!escape&&!clawFall&&pair.variant!=ArmGrabFinal&&grapplePhase(pair.variant)!=KneeBlast)
        return grapplePlacement(slot,pairedPositionAt(slot,frame));
    const unsigned role=slot==0?0:1;
    auto& clear=pair.grappleClearFrame[role];
    auto& stop=pair.grappleStopFrame[role];
    if(grapplePlacement(slot,pairedPositionAt(slot,frame))){
        if(!stop)clear=frame;
        return true;
    }
    // After the kick or blast the two actors travel independently. Stop the
    // blocked root at its last supported sample and keep sampling both poses.
    // Before separation, or if support is lost, use the normal safe release.
    const float separation=escape?40:clawFall?ClawArmBlastFrame:clawHoldRole(pair.variant)==ClawHoldBlast?ClawHoldDefeatFrame:
        grapplePhase(pair.variant)==KneeBlast?KneeBlastBreakFrame:121;
    if(stop||clear<separation||!grapplePlacement(slot,pairedPositionAt(slot,clear)))return false;
    stop=clear;
    logMessage(escape?"Right-arm escape: recoil stopped at terrain after the kick.":
                      "Grapple blast: recoil stopped at terrain after separation.");
    return true;
}

static bool clearKneePhase(const Pair& placement,bool logBlock) {
    const auto end=variants[placement.variant].duration();
    for(const unsigned slot:{0u,placement.slot}){
        auto start=pairedPositionAt(slot,1,placement);
        for(unsigned frame=3;frame<=end+1;frame+=2){
            const auto target=pairedPositionAt(slot,static_cast<float>(std::min(frame,end)),placement);
            // This is a single synchronous preflight. Runtime support is
            // checked again on each actual pose, even when the root holds.
            if(frame!=3&&target==start)continue;
            const auto blocked=grappleObstruction(slot,start,target,FloorProbe::OccupiedFootprint);
            if(blocked!=GrappleObstruction::None){
                if(!logBlock)return false;
                char line[176];
                snprintf(line,sizeof(line),"Knee grapple phase blocked: phase=%s slot=%u frame=%u %s at %.2f,%.2f,%.2f.",
                    grapplePhase(placement.variant)==KneeGrabEntry?"entry":grapplePhase(placement.variant)==KneeGrabLoop?"hold":"exit",
                    slot,std::min(frame,end),blocked==GrappleObstruction::Floor?"floor":"path",target[0],target[1],target[2]);
                logMessage(line);
                return false;
            }
            start=target;
        }
    }
    return true;
}

static void fitGrapplePhase(Pair& placement,const std::array<std::array<float,3>,2>& roots,int turn=0) {
    placement.grapplePhaseOffset={};
    const bool entry=grappleEntry(placement.variant);
    if(entry){
        const auto& clips=variants[placement.variant].clips;
        const auto& ryu=clips[0].root.front();
        const auto& ninja=clips[1].root.front();
        const float localX=ryu[0]-ninja[0],localZ=ryu[1]-ninja[1];
        const float worldX=roots[0][0]-roots[1][0],worldZ=roots[0][2]-roots[1][2];
        const float localLength=std::hypot(localX,localZ),worldLength=std::hypot(worldX,worldZ);
        if(localLength>0.035f&&worldLength>0.035f){
            const float scale=localLength*worldLength;
            const float x=(worldX*localZ-worldZ*localX)/scale;
            const float z=(worldX*localX+worldZ*localZ)/scale;
            const float radians=turn*0.0174532925199433f;
            const float s=std::sin(radians),c=std::cos(radians);
            facePair(x*c+z*s,z*c-x*s,placement);
        }
    }
    placement.origin={0,roots[0][1],0};
    const auto playerStart=pairedPosition(0,0,placement);
    const auto enemyStart=pairedPosition(placement.slot,0,placement);
    for(unsigned j:{0u,2u})placement.origin[j]=(roots[0][j]+roots[1][j]-playerStart[j]-enemyStart[j])*0.5f;
    if(!entry){
        for(unsigned j:{0u,2u}){
            placement.grapplePhaseOffset[0][j/2]=roots[0][j]-(placement.origin[j]+playerStart[j]);
            placement.grapplePhaseOffset[1][j/2]=roots[1][j]-(placement.origin[j]+enemyStart[j]);
        }
    }
}

static bool clearGrapplePhase(const Pair& placement,bool logBlock) {
    const auto variant=placement.variant;
    const auto phase=grapplePhase(variant);
    const bool knee=phase>=KneeGrabEntry&&phase<=KneeGrabThrow;
    const auto floor=knee?FloorProbe::OccupiedFootprint:FloorProbe::Center;
    if(!grapplePlacement(0,pairedPosition(0,0,placement),floor)||
       !grapplePlacement(placement.slot,pairedPosition(placement.slot,0,placement),floor))return false;
    if(knee&&!clearKneePhase(placement,logBlock))return false;
    if(ariochHold(variant)||variant==SamuraiClosePair||phase==KneeBlast||singleArmGrapple(variant)||
       (variant>=ArmGrabEntry&&variant<=ArmGrabFinal)){
        const unsigned limit=variant==ClawArmPair?ClawArmBlastFrame:
            clawHoldRole(variant)==ClawHoldBlast?ClawHoldDefeatFrame:phase==KneeBlast?KneeBlastBreakFrame:
            variant==ArmGrabFinal?ArmBlastBreakFrame:variants[variant].duration();
        for(const unsigned slot:{0u,placement.slot}){
            auto start=pairedPositionAt(slot,1,placement);
            for(unsigned frame=3;frame<=limit;frame+=2){
                const auto target=pairedPositionAt(slot,static_cast<float>(frame),placement);
                // The starting footprint was checked above. A stationary
                // sample cannot add a sweep or a different footprint.
                if(target==start)continue;
                if(grappleObstruction(slot,start,target,FloorProbe::Center)!=GrappleObstruction::None||
                   !grappleFootprint(slot,target))return false;
                start=target;
            }
        }
    }
    if(variant==ArmGrabEntry){
        auto next=placement;
        for(unsigned phase=ArmGrabFirst;phase<=ArmGrabFinal;++phase){
            const auto end=static_cast<float>(variants[next.variant].duration());
            const std::array roots{pairedPositionAt(0,end,next),pairedPositionAt(next.slot,end,next)};
            next.variant=phase;fitGrapplePhase(next,roots);
            if(!clearGrapplePhase(next,false))return false;
        }
    }
    if(phase==KneeGrabEntry){
        // Admit an entry that has room for its first solo hold. An early
        // floor obstruction must leave only the already-landed lunge hit.
        const auto end=static_cast<float>(variants[variant].duration());
        const std::array holdRoots{pairedPositionAt(0,end,placement),pairedPositionAt(placement.slot,end,placement)};
        auto hold=placement;
        hold.variant=variant==EnhancedClawHoldEntry?ClawHoldLong+EnhancedClawHoldOffset:
            variant==ClawHoldEntry?ClawHoldShort:saiGrapple(variant)?SaiGrabLoop:KneeGrabLoop;
        fitGrapplePhase(hold,holdRoots);
        if(!clearKneePhase(hold,logBlock))return false;
    }
    return true;
}

static bool playGrapplePhase(unsigned variant,const std::array<std::array<float,3>,2>& roots) {
    auto placement=pair;
    placement.variant=variant;placement.grappleClearFrame=placement.grappleStopFrame={};
    fitGrapplePhase(placement,roots);
    if(!clearGrapplePhase(placement,true)){
        if(!grappleEntry(variant))return false;
        int accepted=0;
        for(const int turn:{-20,20}){
            fitGrapplePhase(placement,roots,turn);
            if(clearGrapplePhase(placement,false)){accepted=turn;break;}
        }
        if(!accepted)return false;
        char line[112];
        snprintf(line,sizeof(line),"Grapple terrain: slot=%u aligned supported pair by %d degrees.",placement.slot,accepted);
        logMessage(line);
    }
    pair=placement;
    pair.frame=1;pair.begun=pair.victimDone=false;
    ++pair.grapplePhase;
    pair.ticks=0;pair.phaseStartedAt=GetTickCount64();
    pair.audioCursor={};
    grapple.posed=grapple.damageIndex=grapple.effectIndex=0;
    grapple.blastOrigin.reset();
    grapple.blastFlashFrame=0;
    grapple.blastIssued=false;
    pair.grappleCameraOrigin=pairedPosition(pair.slot,0);
    for(const auto slot:{0u,pair.slot}){
        auto a=actor(slot);
        at<uint16_t>(a,0x2824)=slot==0?461:51;
        a[0x2846]=1;a[0x2848]=0;
        at<float>(a,0x2804)=1;
    }
    return true;
}

static void tryGrapple() {
    if(!grappleRequest.updates)return;
    RenderProfile::Scope profile(RenderProfile::GrappleEntry);
    const auto request=grappleRequest;
    if(!--grappleRequest.updates)grappleRequest={};
    const auto p=actor(0),a=actor(request.attacker);
    const bool arm=request.entry==ArmGrabEntry;
    const bool blast=grapplePhase(request.entry)==KneeBlast;
    const bool sai=saiGrapple(request.entry);
    const bool enhancedClaw=request.entry==EnhancedClawArmPair||request.entry==EnhancedClawBlast||
        request.entry==EnhancedClawHoldEntry;
    const bool claw=enhancedClaw||request.entry==ClawArmPair||request.entry==ClawBlast||request.entry==ClawHoldEntry;
    if(request.entry==SamuraiArmPair){
        grappleRequest={};
        return;
    }
    const bool samuraiClose=request.entry==SamuraiClosePair;
    const auto contract=sai||claw||samuraiClose?qualifiedWoundedActions(request.attacker):nullptr;
    const bool arioch=request.entry==AriochHoldEntry;
    const auto ariochOwner=arioch?fiendActor(request.attacker):nullptr;
    const bool attackerReady=arioch?(ariochOwner&&ariochOwner->family==FiendFamily::Arioch&&
                                    ariochOwner->wound==4&&ariochHoldLoaded()):
        sai?contract==&WoundedContract::Sai:
        claw?contract==(enhancedClaw?&WoundedContract::EnhancedClaw:&WoundedContract::Claw):
        samuraiClose?contract==&WoundedContract::Samurai:
        stockSwordNinja(request.attacker)&&(!blast||Wounds::ownedNinjaKatana(request.attacker)<64);
    const auto wound=Wounds::woundMask(request.attacker);
    const bool matchingWound=wound==variants[request.entry].wound;
    if(!attackerReady||(claw&&!WoundedContract::allowsClawExplosiveGrapple(at<uint16_t>(a,0x2810)))||
       pair.active||!humanoid(p)||!humanoid(a)||at<uint16_t>(p,0x2810)!=0||
       !matchingWound||
       ActorLifetime::generation(0)!=request.playerGeneration||
       ActorLifetime::generation(request.attacker)!=request.attackerGeneration||
       at<uintptr_t>(p,0x26e8)!=request.playerModel||at<uintptr_t>(a,0x26e8)!=request.attackerModel||
       at<uintptr_t>(p,0x26d0)!=request.playerResource||at<uintptr_t>(a,0x26d0)!=request.attackerResource||
       !at<uint16_t>(stats(p),0x76)||!at<uint16_t>(stats(a),0x76)){
        grappleRequest={};return;
    }
    if(combat(p)[0x660]||combat(p)[0x6e0]||combat(a)[0x660]||combat(a)[0x6e0]){
        if(!grappleRequest.updates)logMessage("Wounded grapple declined: native hit or pairing still pending.");
        return;
    }
    grappleRequest={};
    if(state(0)[0x2691]!=0||state(request.attacker)[0x2691]!=0){
        logMessage("Wounded grapple declined: unsupported native animation solver.");
        return;
    }
    const float dx=at<float>(p,0x8c0)-at<float>(a,0x8c0);
    const float dz=at<float>(p,0x8c8)-at<float>(a,0x8c8);
    const float range=std::hypot(dx,dz);
    if(!(range>0.05f&&range<(arioch?1.91f:1.65f))||!(std::abs(at<float>(p,0x8c4)-at<float>(a,0x8c4))<0.25f))return;
    // Grounded Samurai support already includes the same occupied-footprint
    // floor probe. Keep its additional native posture and nearby mount checks.
    if(!woundedGroundStep(p,0,0)||
       !(samuraiClose?Wounds::groundedSamurai(request.attacker):woundedGroundStep(a,0,0))){
        logMessage("Wounded grapple declined: a participant lacks grounded support.");
        return;
    }
    if(!clearOtApproach(p,a)){
        logMessage("Wounded grapple declined: approach crosses a terrain obstruction.");
        return;
    }
    capturePair(request.attacker,request.entry);
    facePair(dx,dz);
    const auto preflightStart=RenderProfile::now();
    const bool fits=playGrapplePhase(request.entry,request.contactRoots);
    const double preflightMs=pairPreflightMilliseconds(preflightStart);
    if(!fits){
        char line[144];
        snprintf(line,sizeof(line),"Wounded grapple declined: shared entry placement obstructed. terrain_ms=%.3f",preflightMs);
        logMessage(line);
        return;
    }
    pair.active=true;
    grapple={};
    grapple.entryContactDamage=request.entryContactDamage;
    recoveryPending=false;heavyIntent={};finisherRequest={};
    WoundedBehavior::cancel(pair.slot);
    const char* message=arioch?"Arioch left-arm hold started: native contact accepted.":
        request.entry==EnhancedClawHoldEntry?"Enhanced claw low hold started: native contact accepted.":
        request.entry==ClawHoldEntry?"Standard claw low hold started: native contact accepted.":
        claw?(blast?"Claw knee self-destruct started: native contact accepted.":
                                  "Claw right-arm grapple started: native contact accepted."):
        request.entry==SamuraiClosePair?"Samurai close grapple started: native contact accepted.":
        arm?"Right-arm grapple started: remaining-hand contact accepted.":
        sai?(blast?"Dual-Sai fatal grapple started: native contact accepted.":
                   "Dual-Sai repeating grapple started: native contact accepted."):
        blast?"Knee self-destruct started: source hand-sphere contact accepted.":
              "Knee grapple started: low-lunge contact accepted.";
    char line[160];
    snprintf(line,sizeof(line),"%s kind=%u terrain_ms=%.3f",message,pair.victimKind,preflightMs);
    logMessage(line);
}

static bool grappleEffectJoint(unsigned slot,unsigned node,std::array<float,3>& out){
    const auto a=actor(slot);
    const auto root=positionOf(a);
    const auto basis=reinterpret_cast<const float*>(a);
    const auto joint=reinterpret_cast<const float*>(a+(3+node)*64);
    for(unsigned axis=0;axis<3;++axis){
        out[axis]=root[axis];
        for(unsigned n=0;n<3;++n)out[axis]+=joint[12+n]*basis[n*4+axis];
        if(!std::isfinite(out[axis])||std::abs(out[axis]-root[axis])>5.0f)return false;
    }
    return true;
}

static Ng2Blood::Prop grappleHandProp(std::array<float,16>& out){
    if(!armGrappleActive()||pair.variant==ArmGrabEscape||!stockSwordNinja(pair.slot)||
       grapple.posed!=3||!pairedSlot(pair.slot)||!participantsValid()||
       !(Wounds::woundMask(pair.slot)&2)||(Wounds::woundMask(pair.slot)&4))return Ng2Blood::NoProp;
    const auto& clip=variants[pair.variant].clips[1];
    const auto motion=state(pair.slot);
    const float frame=at<float>(motion,0x2680);
    if(at<uint16_t>(motion,0x25f6)!=clip.script[1]||!std::isfinite(frame)||frame<1)return Ng2Blood::NoProp;
    auto prop=Ng2Blood::Blade;
    if(pair.variant==ArmGrabFinal){
        if(frame>=ArmKunaiContactFrame)return Ng2Blood::NoProp;
        if(frame>=ArmKunaiEquipFrame)prop=Ng2Blood::Kunai;
        else if(frame>=ArmBladeReleaseFrame)return Ng2Blood::NoProp;
    }
    constexpr unsigned leftHand=5;
    std::array<float,3> origin;
    if(!grappleEffectJoint(pair.slot,leftHand,origin))return Ng2Blood::NoProp;
    const auto a=actor(pair.slot);
    const auto basis=reinterpret_cast<const float*>(a);
    const auto joint=reinterpret_cast<const float*>(a+(3+leftHand)*64);
    for(unsigned column=0;column<3;++column){
        float squared=0;
        for(unsigned axis=0;axis<3;++axis){
            float value=0;
            for(unsigned n=0;n<3;++n)value+=joint[column*4+n]*basis[n*4+axis];
            out[column*4+axis]=value;
            squared+=value*value;
        }
        if(!std::isfinite(squared)||squared<0.64f||squared>1.44f)return Ng2Blood::NoProp;
    }
    // The owned item attachment transform is already applied to the prop mesh.
    std::copy(origin.begin(),origin.end(),out.begin()+12);
    out[15]=1.0f;
    return prop;
}

static void issueGrappleBlast(unsigned frame){
    if(!grapple.blastOrigin||grapple.blastIssued)return;
    grapple.blastIssued=true;
    Ng2Blood::grappleBlast(grapple.blastOrigin->data());
    // The world pose normally advances this cursor first. If native defeat
    // skipped it, recover only cues in the authored ignition-to-blast window.
    OtAudio::advance(variants[pair.variant].audioTimeline(),1,static_cast<float>(frame),
                     pair.startedAt,pair.audioCursor[1],grapple.blastFlashFrame);
}

static void advanceGrappleEffects(float frame){
    struct Pulse {unsigned frame,attachment,operands;};
    // Source 577 and 502 issue packed effects after the corresponding damage.
    // Bits 8ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¯ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¿ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â½9 choose the paired role; bits 10ÃƒÆ’Ã†â€™Ãƒâ€ Ã¢â‚¬â„¢ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¯ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â¿ÃƒÆ’Ã†â€™ÃƒÂ¢Ã¢â€šÂ¬Ã…Â¡ÃƒÆ’Ã¢â‚¬Å¡Ãƒâ€šÃ‚Â½15 identify that role's joint.
    static constexpr Pulse hold[]{
        {36,5120,1217},{36,6400,1041},{78,5120,1073},{78,6400,1041},
        {107,5120,1217},{107,6400,1041}
    };
    static constexpr Pulse blast[]{
        {45,4097,1217},{45,6401,1041},
        {KneeBlastFlashFrame,0,0},{KneeBlastBreakFrame,0,0},
        {82,3330,1425},{82,6402,3121}
    };
    // Original Xbox 526/532/528/534 supply the paired blood cues.
    // Attacker script 533 adds the final flash, blast and shoulder spray.
    static constexpr Pulse armEntry[]{
        {2,4097,1217},{2,6401,1041},{53,4097,1217},{53,6401,1041}
    };
    static constexpr Pulse armFirst[]{
        {33,4097,1217},{33,6401,1041},{83,4097,1217},{83,6401,1041}
    };
    static constexpr Pulse armSecond[]{
        {39,4097,1217},{39,6401,1041},{78,4097,1217},{78,6401,1041}
    };
    static constexpr Pulse armFinal[]{
        {88,4097,1217},{88,6401,1041},{ArmBlastFlashFrame,0,0},
        {ArmBlastFlashFrame,6400,3121},{ArmBlastBreakFrame,0,0},{127,3330,1425}
    };
    static constexpr Pulse clawArm[]{
        {73,2049,1217},{73,6401,1041},{ClawArmFlashFrame,0,0},
        {ClawArmBlastFrame,0,0},{94,3330,1425}
    };
    static constexpr Pulse enhancedClawArm[]{
        {73,2049,1217},{73,6401,1041},{EnhancedClawArmFlashFrame,0,0},
        {ClawArmBlastFrame,0,0},{94,3330,1425}
    };
    // Original 511 marks the strike spray at 86. Attacker 510 triggers
    // effect 142 at 96, then effect 124 and its sprays at native defeat.
    static constexpr Pulse samuraiArm[]={
        {86,4352,1265},{86,6400,1041},{SamuraiArmFlashFrame,0,0},
        {SamuraiArmBlastFrame,0,0},{100,3330,1425},{100,6400,3121}
    };
    static constexpr Pulse samuraiClose[]={{24,1281,1265},{24,6401,1041},
        {53,1282,1265},{53,6402,1041}};
    // World Ryu 501/503 issue effect 39 on the Arioch head. Source
    // joint 4 maps to Sigma 1 joint 3 in the exact 488 hierarchy.
    static constexpr unsigned ariochHead=(3u<<10)|(1u<<8);
    static constexpr Pulse ariochEntry[]={{56,ariochHead,1041},{66,ariochHead,1041}};
    static constexpr Pulse ariochLoop[]={{1,ariochHead,1041},{10,ariochHead,1041},
        {20,ariochHead,1041},{30,ariochHead,1041},{40,ariochHead,1041}};
    static constexpr Pulse clawShort[]={{19,4353,1137},{19,6401,1041},{44,4353,1137},{44,6401,1041}};
    static constexpr Pulse clawLong[]={{10,4353,1137},{10,6401,1041},{30,4353,1137},{30,6401,1041}};
    // Both Claw source banks publish these paired finish effects at the same frames.
    static constexpr Pulse clawFinish[]={
        {71,4353,1105},{71,6400,1041},{ClawHoldFlashFrame,0,0},{ClawHoldDefeatFrame,0,0},
        {107,3330,1425},{107,6400,3121}
    };
    const Pulse* pulses=nullptr;
    size_t count=0;
    const auto select=[&](const auto& authored){
        pulses=authored;
        count=std::size(authored);
    };
    switch(clawHoldRole(pair.variant)){
        case ClawHoldShort:select(clawShort);break;
        case ClawHoldLong:select(clawLong);break;
        case ClawHoldBlast:
            select(clawFinish);
            // The standard host releases its native corpse at 106.
            // Only the enhanced paired tumble still owns 107.
            if(!enhancedClawHold(pair.variant))count-=2;
            break;
        default:break;
    }
    if(!pulses)switch(grapplePhase(pair.variant)){
        case KneeGrabLoop:select(hold);break;
        case KneeBlast:select(blast);break;
        case ArmGrabEntry:select(armEntry);break;
        case ArmGrabFirst:select(armFirst);break;
        case ArmGrabSecond:select(armSecond);break;
        case ArmGrabFinal:select(armFinal);break;
        case ClawArmPair:select(clawArm);break;
        case EnhancedClawArmPair:select(enhancedClawArm);break;
        case SamuraiArmPair:select(samuraiArm);break;
        case SamuraiClosePair:select(samuraiClose);break;
        case AriochHoldEntry:select(ariochEntry);break;
        case AriochHoldLoop:select(ariochLoop);break;
        default:return;
    }
    const bool samuraiBlast=pair.variant==SamuraiArmPair;
    while(grapple.effectIndex<count&&frame>=pulses[grapple.effectIndex].frame){
        const auto pulse=pulses[grapple.effectIndex++];
        std::array<float,3> origin{},target{},direction{};
        if(!pulse.operands){
            if(pulse.frame==KneeBlastFlashFrame||pulse.frame==ArmBlastFlashFrame||
               pulse.frame==ClawArmFlashFrame||pulse.frame==EnhancedClawArmFlashFrame||
               pulse.frame==SamuraiArmFlashFrame||pulse.frame==ClawHoldFlashFrame){
                if(grappleEffectJoint(pair.slot,0,origin)){
                    auto floor=pairedPositionAt(pair.slot,static_cast<float>(pulse.frame));
                    auto support=std::array<float,3>{origin[0],floor[1],origin[2]};
                    if(corpseLandingHeight(actor(pair.slot),support,0.28f,true))floor=support;
                    // Samurai detonates during the airborne separation.
                    // Keep its burst on the posed body, above ground and low props.
                    const float low=samuraiBlast?0.65f:0.06f;
                    const float high=samuraiBlast?1.8f:0.35f;
                    origin[1]=std::clamp(origin[1],floor[1]+low,floor[1]+high);
                    grapple.blastOrigin=origin;
                    grapple.blastFlashFrame=pulse.frame;
                    Ng2Blood::grappleFlash(origin.data());
                }else{
                    // Do not consume the authored flash on an invalid pose.
                    // The later blast shares this origin. Retry on the next
                    // genuine paired pose, without inventing an anchor or
                    // delaying native damage, death or release.
                    --grapple.effectIndex;
                    return;
                }
            }else issueGrappleBlast(pulse.frame);
            continue;
        }
        // Packed role 0 is Ryu and role 1 is the wounded attacker.
        const bool attacker=((pulse.attachment>>8)&3)==1;
        if(!grappleEffectJoint(attacker?pair.slot:0,pulse.attachment>>10,origin)||
           !grappleEffectJoint(attacker?0:pair.slot,3,target))continue;
        for(unsigned axis=0;axis<3;++axis)direction[axis]=origin[axis]-target[axis];
        Ng2Blood::grappleSpray(origin.data(),direction.data(),(pulse.operands>>4)&63);
    }
}

static void finishPair();
static void updateGrapple() {
    if(!participantsValid()){abortPair("Wounded grapple participant changed.");return;}
    const bool arm=armGrappleActive();
    const auto attacker=actor(pair.slot),p=actor(0);
    const bool blast=grapplePhase(pair.variant)==KneeBlast;
    const bool clawHold=clawHoldGrapple(pair.variant);
    const bool enhancedHold=enhancedClawHold(pair.variant);
    const auto clawRole=clawHoldRole(pair.variant);
    const bool detonation=(blast&&!clawHold)||pair.variant==ArmGrabFinal;
    const bool claw=clawArmGrapple(pair.variant);
    const bool samurai=pair.variant==SamuraiArmPair;
    const bool samuraiClose=pair.variant==SamuraiClosePair;
    const bool sai=saiGrapple(pair.variant);
    const bool arioch=ariochHold(pair.variant);
    if((!pair.hit&&!at<uint16_t>(stats(attacker),0x76))||
       (!pair.playerReleased&&!at<uint16_t>(stats(p),0x76)&&!grapple.playerDefeated)){
        endGrapple("Wounded grapple released: participant defeated.",false);
        return;
    }
    if(grapple.posed!=3)return;
    struct Impact {unsigned frame;uint16_t power;};
    // Native contact covers the knee entry's initial 20-power beat.
    // The other entries match source 826 kind-13 rows and command-28 markers.
    static constexpr Impact kneeEntry[]={{53,380}},kneeLoop[]={{33,30},{75,30},{104,30}};
    static constexpr Impact armEntry[]={{1,50},{26,50},{52,200}};
    static constexpr Impact armFirst[]={{32,40},{82,60}},armSecond[]={{38,50},{77,50}};
    static constexpr Impact armFinal[]={{90,40},{ArmBlastFlashFrame,500}};
    static constexpr Impact kneeBlast[]={{1,10},{23,20},{47,70},{KneeBlastFlashFrame,500}};
    static constexpr Impact clawKneeBlast[]={{22,30},{47,50},{76,500}};
    static constexpr Impact enhancedClawKneeBlast[]={{22,75},{47,125},{76,1000}};
    // The 680 contact supplies the initial native hit. Original 526
    // publishes the two subsequent damage markers at 70 and 88.
    static constexpr Impact clawArm[]={{70,80},{88,500}};
    static constexpr Impact samuraiArm[]={{16,100},{85,100},{96,800}};
    // World 2693/501 deals 100 at contact, 100 at 24 and 500 at 53.
    static constexpr Impact samuraiCloseHits[]={{1,100},{24,100},{53,500}};
    // Two independent World replays used 570, three 574 loops, two 572
    // loops, then the terminal 578 pair. Entry contact is native already.
    static constexpr Impact clawHoldEntry[]={{24,160}};
    static constexpr Impact clawHoldShort[]={{19,60},{44,40}};
    static constexpr Impact clawHoldLong[]={{10,40},{30,60}};
    static constexpr Impact clawHoldBlast[]={{71,60},{102,500}};
    static constexpr Impact enhancedHoldEntry[]={{24,400}};
    static constexpr Impact enhancedHoldShort[]={{19,150},{44,100}};
    static constexpr Impact enhancedHoldShortLate[]={{19,105},{44,70}};
    static constexpr Impact enhancedHoldLong[]={{10,100},{30,150}};
    static constexpr Impact enhancedHoldLongLate[]={{10,100},{30,105}};
    static constexpr Impact enhancedHoldBlast[]={{71,105},{102,455}};
    // Arioch World action 3699 deals the first 200 at the latch, then
    // again at 30 and 56 in the captured PC-compatible 501 stream.
    static constexpr Impact ariochEntry[]={{1,200},{30,200},{56,200}};
    static constexpr Impact ariochLoop[]={{2,40},{12,40},{22,40},{32,40},{44,40}};
    const Impact* markers=nullptr;
    size_t count=0;
    const auto select=[&](const auto& authored){markers=authored;count=std::size(authored);};
    if(clawHold){
        const bool later=grapple.clawHoldCycles>2;
        switch(clawRole){
            case ClawHoldEntry:select(enhancedHold?enhancedHoldEntry:clawHoldEntry);break;
            case ClawHoldShort:select(enhancedHold?(later?enhancedHoldShortLate:enhancedHoldShort):clawHoldShort);break;
            case ClawHoldLong:select(enhancedHold?(later?enhancedHoldLongLate:enhancedHoldLong):clawHoldLong);break;
            case ClawHoldBlast:select(enhancedHold?enhancedHoldBlast:clawHoldBlast);break;
            default:break;
        }
    }else switch(grapplePhase(pair.variant)){
        case KneeGrabEntry:markers=kneeEntry;count=std::size(kneeEntry);break;
        case KneeGrabLoop:markers=kneeLoop;count=std::size(kneeLoop);break;
        case ArmGrabEntry:markers=armEntry;count=std::size(armEntry);break;
        case ArmGrabFirst:markers=armFirst;count=std::size(armFirst);break;
        case ArmGrabSecond:markers=armSecond;count=std::size(armSecond);break;
        case ArmGrabFinal:markers=armFinal;count=std::size(armFinal);break;
        case KneeBlast:
            if(pair.variant==ClawBlast)select(clawKneeBlast);
            else if(pair.variant==EnhancedClawBlast)select(enhancedClawKneeBlast);
            else select(kneeBlast);
            break;
        case ClawArmPair:case EnhancedClawArmPair:markers=clawArm;count=std::size(clawArm);break;
        case SamuraiArmPair:select(samuraiArm);break;
        case SamuraiClosePair:select(samuraiCloseHits);break;
        case AriochHoldEntry:select(ariochEntry);break;
        case AriochHoldLoop:select(ariochLoop);break;
    }
    const auto playerFrame=at<float>(state(0),0x2680);
    if(pair.variant==ArmGrabEscape&&playerFrame>=92)releasePlayer(true);
    const float impactFrame=arm||blast||claw||samurai||samuraiClose||clawHold||arioch?std::min(pair.frame,playerFrame):pair.frame;
    while(grapple.damageIndex<count&&impactFrame>=markers[grapple.damageIndex].frame){
        const auto impact=markers[grapple.damageIndex++];
        const auto hp=at<uint16_t>(stats(p),0x76);
        unsigned power=impact.power;
        if((pair.variant==AriochHoldEntry||samuraiClose)&&impact.frame==1){
            power-=std::min(power,grapple.entryContactDamage);
        }else if(pair.variant==AriochHoldLoop){
            // A fresh uninterrupted capture held for 12 full-power damage
            // ticks, then 18 at 28 and the remaining ones at 20.
            const unsigned beat=grapple.ariochLoopHits++;
            if(beat>=30)power=20;
            else if(beat>=12)power=28;
        }
        if(hp&&power)damage(p,0,static_cast<uint16_t>(std::min<unsigned>(hp,power)));
        if(!participantsValid()){abortPair("Wounded grapple participant changed during damage.");return;}
        const auto remaining=at<uint16_t>(stats(p),0x76);
        char line[124];snprintf(line,sizeof(line),"%s grapple impact: frame=%u Ryu HP %u -> %u",
            arioch?"Arioch":samurai||samuraiClose?"Samurai":arm?"Right-arm":"Knee",impact.frame,hp,remaining);
        logMessage(line);
        if(!remaining){
            // Native results still sees zero HP immediately. Keep the authored
            // paired presentation through its remaining poses at a lethal stab.
            grapple.playerDefeated=true;
        }
    }
    // Script 533 defeats the attacker at 126. Its partner remains in script
    // 534 through marker 175, including the rest of the fall and release.
    if(detonation&&!pair.hit&&at<float>(state(pair.slot),0x2680)>=(blast?KneeBlastBreakFrame:ArmBlastBreakFrame)){
        issueGrappleBlast(blast?KneeBlastBreakFrame:ArmBlastBreakFrame);
        damage(attacker,0,at<uint16_t>(stats(attacker),0x76));
        if(!participantsValid()){abortPair("Grapple attacker reset during death.");return;}
        pair.hit=at<uint16_t>(stats(attacker),0x76)==0;
        if(!pair.hit){endGrapple("Grapple could not commit native attacker death.",false);return;}
        // Source 502 and 533 use command 83 [18,0,-1000,0,32824] for
        // the same torso category. Native death makes the fatal cut eligible.
        const bool split=Wounds::applyPairedCut(pair.slot,pair.victimGeneration,Wounds::Torso);
        if(!participantsValid()){abortPair("Grapple attacker reset during torso break.");return;}
        if(blast){
            logMessage(split?"Knee self-destruct: native torso break and death at source marker 81.":
                             "Knee self-destruct: native attacker death at source marker 81; torso break unavailable.");
        }else{
            logMessage(split?"Right-arm self-destruct: native torso break and death at source marker 126.":
                             "Right-arm self-destruct: native attacker death at source marker 126; torso break unavailable.");
        }
    }
    if(blast&&!clawHold&&pair.hit&&!pair.playerReleased&&playerFrame>=KneeBlastReleaseFrame){
        releasePlayer(true);
        if(grapple.playerDefeated)actor(0)[0x2846]=1;
    }
    if(samuraiClose){
        if(pair.victimDone&&playerFrame>=variants[SamuraiClosePair].clips[0].frames)
            endGrapple("Samurai close grapple released to native recovery.",true);
        return;
    }
    if(samurai){
        if(!pair.hit&&at<float>(state(pair.slot),0x2680)>=SamuraiArmBlastFrame){
            // Native defeat can release the attacker before its world pose
            // is submitted this tick. The earlier flash owns this origin.
            issueGrappleBlast(SamuraiArmBlastFrame);
            damage(attacker,0,at<uint16_t>(stats(attacker),0x76));
            if(!participantsValid()){abortPair("Samurai grapple attacker reset during its defeat.");return;}
            pair.hit=!at<uint16_t>(stats(attacker),0x76);
            if(!pair.hit){endGrapple("Samurai grapple released: native defeat unavailable.",false);return;}
            pair.victimDone=true;
            releaseGrappleAttacker();
        }
        if(pair.victimReleased&&playerFrame>=variants[SamuraiArmPair].clips[0].frames)
            endGrapple("Grounded samurai grapple released after the fall.",true);
        return;
    }
    if(claw){
        if(!pair.playerReleased&&playerFrame>=variants[pair.variant].clips[0].frames){
            releasePlayer(true);
            if(grapple.playerDefeated)actor(0)[0x2846]=1;
        }
        if(pair.variant==ClawArmPair&&!pair.hit&&at<float>(state(pair.slot),0x2680)>=ClawArmFallDefeatFrame){
            // Shared source 313 applies native defeat at marker 32 after the
            // pair separates. The attacker must never re-enter living AI.
            damage(attacker,0,at<uint16_t>(stats(attacker),0x76));
            if(!participantsValid()){abortPair("Claw grapple attacker reset during the fall.");return;}
            pair.hit=!at<uint16_t>(stats(attacker),0x76);
            if(!pair.hit){endGrapple("Claw grapple released: native defeat unavailable.",false);return;}
        }
        if(pair.victimDone&&pair.playerReleased){
            if(pair.variant==ClawArmPair&&pair.hit){
                auto landing=pairedPositionAt(pair.slot,static_cast<float>(variants[ClawArmPair].clips[1].frames));
                pair.victimGrounded=corpseLandingHeight(attacker,landing,.28f);
                pair.victimLandingPosition=landing;
                if(pair.victimGrounded)placePairedTransform(pair.slot,landing);
                OtAudio::cancel(pair.startedAt);
                grapple={};
                finishPair();
            }else endGrapple("Claw right-arm grapple released at native separation.",true);
        }
        return;
    }
    if(clawHold){
        if(clawRole==ClawHoldBlast){
            if(!pair.hit&&at<float>(state(pair.slot),0x2680)>=ClawHoldDefeatFrame){
                issueGrappleBlast(ClawHoldDefeatFrame);
                damage(attacker,0,at<uint16_t>(stats(attacker),0x76));
                if(!participantsValid()){abortPair("Low claw attacker reset at native defeat.");return;}
                pair.hit=!at<uint16_t>(stats(attacker),0x76);
                if(!pair.hit){endGrapple("Low claw hold released: native defeat unavailable.",false);return;}
                Wounds::applyPairedCut(pair.slot,pair.victimGeneration,Wounds::Torso);
                if(!participantsValid()){abortPair("Low claw attacker reset during the cut.");return;}
                if(!enhancedHold){
                    pair.victimDone=true;
                    releaseGrappleAttacker();
                }
            }
            if(enhancedHold){
                if(!pair.playerReleased&&playerFrame>=ClawHoldReleaseFrame){
                    releasePlayer(true);
                    if(grapple.playerDefeated)actor(0)[0x2846]=1;
                }
                if(pair.hit&&pair.victimDone&&pair.playerReleased){
                    const auto& clip=variants[pair.variant].clips[1];
                    auto landing=pairedPositionAt(pair.slot,static_cast<float>(clip.frames));
                    pair.victimGrounded=corpseLandingHeight(attacker,landing,.28f);
                    pair.victimLandingPosition=landing;
                    if(pair.victimGrounded)placePairedTransform(pair.slot,landing);
                    OtAudio::cancel(pair.startedAt);
                    grapple={};
                    finishPair();
                }
            }else if(pair.victimReleased&&playerFrame>=ClawHoldReleaseFrame)
                endGrapple("Low claw self-destruct released after the authored fall.",true);
            return;
        }
        const auto& current=variants[pair.variant];
        if(pair.frame<current.duration()||!pair.victimDone||playerFrame<current.clips[0].frames)return;
        if(clawRole==ClawHoldEscape){
            endGrapple("Low claw hold released after the break.",true);
            return;
        }
        const auto cycles=grapple.clawHoldCycles;
        unsigned next=ClawHoldBlast;
        if(!grapple.playerDefeated&&grapple.resistance>=4)next=ClawHoldEscape;
        else if(enhancedHold&&cycles<4)next=cycles%2?ClawHoldShort:ClawHoldLong;
        else if(!enhancedHold&&cycles<5)next=cycles<3?ClawHoldShort:ClawHoldLong;
        const std::array roots{positionOf(p),positionOf(attacker)};
        if(grapple.playerDefeated&&next!=ClawHoldBlast){
            endGrapple("Low claw hold completed the lethal paired pose.",false);
            return;
        }
        const auto nextVariant=next+(enhancedHold?EnhancedClawHoldOffset:0u);
        if(!playGrapplePhase(nextVariant,roots)){
            endGrapple("Low claw hold released: next paired pose obstructed.",false);
            return;
        }
        ++grapple.clawHoldCycles;
        return;
    }
    if(arioch){
        const auto& current=variants[pair.variant];
        if(pair.variant==AriochHoldEscape){
            if(!pair.playerReleased&&playerFrame>=current.clips[0].frames)releasePlayer(true);
            if(pair.victimDone&&pair.playerReleased&&pair.frame>=current.duration())
                endGrapple("Arioch hold: source release completed for both living participants.",true);
            return;
        }
        // As in the original, breakout can replace the first hold at the
        // end of its entry or leave the repeat at the next completed beat.
        const bool escape=!grapple.playerDefeated&&grapple.resistance>=3;
        const bool complete=pair.frame>=current.duration()&&pair.victimDone&&playerFrame>=current.clips[0].frames;
        if(!complete&&!(escape&&pair.variant==AriochHoldLoop&&playerFrame>=2))return;
        if(grapple.playerDefeated){
            endGrapple("Arioch hold: completed the last paired pose after lethal damage.",false);
            return;
        }
        const auto next=escape?AriochHoldEscape:AriochHoldLoop;
        const std::array roots{positionOf(p),positionOf(attacker)};
        if(!playGrapplePhase(next,roots))
            endGrapple("Arioch hold released: next paired pose obstructed.",true);
        return;
    }
    const auto& phase=variants[pair.variant];
    const bool kneeEscape=!grapple.playerDefeated&&grapplePhase(pair.variant)==KneeGrabLoop&&grapple.resistance>=(sai?3u:GrappleEscapeThreshold);
    if(!kneeEscape&&(pair.frame<phase.duration()||!pair.victimDone||
       (!pair.playerReleased&&playerFrame<std::min(phase.duration(),phase.clips[0].frames))))return;
    if(detonation){finishPair();return;}
    if(grapple.playerDefeated&&!arm){
        endGrapple("Knee grapple completed its lethal paired pose.",false);return;
    }
    if(pair.variant==ArmGrabEscape){endGrapple("Right-arm grapple released: escaped.",true);return;}
    if(grapplePhase(pair.variant)==KneeGrabEscape||grapplePhase(pair.variant)==KneeGrabThrow){
        endGrapple(grapplePhase(pair.variant)==KneeGrabEscape?"Knee grapple released: escaped.":"Knee grapple released: throw complete.",true);
        return;
    }
    // Source 1005 repeats in solo play until the receiver escapes or dies.
    // The 1007 throw tests both a second player and the receiver's death.
    unsigned next=sai?(kneeEscape?SaiGrabEscape:SaiGrabLoop):(kneeEscape?KneeGrabEscape:KneeGrabLoop);
    if(arm){
        // Native 1010 / 4108 is a living escape before the blast. The
        // second hold ends after the source condition's 183-tick cutoff.
        next=!grapple.playerDefeated&&pair.variant==ArmGrabFirst&&grapple.resistance>=GrappleEscapeThreshold&&variants[ArmGrabEscape].loaded?
            ArmGrabEscape:pair.variant+1;
    }
    const std::array roots{positionOf(p),positionOf(attacker)};
    if(!playGrapplePhase(next,roots))
        endGrapple("Wounded grapple released: next paired pose obstructed.",false);
}
static bool severHeadWithImpact(Byte* victim,unsigned slot,bool crushed) {
    if(slot==0||slot>=64||victim!=actor(slot)||!humanoid(victim)||!victim[0x284d])return false;
    const auto generation=ActorLifetime::generation(slot);
    const auto model=at<Byte*>(victim,0x26e8);
    const auto resource=at<uintptr_t>(victim,0x26d0);
    const auto kind=at<uint16_t>(victim,0x2810);
    const auto index=victim[0x288c];
    const auto profile=Wounds::profileForModel(model,kind);
    HeadRule rule;
    bool cut=false;
    if(profile&&headRule(victim,*profile,rule)) {
        if(ActorLifetime::generation(slot)!=generation)return false;
        const auto previous=crushed?at<Byte*>(base,0xdb2c30):nullptr;
        {
            Wounds::ScopedSeverEffect spray(Wounds::hasGreenBlood(kind));
            severPart(victim,1,0,0);
        }
        // A reset inside the native effect ends this request before consulting
        // its replacement model or acquiring a new head-wound lease.
        if(ActorLifetime::generation(slot)!=generation||!humanoid(victim)||
           at<Byte*>(victim,0x26e8)!=model||at<uintptr_t>(victim,0x26d0)!=resource||
           at<uint16_t>(victim,0x2810)!=kind||victim[0x288c]!=index)return false;
        auto original=modelNode(model+16,0),wounded=modelNode(model+16,rule.body);
        cut=original&&wounded&&!original[0xed]&&wounded[0xed]&&!victim[0x284d];
        if(cut) {
            auto& w=headWounds[slot];w=HeadWound{};headWoundSlots.set(slot);
            w.generation=generation;
            w.index=index;w.resource=resource;w.model=model;w.kind=kind;
            w.chest=original;w.wounded=wounded;w.head=modelNode(model+16,1);
            w.fragment=modelNode(model+16,rule.fragment);
            w.seam=rule.seam==0xffff?nullptr:modelNode(model+16,rule.seam);
            if(crushed&&readable(w.fragment,0x130)){
                const auto list=at<Byte*>(base,0xdb2c30);
                if(list!=previous&&readable(list,24)){
                    auto effect=at<Byte*>(list,16);
                    auto geometry=at<Byte*>(w.fragment,0x128);
                    if(readable(effect,0x1d0)&&geometry&&Wounds::nativeDetachedNode(effect+0xa0,effect,victim,geometry)){
                        w.crushedEffect=effect;w.crushedGeometry=geometry;
                    }
                }
            }
            updateHeadWound(slot);
            if(readable(w.head,64)&&readable(w.chest,64))
                Ng2Blood::cut(slot,generation,reinterpret_cast<uintptr_t>(model),Wounds::PartCount,
                             reinterpret_cast<const float*>(w.head+0x30),reinterpret_cast<const float*>(w.chest),
                             false,nullptr,crushed,Wounds::hasGreenBlood(kind));
        }
    }
    return cut;
}
static bool severHead(Byte* victim,unsigned slot){return severHeadWithImpact(victim,slot,false);}
static bool severFatalAerialHead(Byte* victim,unsigned slot) {
    if(!ready||at<uint16_t>(victim,0x2810)!=14)return false;
    const auto generation=ActorLifetime::generation(slot);
    if(!severHead(victim,slot)||ActorLifetime::generation(slot)!=generation)return false;
    // Source animation 820:502 severs immediately and writes zero health in
    // the entry. Let native HP, defeat and essence handling own this result.
    const auto hp=at<uint16_t>(stats(victim),0x76);
    if(hp)damage(victim,0,hp);
    return ActorLifetime::generation(slot)==generation;
}
static bool severLivingHead(Byte* victim,unsigned slot) {
    const auto kind=at<uint16_t>(victim,0x2810);
    if(!ready||!at<uint16_t>(stats(victim),0x76))return false;
    if((kind!=92||!variants[MechHeadVariant].loaded)&&
       (kind!=77||!variants[AriochHeadVariant].loaded))return false;
    return severHead(victim,slot);
}
static void notePairedCut() {
    pair.cutShown=true;
    // Dedicated Enma pairs already carry the original cut/contact cue mix.
    if(pair.variant>=DabilahroCatHeadVariant&&pair.variant<=DabilahroArioHeadVariant)return;
    const auto frame=static_cast<unsigned>(pair.frame);
    if(frame==pair.lastCutAudioFrame)return;
    pair.lastCutAudioFrame=frame;
    OtAudio::sever(variants[pair.variant].cameraAction,frame,pair.startedAt);
}
static bool applyPairedHead() {
    if(pair.headApplied)return true;
    pair.headApplied=true;
    const bool crushed=bluntOtWeapon(pair.playerWeapon);
    const bool cut=pair.victimKind==33?Wounds::applyPairedCut(pair.slot,pair.victimGeneration,Wounds::Head,CutStyle::Standard,crushed):
        severHeadWithImpact(actor(pair.slot),pair.slot,crushed);
    if(!participantsValid()){abortPair("Finisher canceled: actor reset during native head effect.");return false;}
    if(cut)notePairedCut();
    logMessage(cut?(crushed?"Finisher head impact: blunt gore burst.":"Finisher head cut: native wound variant and detached part activated."):
                   "Finisher head cut skipped: unsupported or already severed model.");
    return true;
}
static bool pairedHeadReady() {
    return pair.victimKind==33?Wounds::pairedCutReady(pair.slot,Wounds::Head):
        nativeHeadCutAvailable(pair.slot);
}

static const std::array<OtCut,3>* recordedOtCuts(unsigned variant) {
    // World 1369 / 1373 publish these two cuts on the generic receiver.
    // The remaining rows use the corresponding receiver's wire commands
    // and observed wound transitions. A mech foot uses its own fragment.
    using namespace Wounds;
    static constexpr std::array<OtCut,3> lunarArm{{{2,LeftLeg},{49,Head},{}}};
    static constexpr std::array<OtCut,3> lunarKnee{{{17,Head},{59,RightLeg},{}}};
    static constexpr std::array<OtCut,3> mechSwordArm{{
        {1,LeftLeg,CutStyle::MechFoot},{62,Head},{120,Torso,CutStyle::MechBody}}};
    static constexpr std::array<OtCut,3> mechSwordHead{{{124,Torso,CutStyle::MechBody},{},{}}};
    static constexpr std::array<OtCut,3> mechLunarArm{{
        {2,LeftLeg,CutStyle::MechFoot},{42,Head},{124,Torso,CutStyle::MechBody}}};
    static constexpr std::array<OtCut,3> mechLunarHead{{
        {2,RightArm,CutStyle::MechForearm},{156,Torso,CutStyle::MechBody},{}}};
    static constexpr std::array<OtCut,3> mechDualArm{{{66,Head},{112,Torso,CutStyle::MechBody},{}}};
    static constexpr std::array<OtCut,3> mechDualHead{{
        {2,LeftLeg,CutStyle::MechFoot},{118,Torso,CutStyle::MechBody},{}}};
    static constexpr std::array<OtCut,3> mechFlailArm{{
        {2,LeftLeg,CutStyle::MechFoot},{57,Head},{109,Torso,CutStyle::MechBody}}};
    static constexpr std::array<OtCut,3> mechFlailHead{{
        {2,LeftLeg,CutStyle::MechFoot},{123,Torso,CutStyle::MechBody},{}}};
    static constexpr std::array<OtCut,3> catLunarArm{{{2,LeftForearm,CutStyle::CatForearm},{},{}}};
    static constexpr std::array<OtCut,3> ariochLunarArm{{{2,LeftForearm,CutStyle::ArioForearm},{},{}}};
    static constexpr std::array<OtCut,3> fiendLunarHead{{{2,LeftLeg},{},{}}};
    static constexpr std::array<OtCut,3> gallaLunarArm{{{3,LeftLeg},{43,RightArm},{}}};
    static constexpr std::array<OtCut,3> gallaLunarHead{{{3,RightArm},{},{}}};
    static constexpr std::array<OtCut,3> gallaDualArm{{{66,Head},{},{}}};
    static constexpr std::array<OtCut,3> gallaDualHead{{{1,LeftLeg},{},{}}};
    static constexpr std::array<OtCut,3> gallaFlailArm{{{2,LeftLeg},{59,Head},{}}};
    static constexpr std::array<OtCut,3> gallaFlailHead{{{2,LeftLeg},{},{}}};
    static constexpr std::array<OtCut,3> catDualArm{{{4,Head},{10,LeftLeg},{41,RightLeg}}};
    static constexpr std::array<OtCut,3> catDualHead{{{2,RightArm,CutStyle::CatForearm},{27,RightLeg},{37,LeftLeg}}};
    static constexpr std::array<OtCut,3> ariochDualArm{{
        {10,LeftLeg},{40,RightArm,CutStyle::ArioForearm},{40,LeftForearm,CutStyle::ArioForearm}}};
    static constexpr std::array<OtCut,3> ariochDualHead{{
        {2,RightArm,CutStyle::ArioForearm},{27,RightLeg},{37,LeftLeg}}};
    static constexpr std::array<OtCut,3> fiendFlailArm{{{2,LeftLeg},{57,Head},{}}};
    static constexpr std::array<OtCut,3> catFlailHead{{
        {2,RightArm,CutStyle::CatForearm},{19,LeftForearm,CutStyle::CatForearm},{}}};
    static constexpr std::array<OtCut,3> ariochFlailHead{{{2,RightArm,CutStyle::ArioForearm},{19,LeftForearm,CutStyle::ArioForearm},{}}};
    switch(variant){
    case LunarArmVariant:return &lunarArm;
    case LunarKneeVariant:return &lunarKnee;
    case MechArmVariant:return &mechSwordArm;
    case MechHeadVariant:return &mechSwordHead;
    case LunarMechArmVariant:return &mechLunarArm;
    case LunarMechHeadVariant:return &mechLunarHead;
    case DualMechArmVariant:return &mechDualArm;
    case DualMechHeadVariant:return &mechDualHead;
    case FlailMechArmVariant:return &mechFlailArm;
    case FlailMechHeadVariant:return &mechFlailHead;
    case LunarCatArmVariant:return &catLunarArm;
    case LunarArioArmVariant:return &ariochLunarArm;
    case LunarCatHeadVariant:case LunarArioHeadVariant:return &fiendLunarHead;
    case LunarGallaArmVariant:return &gallaLunarArm;
    case LunarGallaHeadVariant:return &gallaLunarHead;
    case DualGallaArmVariant:return &gallaDualArm;
    case DualGallaHeadVariant:return &gallaDualHead;
    case FlailGallaArmVariant:return &gallaFlailArm;
    case FlailGallaHeadVariant:return &gallaFlailHead;
    case DualCatArmVariant:return &catDualArm;
    case DualCatHeadVariant:return &catDualHead;
    case DualArioArmVariant:return &ariochDualArm;
    case DualArioHeadVariant:return &ariochDualHead;
    case FlailCatArmVariant:case FlailArioArmVariant:return &fiendFlailArm;
    case FlailCatHeadVariant:return &catFlailHead;
    case FlailArioHeadVariant:return &ariochFlailHead;
    default:return enmaEvents(variant);
    }
}

static void reportUnavailableOtCut(Wounds::Part part,unsigned frame) {
    if(!logMessage)return;
    char line[160];
    std::snprintf(line,sizeof(line),"Finisher cut unavailable: clip=%u kind=%u slot=%u frame=%u part=%s",
                  variants[pair.variant].source[1],pair.victimKind,pair.slot,frame,Wounds::partProfiles[part].name);
    logMessage(line);
}

static unsigned finisherFatalFrame(const Variant& variant) {
    auto frame=variant.fatalFrame();
    // Hold native defeat through the last source cut so the receiver cannot
    // recycle before the paired pose presents it.
    if(const auto cuts=recordedOtCuts(pair.variant))
        for(const auto& cut:*cuts)frame=std::max(frame,cut.frame);
    return frame;
}

static void applyPairedSevers(const Variant& variant) {
    const bool crushed=bluntOtWeapon(pair.playerWeapon);
    if(const auto events=recordedOtCuts(pair.variant)){
        const bool required=enmaEvents(pair.variant)!=nullptr;
        for(unsigned i=0;i<events->size();++i){
            const auto& cut=(*events)[i];
            if(!cut.frame||pair.frame<cut.frame)break;
            if(pair.limbEvents&(1u<<i))continue;
            pair.limbEvents|=static_cast<uint8_t>(1u<<i);
            bool applied;
            if(cut.part==Wounds::Head){
                if(!required&&!pairedHeadReady()){
                    if(actor(pair.slot)[0x284d])reportUnavailableOtCut(cut.part,cut.frame);
                    continue;
                }
                if(!applyPairedHead())return;
                applied=pair.victimKind==33?(Wounds::woundMask(pair.slot)&1)!=0:currentHeadWound(pair.slot);
            }else{
                if(!required&&!Wounds::pairedCutReady(pair.slot,cut.part,cut.style)){
                    if(!(Wounds::woundMask(pair.slot)&(1u<<Wounds::partProfiles[cut.part].category)))
                        reportUnavailableOtCut(cut.part,cut.frame);
                    continue;
                }
                applied=Wounds::applyPairedCut(pair.slot,pair.victimGeneration,cut.part,cut.style,crushed);
                if(!participantsValid()){abortPair("Finisher canceled: actor reset during authored Enma effect.");return;}
                if(applied)notePairedCut();
            }
            if(!applied&&required){abortPair("Finisher canceled: authored Enma cut did not publish.");return;}
            if(!applied&&!(Wounds::woundMask(pair.slot)&(1u<<Wounds::partProfiles[cut.part].category)))
                reportUnavailableOtCut(cut.part,cut.frame);
        }
        return;
    }
    static constexpr Wounds::Part parts[]{Wounds::RightLeg,Wounds::LeftLeg,Wounds::RightArm,Wounds::LeftArm};
    for(unsigned i=0;i<std::size(parts);++i) {
        const unsigned marker=variant.limbFrames[parts[i]];
        if(!marker||pair.frame<marker||(pair.limbEvents&(1u<<i)))continue;
        pair.limbEvents|=static_cast<uint8_t>(1u<<i);
        const auto part=parts[i];
        if(pair.fittedReceiver&&!Wounds::pairedCutReady(pair.slot,part)){
            if(!(Wounds::woundMask(pair.slot)&(1u<<Wounds::partProfiles[part].category)))
                reportUnavailableOtCut(part,marker);
            continue;
        }
        const bool cut=Wounds::applyPairedCut(pair.slot,pair.victimGeneration,part,CutStyle::Standard,crushed);
        if(!participantsValid()){abortPair("Finisher canceled: actor reset during authored limb effect.");return;}
        if(cut)notePairedCut();
        else if(!(Wounds::woundMask(pair.slot)&(1u<<Wounds::partProfiles[part].category)))
            reportUnavailableOtCut(part,marker);
    }
    if(variant.earlyHeadFrame&&pair.frame>=variant.earlyHeadFrame&&!pair.headApplied&&
       (!pair.fittedReceiver||pairedHeadReady())){
        if(!applyPairedHead())return;
        if(pair.variant==DabilahroArioKneeVariant&&!currentHeadWound(pair.slot)){
            abortPair("Arioch OT stopped: original head could not detach safely.");return;
        }
    }
    if(variant.earlyTorsoFrame&&pair.frame>=variant.earlyTorsoFrame&&!pair.torsoApplied){
        if(!currentHeadWound(pair.slot)||!Wounds::applyPairedAriochTorso(pair.slot,pair.victimGeneration)){
            abortPair("Arioch OT stopped: original live torso could not detach safely.");return;
        }
        if(!participantsValid()){abortPair("Arioch OT ended: actor reset during native torso effect.");return;}
        pair.torsoApplied=true;
        notePairedCut();
    }
}
static bool readOtImpactSocket(const Variant& variant,Wounds::ImpactSocket& socket) {
    const auto readLimb=[&](uint8_t mask){
        return Wounds::readImpactSocket(pair.slot,pair.victimGeneration,pair.victimModel,mask,socket);
    };
    if(readLimb(pair.entryWound&variant.wound))return true;
    if(variant.wound!=1&&readLimb(pair.entryWound))return true;
    if(currentHeadWound(pair.slot)){
        const auto& head=headWounds[pair.slot];
        if(readable(head.head,64)&&readable(head.chest,64)){
            socket.part=Wounds::PartCount;
            memcpy(socket.basis.data(),head.chest,64);
            memcpy(socket.position.data(),head.head+0x30,12);
            return true;
        }
    }
    return variant.wound==1&&readLimb(pair.entryWound);
}
static void strike() {
    if(!pair.active)return;
    RenderProfile::Scope profile(RenderProfile::PairImpact);
    if(!participantsValid()){abortPair("Finisher impact canceled: actor lifetime changed.");return;}
    const unsigned impact=pair.pendingImpact;
    pair.pendingImpact=0;
    auto victim=actor(pair.slot);
    const unsigned before=at<uint16_t>(stats(victim),0x76);
    const auto& variant=variants[pair.variant];
    const bool crushed=bluntOtWeapon(pair.playerWeapon);
    if(!variant.fatalOnPairStart&&variant.headOnImpact&&
       (!pair.fittedReceiver||pairedHeadReady())&&!applyPairedHead())return;
    // Save the owned socket while the receiver is alive. A successful new
    // sever already emits the opening burst, including torso cuts on defeat.
    Wounds::ImpactSocket impactSocket;
    const bool haveImpactSocket=before&&!pair.cutShown&&readOtImpactSocket(variant,impactSocket);
    auto result=damage(victim,0,static_cast<uint16_t>(before));
    if(!participantsValid()){abortPair("Finisher impact ended: actor reset during native damage.");return;}
    if(variant.torsoOnImpact&&!at<uint16_t>(stats(victim),0x76)){
        // The shared pair still finishes on rigs without a fitted torso cap.
        const bool cut=Wounds::applyPairedCut(pair.slot,pair.victimGeneration,Wounds::Torso,CutStyle::Standard,crushed);
        if(!participantsValid()){abortPair("Finisher impact ended: actor reset during native torso effect.");return;}
        if(cut)notePairedCut();
    }
    if(haveImpactSocket&&!pair.cutShown&&!at<uint16_t>(stats(victim),0x76)){
        Ng2Blood::cut(pair.slot,pair.victimGeneration,pair.victimModel,impactSocket.part,
                     impactSocket.position.data(),impactSocket.basis.data(),false,
                     impactSocket.part==Wounds::PartCount?nullptr:impactSocket.normal.data(),
                     crushed,Wounds::hasGreenBlood(pair.victimKind));
    }
    pair.hit=true;
    char line[160];
    snprintf(line,sizeof(line),"Finisher impact: frame=%u slot=%u hp=%u -> %u result=%u",impact,pair.slot,before,
             at<uint16_t>(stats(victim),0x76),result);
    logMessage(line);
}
static void finishPair() {
    if(!pair.active||!pair.hit)return;
    RenderProfile::Scope profile(RenderProfile::PairRelease);
    if(!participantsValid()){abortPair("Finisher completion canceled: actor lifetime changed.");return;}
    auto victim=actor(pair.slot);
    if(!pair.active||!participantsValid())return;
    const bool armGrapple=armGrappleActive();
    const bool kneeBlast=grapplePhase(pair.variant)==KneeBlast;
    const bool defeatedInArmBlast=armGrapple&&grapple.playerDefeated;
    pair.active=false;
    releasePlayer(true);
    if(defeatedInArmBlast&&playerValid())actor(0)[0x2846]=1;
    if(!victimValid())return;
    at<float>(victim,0x2804)=1.0f;
    // Use the receiver's own native death/cleanup action.
    if(!at<uint16_t>(stats(victim),0x76)) {
        auto& c=corpses[pair.slot];c=Corpse{};corpseSlots.set(pair.slot);c.slot=pair.slot;c.variant=pair.variant;
        c.grounded=pair.victimGrounded;
        c.terminalPublished=pair.victimDone;
        c.generation=pair.victimGeneration;c.kind=pair.victimKind;
        c.index=pair.victimIndex;c.solver=pair.victimSolver;
        c.resource=pair.victimResource;c.model=pair.victimModel;c.rotation=pair.rotation;
        const auto& clip=variants[pair.variant].clips[1];
        const bool terminalOt=c.terminalPublished&&!grappleVariant(pair.variant)&&!clip.root.empty();
        if(c.grounded)c.position=pair.victimLandingPosition;
        else{
            // Native damage/results can rewrite the actor after the final
            // pose publishes. Start cleanup at the owned animation endpoint.
            c.position=terminalOt?pairedPosition(pair.slot,clip.frames-1):positionOf(victim);
            c.grounded=corpseLandingHeight(victim,c.position,0.28f);
        }
        if(terminalOt)placePairedTransform(pair.slot,c.position);
        setCombatAction(static_cast<uint16_t>(pair.slot),pair.victimDeathAction);
        if(heldCorpse(pair.slot)&&c.grounded)alignCorpse(pair.slot);
    }
    else victim[0x2846]=1;
    if(!victimValid())return;
    if(armGrapple){
        logMessage(defeatedInArmBlast?"Right-arm grapple released: attacker finished after Ryu's defeat.":
                                     "Right-arm grapple released: attacker finished and Ryu regained control.");
        return;
    }
    if(pair.variant==ClawArmPair){
        logMessage(corpses[pair.slot].grounded?"Claw self-destruct: terminal pose handed off on verified floor.":
                                              "Claw self-destruct: terminal pose handed off to native death.");
        return;
    }
    if(kneeBlast){
        logMessage(corpses[pair.slot].grounded?"Knee self-destruct completed: native corpse grounded.":
                                              "Knee self-destruct completed: native corpse cleanup.");
        return;
    }
    char line[160];
    const auto& variant=variants[pair.variant];
    snprintf(line,sizeof(line),"Finisher %u complete: slot=%u poses=%u/%u hp=%u elapsed_ms=%llu floor=%s corpse_pose=%s",++finished,pair.slot,
             variant.clips[0].frames,variant.clips[1].frames,at<uint16_t>(stats(victim),0x76),
             static_cast<unsigned long long>(GetTickCount64()-pair.startedAt),corpses[pair.slot].grounded?"terrain":"settling",
             corpses[pair.slot].renderCount?"retained":"solver");
    logMessage(line);
}
static void finishCompletedOt() {
    if(!pair.active||!pair.playerReleased||!pair.victimDone)return;
    const auto& variant=variants[pair.variant];
    if(!grappleActive()&&variant.endFrame&&pair.frame<variant.endFrame)return;
    finishPair();
}
static void combatResults() {
    // The native player results pass recognizes a positive-to-zero HP
    // transition. Publish the staged impact after its pose is evaluated
    // and before this pass observes the result.
    if(pair.active&&(playerActionContext(actor(0))||(grappleActive()&&grapple.playerDefeated))){
        if(grappleActive())updateGrapple();
        else if(pair.pendingImpact)strike();
    }
    originalCombatResults();
    finishCompletedOt();
}
static bool stockDragonSwordGroundStab(Byte* a,uint16_t motion){
    if(a!=actor(0)||!humanoid(a)||at<uint16_t>(a,0x2810)!=0||motion!=StockGroundStabMotion||
       at<uint16_t>(a,0x2818)!=626||!Wounds::dragonSwordKind(at<uint16_t>(base,0xd63080)))
        return false;
    return stockGroundStabEntry(626,actionRecord(a,626));
}
static void restoreGroundStabGrip(Byte* a,Byte* s,uint16_t motion){
    if(!stockDragonSwordGroundStab(a,motion))return;
    constexpr size_t stockWords=132,startupWords=5;
    constexpr std::array<uint16_t,3> drawSword{13,0,0};
    const auto script=at<uint16_t*>(s,0x25d0);
    const auto bytes=reinterpret_cast<Byte*>(script);
    if(!script||script!=at<uint16_t*>(s,0x25e8)||!readable(bytes,stockWords*sizeof(uint16_t)))return;
    // Ryu bank 89, script 418. The original first weapon request arrives at
    // frame 16 for the stab hit. Bring the drawn sword forward using the same
    // native inventory-slot command as other stock sword openings.
    uint32_t hash=2166136261u;
    for(size_t i=0;i<stockWords*sizeof(uint16_t);++i)hash=(hash^bytes[i])*16777619u;
    if(hash!=0xcc553482u)return;
    static auto armed=[script,drawSword](){
        std::array<uint16_t,stockWords+drawSword.size()> result{};
        auto out=std::copy_n(script,startupWords,result.begin());
        out=std::copy(drawSword.begin(),drawSword.end(),out);
        std::copy_n(script+startupWords,stockWords-startupWords,out);
        return result;
    }();
    at<uint16_t*>(s,0x25d0)=at<uint16_t*>(s,0x25e8)=armed.data();
}
static void initializeMotion() {
    auto a=at<Byte*>(base,0x37fddd0),s=at<Byte*>(base,0x37fdd80);
    const auto initializingSlot=ActorLifetime::slotOf(a);
    const auto initializingGeneration=ActorLifetime::generation(initializingSlot);
    const auto initializingModel=at<uintptr_t>(a,0x26e8);
    uint16_t motion=at<uint16_t>(a,0x2824);
    if(recoveryPending&&a==actor(0)) {
        recoveryPending=false;
        const auto& prior=variants[recoveryVariant].clips[0];
        // Arm 534 releases at 175 although its raw curve lasts 184 frames.
        // Blend from the sample actually published at release, also after a
        // lethal stab; zero HP must never require an intervening upright pose.
        const auto releaseFrame=recoveryFrame;
        if(ActorLifetime::generation(0)==recoveryGeneration&&at<uintptr_t>(a,0x26e8)==recoveryModel&&
           at<uint16_t>(a,0x2818)==recoveryAction&&
           at<uint16_t>(s,0x25f6)==prior.script[1]&&at<float>(s,0x2680)>=releaseFrame) {
            // Request the native pose blend before the selected recovery or
            // prone action initializes. Native input/death handling stays live.
            s[0x2999]=2;at<uint16_t>(s,0x2996)=8;a[0x2848]=1;
        }
    }
    originalInit();
    if(initializingSlot<64&&(ActorLifetime::generation(initializingSlot)!=initializingGeneration||at<uintptr_t>(a,0x26e8)!=initializingModel)){
        if(pair.active&&!participantsValid())abortPair("Finisher canceled: actor reset during motion initialization.");
        return; // The saved motion/state belong to the callback's old actor.
    }
    if(pair.active && !participantsValid()){abortPair("Finisher canceled: actor resources changed.");return;}
    if(!pair.active&&a==actor(0)) {
        bool groundRequest=false;
        uint64_t rejected=0;
        int target=takeFinisherTarget(a,motion,&groundRequest,&rejected);
        RenderProfile::Scope entryProfile(RenderProfile::PairEntry,target>0);
        while(target>0){
            bool fittedReceiver=false;
            const unsigned variantIndex=variantFor(static_cast<unsigned>(target),motion,&fittedReceiver);
            if(variantIndex==NoVariant)break;
            capturePair(static_cast<unsigned>(target),variantIndex,fittedReceiver);
            auto v=actor(pair.slot);
            memcpy(pair.rotation.data(),a,pair.rotation.size());
            // Both source clips share one forward axis. Face the selected target
            // even when the neutral heavy attack has not auto-turned yet.
            float dx=at<float>(v,0x8c0)-at<float>(a,0x8c0);
            float dz=at<float>(v,0x8c8)-at<float>(a,0x8c8);
            if(!(std::hypot(dx,dz)>0.01f)) {
                dx=at<float>(a,0x20);dz=at<float>(a,0x28);
            }
            pair.origin=positionOf(a);
            const bool imported=importedVariant(variantIndex);
            const bool groundedReceiver=groundRequest||supportsFeet(v);
            double preflightMs=0;
            if(imported||groundedReceiver||fittedReceiver){
                const auto preflightStart=RenderProfile::now();
                const bool fits=fitFinisherTerrain(pair,dx,dz);
                preflightMs=pairPreflightMilliseconds(preflightStart);
                if(!fits){
                    // Each failed placement retires one slot for this input.
                    // A farther wounded actor can still have a supported route.
                    rejected|=uint64_t{1}<<static_cast<unsigned>(target);
                    target=choosePrioritizedTarget(motion,rejected,groundRequest);
                    if(target>0)continue;
                    logMessage("Finisher terrain: no supported paired path; native heavy attack retained.");
                    return;
                }
                if(!participantsValid())return;
            }else facePair(dx,dz);
            if(RenderProfile::enabled&&variantIndex==FlailArmVariant&&pair.playerWeapon==FlailWeapon&&
               Wounds::woundMask(pair.slot)==2){
                const char* obstruction=nullptr;
                const auto preview=previewFlailArmEntry(pair,&obstruction);
                if(!participantsValid())return;
                char line[220];
                if(preview){
                    snprintf(line,sizeof(line),"Flail entry preview: slot=%u held_receiver_shift=%.3f approach_receiver_shift=%.3f approach_player_handoff_shift=%.3f",
                        pair.slot,preview->originalReceiverShift,preview->approachReceiverShift,preview->playerHandoffShift);
                }else snprintf(line,sizeof(line),"Flail entry preview: slot=%u original approach blocked by %s.",pair.slot,obstruction);
                logMessage(line);
            }
            if(imported||alternateSwordOtWeapon(pair.playerWeapon)||motion==StockGroundStabMotion)
                pair.playerMotion=motion;
            pair.active=true;
            pair.headApplied=variants[variantIndex].wound==1;
            at<float>(a,0x2804)=1.0f;
            if(imported||groundedReceiver||fittedReceiver)placePairedTransform(pair.slot,pairedPosition(pair.slot,0));
            else{
                memcpy(v,pair.rotation.data(),pair.rotation.size());
                memcpy(v+0x8c0,a+0x8c0,0x30);
            }
            resetPosition(static_cast<uint16_t>(pair.slot));
            if(!participantsValid()){
                // Neither actor has entered its private motion yet.
                pair.active=false;cooldown=45;
                logMessage("Finisher canceled: actor reset during target placement.");
                return;
            }
            at<uint16_t>(v,0x2824)=51;v[0x2846]=1;at<float>(v,0x2804)=1;
            const auto& variant=variants[pair.variant];
            char line[192];snprintf(line,sizeof(line),"Finisher started: slot=%u hp=%u clips=%u/%u%s action=%u motion=%u kind=%u terrain_ms=%.3f%s",pair.slot,
                at<uint16_t>(stats(v),0x76),variant.source[0],variant.source[1],
                groundRequest?" grounded":"",at<uint16_t>(a,0x2818),motion,pair.victimKind,preflightMs,
                fittedReceiver?" fitted_receiver=1":"");
            logMessage(line);
            break;
        }
    }
    if(!protectedActor(a)){
        restoreGroundStabGrip(a,s,motion);
        WoundedBehavior::initializeMotion(a,s);
        initializeFiendMotion(a,s);
    }
    if(protectedActor(a)) {
        const bool player=a==actor(0);
        const auto& clip=variants[pair.variant].clips[player?0:1];
        if((gallaVariant(pair.variant)||grappleActive()||importedVariant(pair.variant)||pair.fittedReceiver)&&s[0x2691]!=clip.mode){
            abortPair("Paired animation canceled: native solver layout changed.");
            return;
        }
        publishPoseLease(player?0:pair.slot,pair.variant);
        auto script=player&&!grappleActive()
            ? variants[pair.variant].clips[0].weaponScript.data()
            : variants[pair.variant].clips[player?0:1].script.data();
        at<uint16_t*>(s,0x25d0)=script;at<uint16_t*>(s,0x25e8)=script;
        if(!player){pair.begun=true;pair.victimSolver=s[0x2691];}
    }
}
static void* lookup(uint8_t slot,int16_t id) {
    RenderProfile::Scope profile(RenderProfile::LookupTotal);
    if(auto pose=WoundedBehavior::lookup(slot,id))return pose;
    if(auto pose=lookupFiendMotion(slot,id))return pose;
    if(slot<poseLeases.size()) {
        const auto leased=[&](unsigned i){
            return (poseLeases[slot][i/64].load(std::memory_order_acquire)&leaseBit(i))!=0;
        };
        if(id==PrivatePose::CombinedKneeCollapse&&leased(CombinedCollapseLease))
            return combinedCollapseClip.bytes.data()+32;
        if(id==PrivatePose::ClawCombinedKneeCollapse&&leased(ClawCombinedCollapseLease))
            return clawCombinedCollapseClip.bytes.data()+32;
        for(unsigned word=0;word<PoseLeaseWords;++word){
            const auto bits=poseLeases[slot][word].load(std::memory_order_acquire);
            if(!bits)continue;
            const unsigned end=std::min((word+1)*64,NoVariant);
            for(unsigned i=word*64;i<end;++i)if(bits&leaseBit(i)){
                auto& clip=variants[i].clips[slot!=0];
                if(id==clip.script[1])return clip.bytes.data()+32;
            }
        }
    }
    if(pair.active&&(slot==0||slot==pair.slot)) {
        auto& clip=variants[pair.variant].clips[slot==0?0:1];
        if(id==clip.script[1])return clip.bytes.data()+32;
    }
    return originalLookup(slot,id);
}
bool afterSetAction(void* raw) {
    if(!ready)return false;
    auto a=static_cast<Byte*>(raw);
    if(pair.active && !participantsValid()){
        abortPair("Finisher canceled: actor reset during action setup.");
        return false;
    }
    if(protectedActor(a)) {
        at<uint16_t>(a,0x2824)=a==actor(0)?pair.playerMotion:51;
        a[0x2846]=(a!=actor(0)&&!pair.begun)?1:0;
        at<float>(a,0x2804)=1;return true;
    }
    // The stock stab drives a separate blade animation. Keep the rate
    // established by native setup so the two animations stay in step.
    if(stockDragonSwordGroundStab(a,at<uint16_t>(a,0x2824)))return true;
    if(a==actor(0)&&Wounds::dragonSwordKind(at<uint16_t>(base,0xd63080))&&
       at<uint16_t>(a,0x2824)==461&&chooseTarget()>=0) {
        at<float>(a,0x2804)=1;return true;
    }
    return false;
}
bool beforeSetAction(void* raw) {
    auto a=static_cast<Byte*>(raw);
    return ready&&(protectedActor(a)||WoundedBehavior::beforeSetAction(a));
}
static bool finishCombinedWound(Byte* a) {
    const auto slot=ActorLifetime::slotOf(a);
    if(slot==0||slot>=64||!damage||!setCombatAction||!humanoid(a))return false;
    const auto contract=qualifiedWoundedActions(slot);
    const bool sword=stockSwordNinja(slot);
    const bool claw=contract==&WoundedContract::Claw&&clawCombinedCollapseLoaded;
    if(!sword&&!claw)return false;
    const auto kind=at<uint16_t>(a,0x2810);
    const uint16_t deathAction=claw?contract->death:45;
    const auto death=actionRecord(a,deathAction);
    if(!death||(!claw&&at<uint16_t>(death,0)!=339)||at<uint16_t>(death,2)!=9||
       at<uint16_t>(death,4)!=0||death[6]!=110||death[7]!=2)return false;
    const auto generation=ActorLifetime::generation(slot);
    const auto index=a[0x288c];
    const auto resource=at<uintptr_t>(a,0x26d0),model=at<uintptr_t>(a,0x26e8);
    const auto hp=at<uint16_t>(stats(a),0x76);
    if(!hp)return false;
    // Donor action category 0x98 resolves a fatal collapse after the grounded
    // reaction. Sigma owns the damage and the receiving rig's death action.
    damage(a,0,hp);
    if(ActorLifetime::generation(slot)!=generation||!humanoid(a)||a[0x288c]!=index||
       at<uintptr_t>(a,0x26d0)!=resource||at<uintptr_t>(a,0x26e8)!=model||
       at<uint16_t>(a,0x2810)!=kind)return true;
    if(at<uint16_t>(stats(a),0x76))return false;
    if((claw?clawCombinedCollapseLoaded:combinedCollapseLoaded)&&state(slot)[0x2691]==0){
        auto floor=positionOf(a);
        if(corpseLandingHeight(a,floor,0.28f)){
            auto& c=corpses[slot];c=Corpse{};
            corpseSlots.set(slot);c.grounded=c.combinedCollapse=true;c.slot=slot;c.position=floor;
            c.combinedFamily=claw?1:0;c.collapseFrame=claw?1.0f:3.0f;
            c.index=index;c.kind=kind;c.resource=resource;c.model=model;c.generation=generation;
            memcpy(c.rotation.data(),a,c.rotation.size());
            publishPoseLease(slot,claw?ClawCombinedCollapseLease:CombinedCollapseLease);
        }
    }
    if(at<uint16_t>(a,0x2818)!=deathAction)setCombatAction(static_cast<uint16_t>(slot),deathAction);
    const bool authored=heldCorpse(slot)&&corpses[slot].combinedCollapse;
    if(authored)alignCorpse(slot);
    char line[128];snprintf(line,sizeof(line),"Wounded behavior: slot=%u combined arm/left-knee collapse pose=%s",slot,
        authored?"NG2-152":"native");
    logMessage(line);
    return true;
}
static uint16_t woundedInfantryAction(Byte* a,uint16_t action){
    const auto kind=at<uint16_t>(a,0x2810);
    if(kind!=13&&kind!=19)return action;
    const auto slot=ActorLifetime::slotOf(a);
    if(!slot||slot>=64||!humanoid(a)||!at<uint16_t>(stats(a),0x76))return action;
    const auto wound=Wounds::woundMask(slot);
    constexpr uint8_t rightArm=2,leftArm=4,leftKnee=16;
    const bool knee=(wound&leftKnee)&&!(wound&~(leftKnee|rightArm|leftArm));
    if(!knee&&wound!=rightArm&&wound!=leftArm)return action;
    const auto contract=qualifiedWoundedActions(slot);
    const bool army=kind==13&&contract==&WoundedContract::Soldier;
    const bool swat=kind==19&&contract==&WoundedContract::Swat;
    if(!army&&!swat)return action;
    // These stock action sequences drive the Army rifle in member 1 and
    // the SWAT firearm in member 0. Leave the native fire opcodes, muzzle,
    // projectile ownership, ammo, damage and follow-through in charge.
    constexpr uint16_t armyShots[]{80,81,83,84,85,86,88,89,91,92,110};
    constexpr uint16_t swatShots[]{79,80,84,85,93,94,101,102,103,104};
    const bool fire=army?std::find(std::begin(armyShots),std::end(armyShots),action)!=std::end(armyShots):
        std::find(std::begin(swatShots),std::end(swatShots),action)!=std::end(swatShots);
    if(!knee)
        return fire&&(wound==rightArm||!Wounds::ownsInfantryFirearm(slot,army?1:0))?0:action;

    const auto row=actionRecord(a,action);
    if(!row||!worldSegment)return action;
    const auto current=at<uint16_t>(a,0x2818);
    const bool travel=row[6]==9||row[6]==24||row[6]==40||row[6]==42;
    const bool endsUpright=army?(action==24||action==77||action==82||action==90||action==93):action==86;
    // The intact infantry melee chains require standing legs. A real
    // knee cut can leave the rifle stowed, and the stock AI may request
    // these chains before it has a weapon. Keep that actor low.
    const bool standingMelee=army?(97<=action&&action<=103):(105<=action&&action<=112);
    if(!fire&&!travel&&action!=0&&!endsUpright&&!standingMelee)return action;
    if(!woundedGroundStep(a,0,0))return fire?0:action;

    // Stock Army 463/465 and SWAT 405/406/407/409 are low poses with
    // the original gun mounts. Preserve selected attacks and native fire
    // commands, while exchanging standing carriers for their low variants.
    const uint16_t lowIdle=army?87:83;
    if(!fire||(wound&rightArm)||!Wounds::ownsInfantryFirearm(slot,army?1:0))return lowIdle;
    if(army){
        // Script 466 already initializes the same low pose as script 463.
        if(action==110)return 110;
        // Stock 454, 459, 464, 474 and 484 continue firing with mode 6.
        // Keep that continuation when the same low burst is already active.
        constexpr uint16_t continuations[]{81,84,86,89,92};
        const bool continueBurst=std::find(std::begin(continuations),std::end(continuations),action)!=std::end(continuations);
        return continueBurst&&(current==85||current==86)?86:85;
    }
    // 80/93 and 85/94 are native sustained fire. Keep the already-low
    // 406 carrier, including the automatic 83/409 -> 85/406 continuation.
    // An aim/continuation request must not restart the timed opening.
    if(action==80||action==85||action==93||action==94)return 85;
    // Keep the 470/471 alternate command timing while using the low pose.
    if(action==103||action==104)return 104;
    // The original 84/405 starts at standing height. Use the low opener.
    return 102;
}

static void changeAction(Byte* a,uint16_t action) {
    if(protectedActor(a))return;
    const bool player=a==actor(0);
    const bool heavy=player&&playerActionContext(a)&&observeHeavyIntent(a);
    const auto intent=heavyIntent;
    const auto wounded=WoundedBehavior::filterAction(a,woundedInfantryAction(a,action));
    if(!wounded)return;
    const auto selected=filterFiendAction(a,*wounded);
    if(!selected)return;
    if(WoundedBehavior::takeCombinedCollapse(a,*selected)&&finishCombinedWound(a))return;
    originalActionChange(a,*selected);
    if(player&&at<uint16_t>(a,0x2818)==*selected)
        rememberFinisherAttack(a,*selected,heavy&&intent.generation==ActorLifetime::generation(0)&&
            intent.model==at<uintptr_t>(a,0x26e8)&&intent.weapon==at<uint16_t>(base,0xd63080),intent.released);
}
static Byte* conditionalData(Byte* receiver,uint8_t kind){
    if(kind==6&&receiver&&receiver==skipStockCandidateBank)return nullptr;
    return originalConditionalData(receiver,kind);
}
static int16_t selectStockCandidate(int mode){
    const auto slot=at<uint16_t>(base,0xc17fa4);
    const auto receiver=at<Byte*>(base,0xc18188);
    // This invocation is the kind-6 choice within the normal actor update.
    // Keep the selector's scratch reset and its caller's incoming-hit pass.
    if(mode!=0||__builtin_return_address(0)!=base+0x11c348||slot>=64||
       receiver!=actor(slot)||!WoundedBehavior::ownsKneeDecision(slot)||combat(receiver)[0x6e0])
        return originalStockCandidate(mode);
    if(WoundedBehavior::allowsNativeKneeSelection(slot)){
        const auto result=originalStockCandidate(mode);
        WoundedBehavior::noteNativeKneeSelection(slot,static_cast<uint16_t>(result));
        return result;
    }
    const auto previous=skipStockCandidateBank;
    skipStockCandidateBank=receiver;
    const auto result=originalStockCandidate(mode);
    skipStockCandidateBank=previous;
    return result;
}
static void finishFatalOpening(Byte* victim,unsigned slot);
static void actorLogic(uint16_t slot) {
    if(slot==0&&RenderProfile::intervalEnabled)RenderProfile::beginGameplayInterval(gameplayBloodView());
    RenderProfile::Scope profile(RenderProfile::ActorTotal);
    if(pair.active&&!participantsValid())abortPair("Finisher canceled: actor lifetime changed.");
    if(slot==0){
        RenderProfile::Scope work(RenderProfile::ActorPlayerWork,RenderProfile::intervalEnabled);
        advanceWoundedBodyRequests();
        advanceWoundedProjectiles();
        retireWoundedChildren();
        if(grappleActive())recordGrappleInput();
        const bool gameplayView=gameplayBloodView();
        const auto sample=pair.active?RenderProfile::PairSample{variants[pair.variant].clips[0].script[1],pair.frame}:
                                      RenderProfile::PairSample{};
        RenderProfile::playerUpdate(gameplayView,sample);observeHeavyIntent(actor(0));OtAudio::update();
        constexpr unsigned capWarmupInterval=6;
        static unsigned updatesUntilCapWarmup=1;
        const auto playerAction=at<uint16_t>(actor(0),0x2818);
        // Action 58 is the ordinary combat idle. Use it to prepare the same
        // immutable buffers between fights without doing work during attacks.
        if(gameplayView&&!pair.active&&(playerAction==0||playerAction==58)&&!--updatesUntilCapWarmup){
            updatesUntilCapWarmup=capWarmupInterval;
            const auto device=Ng2Blood::acquireWorldDevice();
            Wounds::prepareCommonCapBuffer(device);
            if(device)device->Release();
        }
        if(!gameplayView)OtAudio::stopChainsaws();
        Ng2Blood::PropScene views;
        if(gameplayView){
            auto& held=views.objects[0];
            held.kind=grappleHandProp(held.transform);
            if(held.kind!=Ng2Blood::NoProp)++views.count;
            appendWoundedProjectileViews(views);
        }
        appendFiendEquipment(views,gameplayView);
        Ng2Blood::update(actor(0),ActorLifetime::generation(0),gameplayView,views);
    }
    if(!pairedSlot(slot)){
        {
            RenderProfile::Scope work(RenderProfile::ActorWoundUpdate,RenderProfile::intervalEnabled);
            applyKneeEscapeLanding(slot);
            Wounds::maintainEquipment(slot);
            tickFiendMotion(slot);
            WoundedBehavior::beforeActorUpdate(slot);
        }
        {RenderProfile::Scope nativeProfile(RenderProfile::ActorNative);originalActorLogic(slot);}
        WoundedBehavior::advanceAudio(slot);
        advanceFiendPresentation(slot);
        if(slot==0)tryGrapple();
        if(heldCorpse(slot)&&corpses[slot].grounded)alignCorpse(slot);
        const auto a=slot>0&&slot<64?actor(slot):nullptr;
        if(a)finishFatalOpening(a,slot);
        if(setCombatAction&&a&&a[0x282a]==0&&a[0x288c]<32&&
           !combat(a)[0x660]&&!combat(a)[0x6e0]){
            RenderProfile::Scope decision(RenderProfile::ActorWoundDecision,RenderProfile::intervalEnabled);
            std::optional<uint16_t> action;
            if(!pair.active){
                action=nextFiendStrike(slot);
                if(!action)action=WoundedBehavior::decideWoundedAction(slot);
            }else if(grapplePhase(pair.variant)==KneeGrabEscape&&pair.slot==slot&&pair.victimReleased)
                action=WoundedBehavior::decideKneeEscapeRecovery(slot);
            if(action)setCombatAction(slot,*action);
        }
    }else{WoundedBehavior::cancel(slot);cancelFiendMotion(slot);}
}
static void targeting(uint16_t slot) {
    if(!pairedSlot(slot)&&!heldCorpse(slot)&&!finishedOtCorpse(slot))originalTargeting(slot);
}
static void eventUpdate() {
    unsigned slot=base[0x37fdd88];
    RenderProfile::Scope profile(RenderProfile::PairEvent,pairedSlot(slot));
    bool obstructed=false;
    if(slot==0 && cooldown)--cooldown;
    if(pair.active) {
        if(!participantsValid()){abortPair("Finisher canceled: scene changed.");}
        else if(slot==0 && ++pair.ticks>(grappleActive()?470u:20+std::max(160u,variants[pair.variant].duration()))){
            abortPair("Finisher canceled: animation timeout.");
        }
        else if(pairedSlot(slot)) {
            at<float>(actor(slot),0x2804)=1;
            // Enemy movement runs before pose evaluation. Restore the paired root
            // before the engine builds its bone/world matrices, not afterward.
            if(slot==pair.slot&&pair.begun)
                at<float>(state(slot),0x10)=std::min(pair.frame,static_cast<float>(variants[pair.variant].clips[1].frames))-1;
            if(grappleActive()){
                if(supportGrappleSample(slot,pair.frame))align(slot);
                else obstructed=true;
            }else align(slot);
        }
    }
    originalEvent();
    if(pair.active&&!participantsValid())abortPair("Finisher canceled: actor reset during native event.");
    if(!pair.active)WoundedBehavior::advanceClawThrow(slot);
    if(obstructed&&grappleActive())endGrapple("Wounded grapple released: terrain obstructed the pair.",false);
    if(heldCorpse(slot)){
        if(!corpses[slot].grounded)++corpses[slot].ticks;
        if(corpses[slot].combinedCollapse){
            alignCorpse(slot);
            advanceCombinedCollapse(corpses[slot]);
        }
        alignCorpse(slot);
    }
    else if(pairedSlot(slot)&&slot==pair.slot&&pair.victimGrounded)align(slot);
    if(pair.active && slot==0) {
        // Once Ryu resumes normal input, his new action clock is unrelated
        // to the remaining victim animation.
        const float frame=pair.playerReleased?pair.frame+1.0f:at<float>(state(0),0x10);
        if(grappleActive()&&grapple.posed!=3)at<float>(state(0),0x10)=pair.frame=1;
        else if(std::isfinite(frame))
            pair.frame=std::clamp(frame,1.0f,static_cast<float>(variants[pair.variant].duration()));
    }
}
static void poseUpdate() {
    RenderProfile::Scope profile(RenderProfile::PoseTotal);
    unsigned slot=base[0x37fdd88];
    RenderProfile::Scope pairedProfile(RenderProfile::PairPose,pairedSlot(slot));
    if(pair.active&&!participantsValid())abortPair("Finisher canceled: actor lifetime changed before pose.");
    if(heldCorpse(slot)) {
        auto s=state(slot),a=actor(slot);
        auto& c=corpses[slot];
        const auto& clip=c.combinedCollapse?combinedClip(c.combinedFamily):variants[c.variant].clips[1];
        const float frame=c.combinedCollapse?c.collapseFrame:static_cast<float>(clip.frames);
        const auto solver=s[0x2691],paused=s[0x2690],skipPose=a[0x2848];
        const auto needsKey=at<uint16_t>(s,0x25f6)!=clip.script[1];
        // A native death action can change the solver or animation speed.
        // Initialize the private key in its own layout and sample the exact
        // terminal frame independently of that action's speed.
        if(needsKey||solver!=c.solver){at<uint16_t>(s,0x25f6)=clip.script[1];s[0x25f8]=1;}
        s[0x2691]=c.solver;
        at<uint16_t>(s,0x25f4)=static_cast<uint16_t>(frame);
        s[0x2690]=1;
        // The native death action may mark its pose evaluator as skipped.
        // 62e550 returns before sampling the private pose with this byte set.
        a[0x2848]=0;
        at<uint16_t>(s,0x2994)=0;at<float>(s,0x2680)=frame;
        alignCorpse(slot);
        originalPose();
        if(heldCorpse(slot)){
            a[0x2848]=skipPose;
            s[0x2691]=solver;s[0x2690]=paused;
            if(!c.grounded&&c.ticks%4==0){
                c.position=positionOf(a);
                c.grounded=corpseLandingHeight(a,c.position,0.28f);
                if(c.grounded){
                    char line[104];snprintf(line,sizeof(line),"Finisher corpse settled: slot=%u updates=%u",slot,c.ticks);
                    logMessage(line);
                }
            }
            alignCorpse(slot);
        }
        return;
    }
    const bool participant=pairedSlot(slot);
    const bool exactGrapple=grappleActive()&&participant;
    Byte originalPause=0;
    if(participant) {
        auto s=state(slot);
        const auto& clip=variants[pair.variant].clips[slot==0?0:1];
        const float frame=std::min(pair.frame,static_cast<float>(clip.frames));
        if(exactGrapple&&!supportGrappleSample(slot,frame)){
            originalPose();
            endGrapple("Wounded grapple released: terrain obstructed the pair.",false);
            return;
        }
        at<uint16_t>(s,0x2994)=0;
        if(exactGrapple){
            // Both roots and the native bones use this same fractional
            // frame. The pose sampler must not advance its own local clock.
            originalPause=s[0x2690];
            s[0x2690]=1;
            at<float>(s,0x2680)=frame;
        }else if(!s[0x25f8])at<float>(s,0x2680)=frame-1;
        // The player clock drives the pair until control returns to Ryu.
        at<float>(s,0x10)=slot==0?pair.frame:frame;
        align(slot,true);
    }
    originalPose();
    if(exactGrapple&&grappleActive()&&participantsValid())state(slot)[0x2690]=originalPause;
    if(pair.active&&!participantsValid())abortPair("Finisher canceled: actor reset during native pose.");
}
static void worldPose() {
    RenderProfile::Scope profile(RenderProfile::WorldTotal);
    const unsigned slot=base[0x37fdd88];
    const bool corpse=heldCorpse(slot);
    const bool participant=pairedSlot(slot)&&participantsValid();
    RenderProfile::Scope pairedProfile(RenderProfile::PairWorld,participant);
    if(!corpse&&!participant){
        WoundedBehavior::publishNavigationHeading(slot);
        // Ground-fit authored samples already carry the height change.
        Byte* groundedPose=nullptr;
        if(slot>0&&slot<64){
            auto s=state(slot);
            const auto key=static_cast<unsigned>(at<uint16_t>(s,0x25f6))-FiendKeyBase;
            if(key<FiendMotionCount&&groundFittedSamuraiPose(static_cast<FiendMotion>(key))){
                const auto fiend=fiendActor(slot);
                if(fiend&&fiendMotionActive(slot,*fiend)&&combat(actor(slot))[0x2c0])groundedPose=s;
            }
        }
        const auto generation=groundedPose?ActorLifetime::generation(slot):0;
        const auto footCorrection=groundedPose?groundedPose[0x2693]:0;
        if(groundedPose)groundedPose[0x2693]=0;
        {RenderProfile::Scope nativeProfile(RenderProfile::WorldNative);originalWorldPose();}
        if(groundedPose&&ActorLifetime::generation(slot)==generation)groundedPose[0x2693]=footCorrection;
        WoundedBehavior::advanceBladeContact(slot);
        advanceSamuraiSword(slot);
        return;
    }

    auto s=state(slot),a=actor(slot);
    const auto generation=ActorLifetime::generation(slot);
    const auto model=at<uintptr_t>(a,0x26e8);
    const auto solver=s[0x2691],footCorrection=s[0x2693];
    // The host can prepare a late facing/root after event and pose evaluation.
    // Attached weapons and armlets consume the native joint publication here,
    // before modelPose's render correction. Publish both from the same sample.
    if(participant)alignPairedModel(slot);
    if(corpse){
        alignCorpse(slot);
        // Local pose sampling and joint publication must use the same solver.
        s[0x2691]=corpses[slot].solver;
    }
    if((corpse&&corpses[slot].grounded)||
       (participant&&(grappleActive()||flailVariant(pair.variant)||(slot==pair.slot&&pair.victimGrounded)))){
        // The authored poses already include vertical motion. The stock
        // standing foot solver adds an independent height delta to each rig.
        s[0x2693]=0;
    }
    {
        RenderProfile::Scope nativeProfile(RenderProfile::WorldNative);
        RenderProfile::Scope pairedNative(RenderProfile::PairWorldNative,participant);
        originalWorldPose();
    }
    if(ActorLifetime::generation(slot)!=generation||at<uintptr_t>(a,0x26e8)!=model){
        if(pair.active&&!participantsValid())abortPair("Finisher canceled: actor reset during joint publication.");
        return;
    }
    s[0x2691]=solver;s[0x2693]=footCorrection;
    if(corpse&&heldCorpse(slot)){
        auto& c=corpses[slot];
        const auto& clip=c.combinedCollapse?combinedClip(c.combinedFamily):variants[c.variant].clips[1];
        if(at<uint16_t>(s,0x25f6)==clip.script[1]){
            if(c.combinedCollapse)c.collapseSampled=true;
            if(at<float>(s,0x2680)>=clip.frames)c.terminalPublished=true;
        }
        refreshSpatial(a);
        return;
    }
    if(participant&&pairedSlot(slot)&&participantsValid()) {
        // Release and damage markers see the pose the renderer will consume.
        {RenderProfile::Scope spatial(RenderProfile::PairSpatial);refreshSpatial(actor(slot));}
        const auto& variant=variants[pair.variant];
        const unsigned role=slot==0?0:1;
        const auto& clip=variant.clips[role];
        if(at<uint16_t>(state(slot),0x25f6)==clip.script[1]){
            if(grappleActive()){
                OtAudio::advance(variant.audioTimeline(),role,at<float>(state(slot),0x2680),
                                 pair.startedAt,pair.audioCursor[role]);
                grapple.posed|=1u<<role;
                if(role==1&&grapple.posed==3){
                    const auto effectClock=ariochHold(pair.variant)||pair.variant==SamuraiClosePair?0:slot;
                    advanceGrappleEffects(at<float>(state(effectClock),0x2680));
                }
                if(role==1&&at<float>(state(slot),0x2680)>=clip.frames){
                    pair.victimDone=true;
                    if(grapplePhase(pair.variant)==KneeGrabEscape||grapplePhase(pair.variant)==KneeGrabThrow)
                        releaseGrappleAttacker(grapplePhase(pair.variant)==KneeGrabEscape);
                }
                return;
            }
            OtAudio::advance(variant.audioTimeline(),role,pair.frame,pair.startedAt,pair.audioCursor[role]);
            if(at<float>(state(slot),0x2680)>=clip.frames){
                if(slot==0)releasePlayer(true);else pair.victimDone=true;
            }
        }
        const bool receiverPosed=pair.begun&&at<uint16_t>(state(slot),0x25f6)==clip.script[1];
        const bool needsReceiverPose=variant.fatalOnPairStart||pair.fittedReceiver||recordedOtCuts(pair.variant);
        if(pair.active&&!grappleActive()&&role==1&&(!needsReceiverPose||receiverPosed)) {
            if(!pair.hit)applyPairedSevers(variant);
            if(!pair.active)return;
            // The source head cut and damage accounting retain distinct
            // clocks. The host must still own the receiver at the cut.
            if(!pair.hit&&!pair.headApplied&&variant.fatalOnPairStart&&variant.headOnImpact&&pair.frame>=variant.impact&&
               (!pair.fittedReceiver||pairedHeadReady())&&
               !applyPairedHead())return;
            const auto fatalFrame=finisherFatalFrame(variant);
            if(!pair.hit&&!pair.pendingImpact&&pair.frame>=fatalFrame)
                pair.pendingImpact=fatalFrame;
        }
        finishCompletedOt();
    }
}
static void movementRoot() {
    const unsigned slot=at<uint16_t>(base,0x37fdde0);
    const auto a=at<Byte*>(base,0x37fde58);
    const auto c=at<Byte*>(base,0x37fddf0);
    if(!slot||slot>=64||a!=actor(slot)||a[0x282a]!=0||a[0x288c]>=32||
       c!=combat(a)||c[0xc]||at<uint16_t>(c,0x1fa)<=1){
        originalMovementRoot();
        return;
    }
    auto* travel=activeFiendCombatTravel(slot);
    if(!travel&&!WoundedBehavior::ownsMovementRoot(slot)){
        originalMovementRoot();
        return;
    }
    // Stock combat uses node 0 for Galla and node 2 for Cats, Mechs and humanoids.
    // The stage/render consumer does not necessarily run for these actors.
    unsigned node=c[0x12];
    if(node==255&&(a[0x2849]==1||a[0x2849]==2))node=c[0x13];
    if(node==255){
        node=c[0xd8a];
        if(node==255&&(c[0xd85]==1||c[0xd85]==2))node=c[0x13];
    }
    const unsigned rootNode=travel&&travel->family==FiendFamily::Galla?0u:2u;
    if(node!=rootNode){
        originalMovementRoot();
        return;
    }
    auto& side=at<float>(a,0xf0+0x40*node);
    auto& forward=at<float>(a,0xf8+0x40*node);
    const float savedSide=side,savedForward=forward;
    const float savedVisualSide=at<float>(a,0x940),savedVisualForward=at<float>(a,0x948);
    const auto generation=ActorLifetime::generation(slot);
    const bool adapted=travel?adaptFiendCombatTravel(a,slot,*travel,c+0xe20,side,forward):
        WoundedBehavior::adaptKneeMovement(a,c+0xe20,side,forward);
    originalMovementRoot();
    if(adapted&&ActorLifetime::generation(slot)==generation){
        side=savedSide;
        forward=savedForward;
        if(!travel){
            WoundedBehavior::beforeRootUpdate(a);
        }else if(activeFiendCombatTravel(slot)==travel&&!a[0x2846]&&c[0xd85]!=2){
            // Native world travel has already been published. The imported
            // model is flattened horizontally, so remove its visual offset.
            at<float>(a,0x940)=savedVisualSide;
            at<float>(a,0x948)=savedVisualForward;
        }
    }
}

static float pairedBodyDistanceSquared(const std::array<float,3>& point){
    const auto first=positionOf(actor(0)),last=positionOf(actor(pair.slot));
    const float x=last[0]-first[0],z=last[2]-first[2],length=x*x+z*z;
    const float t=length>0.0001f?std::clamp(((point[0]-first[0])*x+(point[2]-first[2])*z)/length,0.0f,1.0f):0;
    const float dx=point[0]-first[0]-t*x,dz=point[2]-first[2]-t*z;
    return dx*dx+dz*dz;
}
static bool crowdsGrapple(unsigned slot,const std::array<float,3>& before,const std::array<float,3>& after){
    if(!grappleActive()||!pairedSlot(0)||!pairedSlot(pair.slot)||!participantsValid()||
       !slot||slot==pair.slot||slot>=64||!finisherReceiver(actor(slot))||
       !at<uint16_t>(stats(actor(slot)),0x76)||std::abs(after[1]-pair.origin[1])>0.8f)return false;
    const float travel=std::hypot(after[0]-before[0],after[2]-before[2]);
    if(travel<0.00001f||travel>0.5f)return false;
    const float first=pairedBodyDistanceSquared(before),last=pairedBodyDistanceSquared(after);
    // Do not freeze or relocate an already overlapping actor. Its own AI and
    // attacks continue, and any movement out of the pair is always allowed.
    return last<0.85f*0.85f&&last+0.00001f<first;
}
static void rootUpdate(Byte* a) {
    RenderProfile::Scope profile(RenderProfile::RootTotal);
    unsigned slot=static_cast<unsigned>((a-actor(0))/0x2890);
    if(heldCorpse(slot)){
        if(!corpses[slot].grounded)originalRoot(a);
        if(heldCorpse(slot))alignCorpse(slot);
        return;
    }
    if(protectedActor(a)){
        if(!grappleActive())align(a==actor(0)?0:pair.slot);
    }
    else {
        const auto before=positionOf(a);
        const auto generation=slot<64?ActorLifetime::generation(slot):0;
        WoundedBehavior::beforeRootUpdate(a);
        updateFiendRoot(a,slot);
        originalRoot(a);
        if(slot<64&&ActorLifetime::generation(slot)==generation){
            const auto after=positionOf(a);
            if(crowdsGrapple(slot,before,after))for(const unsigned axis:{0u,2u}){
                const float delta=after[axis]-before[axis];
                for(const size_t offset:{0x8c0u,0x8d0u,0x8e0u})at<float>(a,offset+axis*4)-=delta;
                const auto cs=combat(a);
                for(const size_t offset:{0xe10u,0xed0u,0xee0u,0xf20u,0xf70u})at<float>(cs,offset+axis*4)-=delta;
            }
        }
    }
}
static void finishFatalOpening(Byte* victim,unsigned slot){
    auto& pending=fatalOpenings[slot];
    if(!pending.contact.beforeHp)return;
    if(pending.playerGeneration!=ActorLifetime::generation(0)||
       pending.contact.generation!=ActorLifetime::generation(slot)||
       GetTickCount64()-pending.contact.tick>250){
        pending={};
        return;
    }
    if(!pending.confirmed||pending.reaction.nativeReaction==65535||protectedActor(victim)||
       at<uint16_t>(victim,0x2818)!=pending.reaction.nativeReaction)return;
    Wounds::HitContext contact=pending.reaction;
    contact.beforeHp=pending.contact.beforeHp;
    const auto equipped=pending.equipped;
    const bool sharedSword=pending.sharedSword&&stockSwordNinja(slot);
    pending={};
    if(Wounds::onFatalWeaponHit(victim,contact,equipped,sharedSword)&&Wounds::dragonSwordOpening(contact))
        OtAudio::sever(0,contact.motion,0);
}
static Byte* observeReaction(Byte* output,Byte* victim,Byte* input) {
    // Native contact snapshot with optional bounded logging. The event uses a BYTE hit
    // input here (Sigma2 uses a ushort); do not read it as an anatomical slot.
    // Snapshot before the aliased native selector may refine its output.
    static unsigned recorded=0;
    const bool playerHit=
        victim[0x282a]==0&&victim[0x288c]<32&&Wounds::woundKind(at<uint16_t>(victim,0x2810))&&
        at<Byte*>(input,0x48)==actor(0);
    const bool trace=RenderProfile::enabled&&recorded<128&&playerHit;
    std::array<Byte,9> fields{};
    // Native selector modes inspect bytes through+0x11. Keep an optional
    // pre-lookup copy: output may alias input and change later packet fields.
    // These remain raw flags, not a claimed head probability or new policy.
    std::array<Byte,18> diagnosticInput{};
    const unsigned headFlag=trace?victim[0x284d]:0;
    uint16_t motion=0,hp=0,sourceAction=0;
    unsigned slot=0;
    Wounds::HitContext hit{};
    if(playerHit){
        memcpy(fields.data(),input,fields.size());
        if(trace)memcpy(diagnosticInput.data(),input,diagnosticInput.size());
        motion=at<uint16_t>(actor(0),0x2824);sourceAction=at<uint16_t>(actor(0),0x2818);
        hp=at<uint16_t>(stats(victim),0x76);slot=static_cast<unsigned>((victim-actor(0))/0x2890);
        if(slot<incomingHits.size()){
            hit={sourceAction,motion,hp,fields[2],fields[4],fields[5],fields[7],fields[8],victim[0x288c],
                at<uintptr_t>(victim,0x26d0),at<uintptr_t>(victim,0x26e8),GetTickCount64(),ActorLifetime::generation(slot)};
            hit.side=fields[6];
            if((sourceAction==628&&motion==1700&&(hit.context==1||hit.context==5))||
               (Wounds::fatalHeadNeedsClock(sourceAction,motion)&&(hit.context==1||hit.context==2))||
               Wounds::dualContinuationNeedsClock(sourceAction,motion,hit.context)||
               Wounds::swordSideStrikeNeedsClock(sourceAction,motion,hit.context))
                hit.playerFrame=at<float>(state(0),0x2680);
            incomingHits[slot]=hit;
        }
    }
    auto rule=originalReactionLookup(output,victim,input);
    const bool gallaSwordLight=hit.playerAction==525&&hit.motion==400&&hit.hitInput==84;
    const bool gallaDualLight=Wounds::dualSwordOpening(Wounds::DualSwords,Wounds::DualSwords,hit,3,5)||
        Wounds::gallaDualSwordSecondStrike(Wounds::DualSwords,Wounds::DualSwords,hit)||
        Wounds::dualSwordAdvancingStrike(Wounds::DualSwords,Wounds::DualSwords,hit,5)||
        Wounds::gallaDualSwordFourthStrike(Wounds::DualSwords,Wounds::DualSwords,hit)||
        Wounds::gallaDualContinuation(hit);
    if(playerHit&&slot>0&&slot<incomingHits.size()&&hp&&hit.context==5&&
       (gallaSwordLight||gallaDualLight||Wounds::gallaLunarStrike(hit)||Wounds::gallaFlailStrike(hit)||Wounds::gallaFlailSweep(hit)||
        Wounds::gallaHeavyBladeStrike(hit)||Wounds::gallaFlailArmCombo(hit)||Wounds::gallaExtendedLunarOrFlail(hit))&&
       at<uint16_t>(victim,0x2810)==33&&
       ActorLifetime::generation(slot)==hit.generation&&incomingHits[slot].tick==hit.tick&&
       incomingHits[slot].beforeHp==hp&&incomingHits[slot].context==5){
        constexpr size_t gallaOpeningOffset=0x5930;
        static constexpr Byte gallaOpeningRow[16]={0,0,0,0,0,0,0,0,0,0,0,0,0xfe,0xff,0,0};
        const auto parameters=at<Byte*>(victim,0x26e0);
        if(readable(parameters,16)&&!memcmp(parameters,"chr_dat2",8)&&
           at<uint32_t>(parameters,12)>=gallaOpeningOffset+sizeof(gallaOpeningRow)&&
           rule==parameters+gallaOpeningOffset&&readable(rule,sizeof(gallaOpeningRow))&&
           !memcmp(rule,gallaOpeningRow,sizeof(gallaOpeningRow))){
            incomingHits[slot].unreactiveGallaOpening=true;
        }
    }
    if(trace){
        ++recorded;
        constexpr char digits[]="0123456789abcdef";
        auto hex=[&](const Byte* bytes,size_t count,char* text){
            for(size_t i=0;i<count;i++){text[i*2]=digits[bytes[i]>>4];text[i*2+1]=digits[bytes[i]&15];}
            text[count*2]=0;
        };
        char packetHex[37],ruleHex[33];hex(diagnosticInput.data(),diagnosticInput.size(),packetHex);
        const bool ruleReadable=rule&&readable(rule,16);
        if(ruleReadable)hex(rule,16,ruleHex);
        long long ruleOffset=-1;
        auto parameter=at<Byte*>(victim,0x26e0);
        if(ruleReadable&&readable(parameter,16)&&!memcmp(parameter,"chr_dat2",8)){
            const auto size=at<uint32_t>(parameter,12);
            const auto start=reinterpret_cast<uintptr_t>(parameter),address=reinterpret_cast<uintptr_t>(rule);
            if(size>=16&&size<=32*1024*1024&&address>=start&&address-start<=size-16)
                ruleOffset=static_cast<long long>(address-start);
        }
        char line[512];snprintf(line,sizeof(line),
            "Host wound context: tick=%llu slot=%u hp=%u player_action=%u player_motion=%u hit_input=%u category=%u direction=%u side=%u context=%u motion_class=%u native_rule=%p native_action=%u input_prefix18=%s head_flag=%u parameter_rule_offset=%lld rule16=%s",
            static_cast<unsigned long long>(GetTickCount64()),slot,hp,sourceAction,motion,
            fields[2],fields[4],fields[5],fields[6],fields[7],fields[8],
            static_cast<void*>(rule),ruleReadable?at<uint16_t>(rule,12):65535,
            packetHex,headFlag,ruleOffset,ruleReadable?ruleHex:"unreadable");
        logMessage(line);
    }
    if(playerHit&&slot>0&&slot<incomingHits.size()&&!hp&&hit.context==2&&
       Wounds::fatalWeaponOpening(hit)&&ActorLifetime::generation(slot)==hit.generation&&readable(rule,16)){
        bool matchingRow=true;
        if(const auto expected=Wounds::extraDeathRule(hit)){
            const size_t offset=expected->offset;
            const Byte nativeDeathRow[]{0,0,0,0,0,0,0,0,1,0,static_cast<Byte>(hit.hitInput),0,
                static_cast<Byte>(expected->reaction),static_cast<Byte>(expected->reaction>>8),1,0};
            const auto parameters=at<Byte*>(victim,0x26e0);
            matchingRow=Wounds::fatalReceiverKind(*expected,at<uint16_t>(victim,0x2810),fatalOpenings[slot].sharedSword)&&
                readable(parameters,16)&&!memcmp(parameters,"chr_dat2",8)&&
                at<uint32_t>(parameters,12)>=offset+sizeof(nativeDeathRow)&&
                rule==parameters+offset&&!memcmp(rule,nativeDeathRow,sizeof(nativeDeathRow));
        }
        if(matchingRow){
            hit.nativeReaction=at<uint16_t>(rule,12);
            incomingHits[slot]=hit;
            fatalOpenings[slot].observeReaction(hit);
        }
    }
    return rule;
}
struct InfantryHit {
    unsigned parent,child;
    uint64_t parentGeneration,childGeneration;
    uint16_t firearm,action,motion;
    uint8_t wound;
};
static std::optional<InfantryHit> infantryHitSource(unsigned childSlot){
    if(!childSlot||childSlot>=64)return std::nullopt;
    const auto child=actor(childSlot);
    const unsigned parentSlot=child[0x283c];
    const auto firearm=at<uint16_t>(child,0x2810);
    if(child[0x282a]!=2||!parentSlot||parentSlot>=64||
       (firearm!=14&&firearm!=36&&firearm!=418))return std::nullopt;
    const auto parent=actor(parentSlot);
    const auto kind=at<uint16_t>(parent,0x2810);
    const auto index=parent[0x288c];
    if(parent[0x282a]||index>=32||((firearm==14)?kind!=13:kind!=19))return std::nullopt;
    const unsigned member=kind==13?1:0;
    const auto registry=base+0xdf62e0+32*index;
    if(registry[4+member]!=childSlot||!Wounds::ownsInfantryFirearm(parentSlot,member))return std::nullopt;
    return InfantryHit{parentSlot,childSlot,ActorLifetime::generation(parentSlot),
        ActorLifetime::generation(childSlot),firearm,at<uint16_t>(parent,0x2818),
        at<uint16_t>(parent,0x2824),Wounds::woundMask(parentSlot)};
}
static void reportInfantryHit(const InfantryHit& hit,Byte* receiver,
                              unsigned receiverIndex,uint16_t before,const char* path){
    if(receiver[0x282a]||receiver[0x288c]!=receiverIndex||
       ActorLifetime::generation(hit.parent)!=hit.parentGeneration||
       ActorLifetime::generation(hit.child)!=hit.childGeneration)return;
    const auto remaining=at<uint16_t>(stats(receiver),0x76);
    if(remaining>=before)return;
    char line[192];
    snprintf(line,sizeof(line),"Native infantry hit: path=%s parent=%u child=%u gun=%u wound=%u action=%u motion=%u Ryu HP %u -> %u.",
        path,hit.parent,hit.child,hit.firearm,hit.wound,hit.action,hit.motion,before,remaining);
    logMessage(line);
}
struct ClawContactSample {
    unsigned parent;
    uint64_t generation;
    uint16_t motion;
    float frame;
};
static std::optional<ClawContactSample> sampleClawContact(unsigned childSlot,Byte* child) {
    if(childSlot>=64||child[0x282a]!=2)return std::nullopt;
    if(at<uint16_t>(child,0x2810)!=26)return std::nullopt;
    const unsigned parentSlot=child[0x283c];
    if(!parentSlot||parentSlot>=64)return std::nullopt;
    const auto parent=actor(parentSlot);
    const auto motion=at<uint16_t>(parent,0x2824);
    const auto wound=Wounds::woundMask(parentSlot);
    if(motion==412&&wound==2&&Wounds::ownedLeftClaw(parentSlot)==childSlot)
        return ClawContactSample{parentSlot,ActorLifetime::generation(parentSlot),motion,
            at<float>(state(parentSlot),0x2680)};
    if(motion==402&&wound==4&&Wounds::ownedRightClaw(parentSlot)==childSlot)
        return ClawContactSample{parentSlot,ActorLifetime::generation(parentSlot),motion,
            at<float>(state(parentSlot),0x2680)};
    return std::nullopt;
}
static uint64_t directDamage(Byte* victim,Byte* source,uint8_t segment,float scale) {
    const auto slot=ActorLifetime::slotOf(victim);
    if(finishedOtCorpse(slot)||protectedActor(victim)||Wounds::blocksWeapon(source))return 0;
    const auto sourceSlot=ActorLifetime::slotOf(source);
    const auto generation=ActorLifetime::generation(slot),sourceGeneration=ActorLifetime::generation(sourceSlot);
    const auto priorGroundedHit=WoundedBehavior::groundedHitSequence(slot);
    const auto playerGeneration=ActorLifetime::generation(0);
    std::array<std::array<float,3>,2> contactRoots{};
    if(slot==0&&sourceSlot<64&&woundedChildren[sourceSlot].contact!=WoundedBehavior::Strike::None&&
       sameWoundedChild(sourceSlot,woundedChildren[sourceSlot])){
        contactRoots={positionOf(victim),positionOf(actor(woundedChildren[sourceSlot].parent))};
    }
    uint16_t before=victim[0x282a]==0&&victim[0x288c]<32?at<uint16_t>(stats(victim),0x76):0;
    uint16_t motion=at<uint16_t>(actor(0),0x2824);
    // Native action 0 retains a standing classifier while our imported knee
    // pose is already low. Qualify only the source cut policy at contact time.
    const bool groundedBrownKnee=before&&at<uint16_t>(victim,0x2810)==14&&
        Wounds::playerDragonSwordSource(source)&&victim[0x2835]==0&&WoundedBehavior::hasLowKneePose(slot)&&
        shallowFloorSupport(victim)&&woundedGroundStep(victim,0,0);
    FatalOpening* opening=nullptr;
    const auto fatalKind=at<uint16_t>(victim,0x2810);
    if(before&&segment==0&&slot>0&&slot<incomingHits.size()&&
       (fatalKind==14||fatalKind==17||Wounds::stockFatalSwordKind(fatalKind))){
        const auto& contact=incomingHits[slot];
        auto& pending=fatalOpenings[slot];
        const auto now=GetTickCount64();
        if(contact.beforeHp==before&&contact.motion==motion&&contact.generation==generation&&
           contact.index==victim[0x288c]&&contact.resource==at<uintptr_t>(victim,0x26d0)&&
           contact.model==at<uintptr_t>(victim,0x26e8)&&now-contact.tick<=250&&
           Wounds::playerFatalCutSource(source,contact)&&
           (!pending.contact.beforeHp||pending.contact.generation!=generation||
            pending.playerGeneration!=playerGeneration||now-pending.contact.tick>250)){
            const auto rule=Wounds::extraDeathRule(contact);
            const bool sharedSword=rule&&Wounds::stockFatalSwordKind(fatalKind)&&
                Wounds::sharedStockFatalRule(*rule)&&stockSwordNinja(slot);
            if(Wounds::fatalReceiverEligible(contact,fatalKind,Wounds::woundMask(slot),sharedSword)){
                // The zero-HP lookup may occur inside the original damage call.
                pending={contact,{},playerGeneration,false,at<uint16_t>(base,0xd63080),sharedSword};
                opening=&pending;
            }
        }
    }
    unsigned kneeSwordParent=64;uint64_t kneeSwordGeneration=0;float kneeSwordFrame=0;
    if(slot==0&&sourceSlot<64&&source[0x282a]==2&&source[0x283c]<64){
        const auto parent=source[0x283c];
        if(Wounds::ownedNinjaKatana(parent)==sourceSlot&&WoundedBehavior::ownsKneeDecision(parent)&&
           at<uint16_t>(state(parent),0x25f6)==PrivatePose::StockKneeKatana){
            kneeSwordParent=parent;kneeSwordGeneration=ActorLifetime::generation(parent);
            kneeSwordFrame=at<float>(state(parent),0x2680);
        }
    }
    const auto receiverIndex=victim[0x288c];
    const auto infantry=RenderProfile::enabled&&slot==0&&before?
        infantryHitSource(sourceSlot):std::nullopt;
    const auto claw=RenderProfile::enabled&&slot==0&&before?
        sampleClawContact(sourceSlot,source):std::nullopt;
    const auto victimKind=at<uint16_t>(victim,0x2810);
    const bool observeClaw=RenderProfile::enabled&&before&&slot>0&&slot<64&&
        (victimKind==17||victimKind==22||victimKind==95)&&Wounds::playerDragonSwordSource(source);
    const unsigned clawRightBefore=observeClaw?Wounds::ownedRightClaw(slot):64;
    const unsigned clawLeftBefore=observeClaw?Wounds::ownedLeftClaw(slot):64;
    auto result=originalDirectDamage(victim,source,segment,scale);
    // This result belongs to the original contact, even if a native callback
    // retires/reuses an actor. Do not read replacement HP or admit its sever.
    if(ActorLifetime::generation(slot)!=generation||ActorLifetime::generation(sourceSlot)!=sourceGeneration||
       ActorLifetime::generation(0)!=playerGeneration)return result;
    if(infantry)reportInfantryHit(*infantry,victim,receiverIndex,before,"direct");
    if(claw&&victim[0x282a]==0&&victim[0x288c]==receiverIndex&&
       ActorLifetime::generation(claw->parent)==claw->generation&&
       before>at<uint16_t>(stats(victim),0x76)){
        char line[160];
        snprintf(line,sizeof(line),"Owned Claw contact: parent=%u child=%u native_motion=%u frame=%.2f Ryu HP %u -> %u.",
            claw->parent,sourceSlot,claw->motion,claw->frame,before,at<uint16_t>(stats(victim),0x76));
        logMessage(line);
    }
    if(kneeSwordParent<64&&ActorLifetime::generation(kneeSwordParent)==kneeSwordGeneration&&
       Wounds::ownedNinjaKatana(kneeSwordParent)==sourceSlot&&before>at<uint16_t>(stats(victim),0x76)){
        char line[128];snprintf(line,sizeof(line),"Stock knee katana native damage: parent=%u blade=%u frame=%.2f Ryu HP %u -> %u",
            kneeSwordParent,sourceSlot,kneeSwordFrame,before,at<uint16_t>(stats(victim),0x76));logMessage(line);
    }
    if(slot==0&&sourceSlot<64&&sameWoundedChild(sourceSlot,woundedChildren[sourceSlot])&&
       victim[0x282a]==0&&victim[0x288c]<32){
        auto& contact=woundedChildren[sourceSlot];
        const auto remaining=at<uint16_t>(stats(victim),0x76);
        if(before>remaining)recordFiendStrikeDamage(contact.parent,before,remaining);
        if(contact.contact!=WoundedBehavior::Strike::None){
            const auto strike=contact.contact;
            const bool kneeGrab=strike==WoundedBehavior::Strike::Lunge||strike==WoundedBehavior::Strike::Blast;
            const auto parentKind=at<uint16_t>(actor(contact.parent),0x2810);
            const bool sai=kneeGrab&&parentKind==23&&
                qualifiedWoundedActions(contact.parent)==&WoundedContract::Sai;
            const bool clawStrike=strike==WoundedBehavior::Strike::Claw&&
                (parentKind==17||parentKind==22||parentKind==95);
            const bool lowClawStrike=strike==WoundedBehavior::Strike::ClawLowBlast||
                strike==WoundedBehavior::Strike::ClawLowHold;
            const auto clawContract=clawStrike||lowClawStrike?qualifiedWoundedActions(contact.parent):nullptr;
            const bool enhancedClaw=clawContract==&WoundedContract::EnhancedClaw;
            const auto clawEntry=enhancedClaw?EnhancedClawArmPair:ClawArmPair;
            const bool knownClaw=WoundedContract::allowsClawExplosiveGrapple(parentKind)&&
                (enhancedClaw||clawContract==&WoundedContract::Claw);
            const bool claw=clawStrike&&knownClaw&&variants[clawEntry].loaded;
            const bool samuraiClose=strike==WoundedBehavior::Strike::SamuraiClose&&
                variants[SamuraiClosePair].loaded&&Wounds::woundMask(contact.parent)==2&&
                qualifiedWoundedActions(contact.parent)==&WoundedContract::Samurai;
            const auto fiend=strike==WoundedBehavior::Strike::AriochGrab?fiendActor(contact.parent):nullptr;
            const bool arioch=fiend&&fiend->family==FiendFamily::Arioch&&fiend->wound==4&&ariochHoldLoaded();
            const auto blastEntry=enhancedClaw?EnhancedClawBlast:ClawBlast;
            const auto holdEntry=enhancedClaw?EnhancedClawHoldEntry:ClawHoldEntry;
            const bool clawBlast=knownClaw&&strike==WoundedBehavior::Strike::ClawLowBlast&&variants[blastEntry].loaded;
            const bool clawHold=knownClaw&&strike==WoundedBehavior::Strike::ClawLowHold&&clawHoldLoaded(enhancedClaw);
            const auto entry=arioch?AriochHoldEntry:clawHold?holdEntry:clawBlast?blastEntry:samuraiClose?SamuraiClosePair:claw?clawEntry:
                strike==WoundedBehavior::Strike::Hand?ArmGrabEntry:
                strike==WoundedBehavior::Strike::Blast?(sai?SaiBlast:KneeBlast):(sai?SaiGrabEntry:KneeGrabEntry);
            const auto phase=grapplePhase(entry);
            contact.contact=WoundedBehavior::Strike::None;
            if((arioch||clawHold||clawBlast||samuraiClose||claw||strike==WoundedBehavior::Strike::Hand||strike==WoundedBehavior::Strike::Lunge||
                strike==WoundedBehavior::Strike::Blast)&&before>remaining&&remaining&&!pair.active&&!grappleRequest.updates&&
               ActorLifetime::generation(contact.parent)==contact.parentGeneration&&
               std::all_of(variants+entry,variants+entry+(singleArmGrapple(entry)||entry==SamuraiClosePair||phase==KneeBlast?1:phase==ArmGrabEntry?4:3),
                           [](const Variant& v){return v.loaded;})){
                grappleRequest={contact.parent,8,contact.parentGeneration,playerGeneration,
                    at<uintptr_t>(actor(contact.parent),0x26e8),at<uintptr_t>(victim,0x26e8),
                    at<uintptr_t>(actor(contact.parent),0x26d0),at<uintptr_t>(victim,0x26d0),contactRoots,entry,
                    arioch||entry==SamuraiClosePair?static_cast<unsigned>(before-remaining):0u};
            }
        }
        char line[112];
        snprintf(line,sizeof(line),"Wounded attack native damage: parent=%u Ryu HP %u -> %u",
            woundedChildren[sourceSlot].parent,before,at<uint16_t>(stats(victim),0x76));
        logMessage(line);
    }
    if(RenderProfile::enabled&&before&&at<uint16_t>(stats(victim),0x76)<before&&
       victim[0x282a]==0&&Wounds::woundKind(at<uint16_t>(victim,0x2810))){
        // This byte indexes the native eight health slots. It is not a bone
        // ID. Retain the real damage boundary when diagnosing part admission.
        char line[256];snprintf(line,sizeof(line),
            "Wound damage input: slot=%u hp=%u -> %u player_motion=%u health_slot=%u source_layout=%u source_kind=%u source_handle=%u victim_bones=%u",
            static_cast<unsigned>((victim-actor(0))/0x2890),before,at<uint16_t>(stats(victim),0x76),motion,segment,
            source[0x282a],at<uint16_t>(source,0x2810),source[0x2832],victim[0x284b]);
        logMessage(line);
    }
    if(before&&at<uint16_t>(stats(victim),0x76)<before)
        WoundedBehavior::notifyDamage(slot,priorGroundedHit);
    if(opening){
        if(opening->contact.index==victim[0x288c]&&opening->contact.resource==at<uintptr_t>(victim,0x26d0)&&
           opening->contact.model==at<uintptr_t>(victim,0x26e8)&&!at<uint16_t>(stats(victim),0x76))
            opening->confirmed=true;
        else *opening={};
    }
    const auto* contact=slot<incomingHits.size()?&incomingHits[slot]:nullptr;
    Wounds::HitContext groundedContact;
    if(contact&&groundedBrownKnee){
        groundedContact=*contact;
        groundedContact.groundedBrownKnee=true;
        contact=&groundedContact;
    }
    uint16_t sourceReaction=0;
    if(before&&Wounds::onSwordHit(victim,source,before,motion,contact,&sourceReaction,stockSwordNinja)&&
       ActorLifetime::generation(slot)==generation){
        if(observeClaw){
            char line[176];
            snprintf(line,sizeof(line),"Claw cut equipment: slot=%u wound=%u right_before=%u left_before=%u right_after=%u left_after=%u.",
                slot,Wounds::woundMask(slot),clawRightBefore,clawLeftBefore,
                Wounds::ownedRightClaw(slot),Wounds::ownedLeftClaw(slot));
            logMessage(line);
        }
        OtAudio::sever(0,motion,0);
        WoundedBehavior::notifyInjury(slot,sourceReaction);
        if(contact)noteFiendSeverReaction(slot,*contact,sourceReaction);
    }
    return result;
}
static uint64_t projectileDamage(Byte* victim,uint8_t segment,float scale) {
    const auto slot=ActorLifetime::slotOf(victim);
    if(finishedOtCorpse(slot)||protectedActor(victim))return 0;
    const auto generation=ActorLifetime::generation(slot);
    const auto priorGroundedHit=WoundedBehavior::groundedHitSequence(slot);
    uint16_t before=victim[0x282a]==0&&victim[0x288c]<32?at<uint16_t>(stats(victim),0x76):0;
    const auto receiverIndex=victim[0x288c];
    // Native 683420 reads the source slot from the receiver's combat
    // record. Preserve that exact source before native damage can change it.
    const auto infantry=RenderProfile::enabled&&slot==0&&before?
        infantryHitSource(base[0xd62f80+0x240*receiverIndex]):std::nullopt;
    auto result=originalProjectileDamage(victim,segment,scale);
    if(ActorLifetime::generation(slot)!=generation)return result;
    if(infantry)reportInfantryHit(*infantry,victim,receiverIndex,before,"projectile");
    if(before&&at<uint16_t>(stats(victim),0x76)<before)
        WoundedBehavior::notifyDamage(slot,priorGroundedHit);
    return result;
}
static uint32_t fingerprint(const Byte* p) {
    uint32_t h=2166136261u;for(unsigned i=0;i<16;i++)h=(h^p[i])*16777619u;return h;
}
static bool loadWoundedShapes(const std::wstring& path){
    const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};
    DWORD read=0;
    const bool loaded=GetFileSizeEx(file,&size)&&size.QuadPart==sizeof(woundedShapes)&&
        ReadFile(file,woundedShapes.data(),sizeof(woundedShapes),&read,nullptr)&&read==sizeof(woundedShapes);
    CloseHandle(file);
    return loaded&&woundedShapes[0]==0x91000002&&woundedShapes[11]==0x91000004&&
        woundedShapes[22]==0x91000001&&!(woundedShapes[1]|woundedShapes[12]|woundedShapes[23]);
}
static bool loadClawArmShape(const std::wstring& path){
    HANDLE f=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(f==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};DWORD read=0;
    const bool ok=GetFileSizeEx(f,&size)&&size.QuadPart==sizeof(clawArmShape)&&
        ReadFile(f,clawArmShape.data(),sizeof(clawArmShape),&read,nullptr)&&read==sizeof(clawArmShape);
    CloseHandle(f);if(!ok)return false;
    uint32_t hash=2166136261u;
    for(auto p=reinterpret_cast<const Byte*>(clawArmShape.data()),end=p+sizeof(clawArmShape);p!=end;++p)hash=(hash^*p)*16777619u;
    if(hash!=0xf899901u||clawArmShape[0]!=0x91000004||clawArmShape[1]!=255)return false;
    // NG2 uses255 for the actor root. Sigma1's native shape transforms compare
    // exactly against32;255 would index a nonexistent bone258. Retarget only
    // the node sentinel, retaining all original box coordinates and extents.
    clawArmShape[1]=32;
    return true;
}
static bool loadLungeSphere(const std::wstring& path,uint32_t radius,std::array<uint32_t,8>& output){
    const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    std::array<uint32_t,8> shape{};
    LARGE_INTEGER size{};
    DWORD read=0;
    const bool loaded=GetFileSizeEx(file,&size)&&size.QuadPart==sizeof(shape)&&
        ReadFile(file,shape.data(),sizeof(shape),&read,nullptr)&&read==sizeof(shape);
    CloseHandle(file);
    if(!loaded||shape!=std::array<uint32_t,8>{0x91000001,5,0,0,0,radius,radius,0})return false;
    shape[1]=0; // Collision child exposes its published attachment through node 0.
    output=shape;
    return true;
}

static bool loadShurikenShape(const std::wstring& path){
    const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    std::array<uint32_t,9> shape{};
    LARGE_INTEGER size{};
    DWORD read=0;
    const bool loaded=GetFileSizeEx(file,&size)&&size.QuadPart==sizeof(shape)&&
        ReadFile(file,shape.data(),sizeof(shape),&read,nullptr)&&read==sizeof(shape);
    CloseHandle(file);
    if(!loaded||shape!=std::array<uint32_t,9>{0x91000003,32,1,0,0,0,0,0,0xbf800000})return false;
    shurikenShape=shape;
    return true;
}

bool install(Byte* image,const wchar_t* directory,Logger logger) {
    base=image;logMessage=logger;
    ActorLifetime::initialize(image);
    std::wstring dir(directory);
    loadFiendMotions(dir);
    const auto settings=dir+L"\\Obliteration.ini";
    useHeavyKneeOt=GetPrivateProfileIntW(L"Testing",L"UseHeavyKneeOt",1,settings.c_str())!=0;
    combinedCollapseLoaded=loadClip(dir+L"\\ObliterationCombatData\\1096-152.sga",combinedCollapseClip,152,1096);
    clawCombinedCollapseLoaded=loadClip(dir+L"\\ObliterationCombatData\\claw-1092-152.sga",clawCombinedCollapseClip,152,1092);
    for(unsigned i=0;i<std::size(variants);++i) {
        auto& variant=variants[i];
        variant.loaded=true;
        for(unsigned role=0;role<2;++role) {
            const unsigned id=variant.source[role];
            const unsigned bank=variant.banks[role];
            auto prefix=bank==857?std::wstring{}:std::to_wstring(bank)+L"-";
            if(gallaVariant(i)&&role==1)prefix=L"garra-"+prefix;
            if(!loadClip(dir+L"\\ObliterationCombatData\\"+prefix+std::to_wstring(id)+L".sga",variant.clips[role],id,bank)) {
                variant.loaded=false;
                break;
            }
        }
    }
    if(!variants[0].loaded) {
        logMessage("Finishers disabled: local converted animation data missing or invalid.");return false;
    }
    for(unsigned i=1;i<std::size(variants);++i) {
        if(!variants[i].loaded) {
            char line[144];
            snprintf(line,sizeof(line),"%s clips %u/%u unavailable.",
                     dabilahroVariant(i)?"Dabilahro OT":flailVariant(i)?"Vigoorian Flail OT":
                     dualVariant(i)?"Dual-sword OT":
                     lunarVariant(i)?"Lunar OT":(i==SwordHeadVariant||i==CatHeadVariant||i==GallaHeadVariant)?"Dragon Sword OT":i==KneeBlast?"Knee self-destruct":i>=ArmGrabEntry?"Right-arm grapple":
                     i>=KneeGrabEntry?"Knee grapple":"Dragon Sword OT",
                     variants[i].source[0],variants[i].source[1]);
            logMessage(line);
        }
    }
    // Exact supported-build entry fingerprints; generated from the inspected code.
    struct Hook {unsigned rva;uint32_t hash;void* replacement;void** original;};
    std::vector<Hook> hooks={
        {0x14e320,0xdae6dc35,reinterpret_cast<void*>(resetActor),reinterpret_cast<void**>(&originalActorReset)},
        {0x6357e0,0xdae6dc35,reinterpret_cast<void*>(initializeMotion),reinterpret_cast<void**>(&originalInit)},
        {0x6367c0,0x25186c32,reinterpret_cast<void*>(lookup),reinterpret_cast<void**>(&originalLookup)},
        {0x62ccc0,0x13967dcc,reinterpret_cast<void*>(eventUpdate),reinterpret_cast<void**>(&originalEvent)},
        {0x62e550,0xed2aa72d,reinterpret_cast<void*>(poseUpdate),reinterpret_cast<void**>(&originalPose)},
        {0x62d0d0,0xca089aca,reinterpret_cast<void*>(worldPose),reinterpret_cast<void**>(&originalWorldPose)},
        {0x667d40,0x5df9139b,reinterpret_cast<void*>(modelPose),reinterpret_cast<void**>(&originalModelPose)},
        {0x5b46c0,0xebdd3836,reinterpret_cast<void*>(childAttachment),reinterpret_cast<void**>(&originalChildAttachment)},
        {0x5b43c0,0x0216bd3b,reinterpret_cast<void*>(initializeOwnedBodyBinding),reinterpret_cast<void**>(&originalChildBindingInitialize)},
        {0x5b48f0,0x88cd1591,reinterpret_cast<void*>(woundedBodyBinding),reinterpret_cast<void**>(&originalChildBindingLookup)},
        {0x116540,0xc69df60a,reinterpret_cast<void*>(combatResults),reinterpret_cast<void**>(&originalCombatResults)},
        {0x10f510,0x214d0f99,reinterpret_cast<void*>(actorLogic),reinterpret_cast<void**>(&originalActorLogic)},
        {0x10ce90,0x0ce17b1f,reinterpret_cast<void*>(targeting),reinterpret_cast<void**>(&originalTargeting)},
        {0xfffb0,0x2b43d6dd,reinterpret_cast<void*>(changeAction),reinterpret_cast<void**>(&originalActionChange)},
        {0xfb860,0x5bc5372b,reinterpret_cast<void*>(rootUpdate),reinterpret_cast<void**>(&originalRoot)},
        {0x683010,0x0f12774a,reinterpret_cast<void*>(directDamage),reinterpret_cast<void**>(&originalDirectDamage)},
        {0x683420,0x0f12774a,reinterpret_cast<void*>(projectileDamage),reinterpret_cast<void**>(&originalProjectileDamage)},
        {0x7aa4d0,0x1de57e7e,reinterpret_cast<void*>(drawNode),reinterpret_cast<void**>(&originalDraw)},
        {0x7aa8c0,0x14b91f81,reinterpret_cast<void*>(shadowNode),reinterpret_cast<void**>(&originalShadow)},
        {0x14b3b0,0xf02966f6,reinterpret_cast<void*>(cameraCollision),reinterpret_cast<void**>(&originalCameraCollision)},
        {0x135fd0,0xf2336cc7,reinterpret_cast<void*>(cameraPublish),reinterpret_cast<void**>(&originalCameraPublish)}
    };
    hooks.push_back({0xfca80,0xdae6dc35,reinterpret_cast<void*>(observeReaction),reinterpret_cast<void**>(&originalReactionLookup)});
    for(const auto& h:hooks)if(fingerprint(base+h.rva)!=h.hash){logMessage("Finishers disabled: code fingerprint mismatch.");return false;}
    if(fingerprint(base+0x14e33f)!=0xf4fc8052){logMessage("Finishers disabled: actor reset store fingerprint mismatch.");return false;}
    if(fingerprint(base+0x67f5a0)!=0xabaf4020 || fingerprint(base+0x10d460)!=0xf85fa73d ||
       fingerprint(base+0xf5b00)!=0xedc1177f || fingerprint(base+0x104700)!=0x25186c32 ||
       fingerprint(base+0xf9b80)!=0xd3e2a641 || fingerprint(base+0x1d0d50)!=0x1e4abc9a ||
       fingerprint(base+0x7aacd0)!=0x1cc3c0ab ||
       fingerprint(base+0x58c250)!=0x6fad4889) {
        logMessage("Finishers disabled: helper fingerprint mismatch.");return false;
    }
    if(fingerprint(base+0x107610)!=0xdae6dc35) {
        logMessage("Finishers disabled: controller input publisher fingerprint mismatch.");return false;
    }
    if(fingerprint(base+0x1d0a00)!=0x604605dd||fingerprint(base+0x135520)!=0x1273d70c||
       fingerprint(base+0x5af0f0)!=0x8558f43b||fingerprint(base+0x543bf0)!=0x292ec8f4||
       fingerprint(base+0x7a8910)!=0x3778490a){
        logMessage("Finishers disabled: injury helper fingerprint mismatch.");return false;
    }
    if(fingerprint(base+0x1369d0)!=0x8ff95ded){logMessage("Finishers disabled: camera helper fingerprint mismatch.");return false;}
    damage=reinterpret_cast<Damage>(base+0x67f5a0);
    resetPosition=reinterpret_cast<decltype(resetPosition)>(base+0x10d460);
    setCombatAction=reinterpret_cast<decltype(setCombatAction)>(base+0xf5b00);
    actionRecord=reinterpret_cast<decltype(actionRecord)>(base+0x104700);
    refreshSpatial=reinterpret_cast<decltype(refreshSpatial)>(base+0xf9b80);
    worldSegment=reinterpret_cast<WorldSegment>(base+0x58c250);
    severPart=reinterpret_cast<decltype(severPart)>(base+0x1d0d50);
    modelNode=reinterpret_cast<decltype(modelNode)>(base+0x7aacd0);
    std::vector<void*> created;
    for(auto& h:hooks) {
        auto target=base+h.rva;
        if(MH_CreateHook(target,h.replacement,h.original)!=MH_OK) {
            for(auto p:created)MH_RemoveHook(p);
            logMessage("Finishers disabled: could not prepare hooks.");return false;
        }
        created.push_back(target);
    }
    if(GetPrivateProfileIntW(L"Combat",L"ExperimentalRedWoundSpray",1,settings.c_str())){
        constexpr std::array<unsigned,2> redRva{0x544090,0x544610};
        constexpr std::array<unsigned,2> purpleRva{0x544350,0x544880};
        constexpr std::array<unsigned,2> redTint{0x544262,0x544785};
        constexpr std::array<unsigned,2> purpleTint{0x544522,0x5449f5};
        constexpr std::array<uint32_t,2> redTintHash{0x077c9354,0xd159ebb6};
        const std::array<WoundSpray,2> redirect{woundSpray<0>,woundSpray<1>};
        unsigned prepared=0;
        for(unsigned i=0;i<redRva.size();++i){
            if(fingerprint(base+redRva[i])!=0x0f1a8efe||fingerprint(base+purpleRva[i])!=0x0f1a8efe||
               fingerprint(base+redTint[i])!=redTintHash[i]||fingerprint(base+purpleTint[i])!=0x4892f562)
                break;
            redWoundSpray[i]=reinterpret_cast<WoundSpray>(base+redRva[i]);
            if(MH_CreateHook(base+purpleRva[i],reinterpret_cast<void*>(redirect[i]),
                             reinterpret_cast<void**>(&originalWoundSpray[i]))!=MH_OK)
                break;
            ++prepared;
        }
        if(prepared==redRva.size()){
            for(auto rva:purpleRva)created.push_back(base+rva);
            logMessage("Native dismemberment spray enabled for modded arm, leg and head cuts.");
            // Fingerprint the shared copy, both caller instructions and the
            // copied tint field before installing this optional visual hook.
            if(fingerprint(base+0x43cfb0)==0xbf4dad94&&fingerprint(base+0x43d106)==0x7c45bf2c&&
               fingerprint(base+0x544306)==0x7cd7e006&&fingerprint(base+0x544832)==0xe920a6a1&&
               MH_CreateHook(base+0x43cfb0,reinterpret_cast<void*>(copyWoundParticle),
                             reinterpret_cast<void**>(&originalWoundParticleCopy))==MH_OK){
                created.push_back(base+0x43cfb0);
                logMessage("Native Cat Fiend wound spray uses the green tint.");
            }
        }else{
            for(unsigned i=0;i<prepared;++i)MH_RemoveHook(base+purpleRva[i]);
            logMessage("Red dismemberment spray unavailable. Native effects retained.");
        }
    }
    // Prepare optional data before exposing the hooks to actor/render threads.
    if(fingerprint(base+0x58f200)==0x27ddd66c&&
       MH_CreateHook(base+0x58f200,reinterpret_cast<void*>(woundedAttackOverlap),
                     reinterpret_cast<void**>(&originalAttackOverlap))==MH_OK){
        if(fingerprint(base+0x5ac0d0)==0xd6fb5d4a&&
           loadWoundedShapes(dir+L"\\ObliterationCombatData\\wounded-attack-shapes.bin"))
            setWoundedChild=reinterpret_cast<ChildMode>(base+0x5ac0d0);
        created.push_back(base+0x58f200);
    }
    if(fingerprint(base+0x5acac0)==0x013efa60&&fingerprint(base+0x5ea8c0)==0xcbe6c498){
        requestIncendiaryChild=reinterpret_cast<ExplicitChildMode>(base+0x5acac0);
        findResidentAsset=reinterpret_cast<ResidentAsset>(base+0x5ea8c0);
    }
    bool kneeDecisionHook=false;
    constexpr Byte actorSelectionCall[]={0xe8,0xa8,0xcc,0xff,0xff};
    if(fingerprint(base+0x118ff0)==0x736edf48&&fingerprint(base+0xf3c20)==0x15015124&&
       !memcmp(base+0x11c343,actorSelectionCall,sizeof(actorSelectionCall))&&
       MH_CreateHook(base+0xf3c20,reinterpret_cast<void*>(conditionalData),
                     reinterpret_cast<void**>(&originalConditionalData))==MH_OK){
        if(MH_CreateHook(base+0x118ff0,reinterpret_cast<void*>(selectStockCandidate),
                         reinterpret_cast<void**>(&originalStockCandidate))==MH_OK){
            created.push_back(base+0xf3c20);
            created.push_back(base+0x118ff0);
            kneeDecisionHook=true;
        }else MH_RemoveHook(base+0xf3c20);
    }
    if(kneeDecisionHook&&fingerprint(base+0x6406e0)==0xe2e97ebb&&
       MH_CreateHook(base+0x6406e0,reinterpret_cast<void*>(movementRoot),
                     reinterpret_cast<void**>(&originalMovementRoot))==MH_OK)
        created.push_back(base+0x6406e0);
    Ng2Blood::initialize(base,directory,worldSegment,bloodAnchor,logger);
    const auto lowSwordAudio=+[](unsigned,float frame,std::size_t& cursor){OtAudio::advance(1001,1,frame,0,cursor);};
    const auto armedSwordAudio=+[](unsigned,unsigned phase,float frame,std::size_t& cursor){
        if(phase<4)OtAudio::advance(static_cast<uint16_t>(1002+phase),1,frame,0,cursor);
    };
    clawArmShapeReady=loadClawArmShape(dir+L"\\ObliterationCombatData\\claw-1089-arm-shape.bin");
    clawLowShapeReady=loadLungeSphere(dir+L"\\ObliterationCombatData\\claw-1089-low-contact.bin",0x3f19999a,clawLowShape);
    enhancedClawLowShapeReady=loadLungeSphere(dir+L"\\ObliterationCombatData\\claw-1336-low-contact.bin",
        0x3e99999a,enhancedClawLowShape);
    WoundedBehavior::initialize({base,Wounds::woundMask,actionRecord,state,logger,woundedGroundStep,
                                 woundedTargetDirection,setWoundedChild?startWoundedStrike:nullptr,
                                 kneeDecisionHook,Wounds::ownedNinjaKatana,
                                 setWoundedChild?stopWoundedKatana:nullptr,
                                 variants[KneeBlast].loaded&&loadLungeSphere(dir+L"\\ObliterationCombatData\\knee-blast-attack-shape.bin",0x3e99999a,kneeBlastShape),
                                 Ng2Blood::shurikenAvailable()&&loadShurikenShape(dir+L"\\ObliterationCombatData\\stock-knee-shuriken-segment.bin"),lowSwordAudio,armedSwordAudio,stockSwordNinja,qualifiedWoundedActions,clawArmShapeReady,
                                 Wounds::ownedRemainingSai,Wounds::controlRemainingSai,saiGrapplesLoaded(),
                                 clawLowShapeReady&&variants[ClawBlast].loaded,ownsWoundedStrike,
                                 clawLowShapeReady&&clawHoldLoaded(),
                                 enhancedClawLowShapeReady&&variants[EnhancedClawBlast].loaded&&clawHoldLoaded(true),
                                 Wounds::ownedRightClaw,Wounds::controlRightClaw,
                                 +[](unsigned clip,float frame,std::size_t& cursor){
                                     OtAudio::advance(clip,1,frame,0,cursor);
                                 },
                                 requestIncendiaryChild?nativeIncendiaryReady:nullptr,
                                 requestIncendiaryChild?launchClawIncendiary:nullptr,
                                 Wounds::ownedLeftClaw,Wounds::controlLeftClaw},directory);
    Wounds::initialize(base,directory,logger,severHead,
                       (variants[MechHeadVariant].loaded||variants[AriochHeadVariant].loaded)?severLivingHead:nullptr,
                       variants[GallaArmVariant].loaded,supportsFeet,Ng2Blood::cut,severFatalAerialHead,
                       WoundedBehavior::enhancedClawKneeReady(),Ng2Blood::registerWoundSurface,Ng2Blood::queueSamuraiCap);
    Wounds::configureLeftClawHandoff(WoundedBehavior::leftClawFollowReady);
    if(!kneeDecisionHook)logMessage("Knee behavior disabled: stock selector signature or hook mismatch.");
    RenderProfile::initialize(directory,logger);
    OtCamera::initialize(base,directory,cameraPair,logger);
    OtAudio::initialize(directory,logger);
    for(auto target:created)MH_QueueEnableHook(target);
    ready=true;
    if(MH_ApplyQueued()!=MH_OK) {
        ready=false;for(auto target:created){MH_DisableHook(target);MH_RemoveHook(target);}
        OtAudio::shutdown();
        logMessage("Finishers disabled: hook activation failed.");return false;
    }
    Ng2Blood::prepareWorldRenderer();
    logMessage("Experimental Dragon Sword finishers enabled for compatible exact living wounds.");
    return true;
}
}
