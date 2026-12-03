#pragma once
#include <algorithm>
#include <cstdint>
#include "sever_parts.h"

namespace Wounds {
// Sigma 1 uses the same Dragon Sword opening actions with these weapon kinds.
inline constexpr bool dragonSwordKind(uint16_t kind){return kind==1||kind==201;}
inline constexpr uint16_t Kitetsu=204,KitetsuLevel2=386,KitetsuLevel3=387,PlasmaSaberMk2=247;
inline constexpr uint16_t DualSwords=409,DualSwordsChild=353,VigoorianFlail=202,Nunchaku=38;
inline constexpr uint16_t Dabilahro=149,UnlaboredFlawlessness=225,DarkDragonBlade=205,WoodenSword=203;
inline constexpr uint16_t LunarStaffLevel1=299,LunarStaff=307,LunarStaffLevel3=308;
inline constexpr bool flailWeaponKind(uint16_t kind){return kind==VigoorianFlail||kind==Nunchaku;}
inline constexpr bool heavyBladeKind(uint16_t kind){
    return kind==Dabilahro||kind==UnlaboredFlawlessness||kind==DarkDragonBlade;
}
inline constexpr bool lunarStaffKind(uint16_t kind){
    return kind==LunarStaffLevel1||kind==LunarStaff||kind==LunarStaffLevel3;
}
inline constexpr bool bluntCutWeapon(uint16_t kind){
    return lunarStaffKind(kind)||kind==Nunchaku||kind==UnlaboredFlawlessness;
}
enum class WeaponOpening : uint8_t {
    None,SwordContinuation,DualContinuation,Dual,Flail,Lunar,
    DualClaw,DualCat,DualGalla,DualMech,DualHumanoid,DualBladeFiend,
    FlailClaw,FlailCat,FlailGalla,FlailMech,FlailHumanoid,FlailBladeFiend,FlailArms,
    LunarClaw,LunarCat,LunarGalla,LunarHumanoid,LunarBladeFiend,LunarFourth,FlailSpin,
    HeavyBlade,HeavyBladeCat,HeavyBladeClaw,HeavyBladeGalla,HeavyBladeMech,HeavyBladeHumanoid
};
inline constexpr bool alternateSwordKind(uint16_t kind){
    return kind==Kitetsu||kind==KitetsuLevel2||kind==KitetsuLevel3||kind==PlasmaSaberMk2;
}
// Snapshot of the host's real incoming selector input, before native aliasing.
// Raw hit IDs belong to Sigma1. The explicit attack adapter below applies the
// corresponding bounded Sigma2 contact rows; it never rewrites the host packet.
struct HitContext {
    uint16_t playerAction=0,motion=0,beforeHp=0,hitInput=0;
    uint8_t category=255,direction=0,context=0,motionClass=0,index=255;
    uintptr_t resource=0,model=0;
    uint64_t tick=0,generation=0;
    uint16_t nativeReaction=65535;
    bool groundedBrownKnee=false;
    bool unreactiveGallaOpening=false;
    uint8_t side=0;
    float playerFrame=-1;
};
struct PartSelection {unsigned part=PartCount,chance=0,sourceAttack=0,sourceReaction=0;};

inline bool dragonSwordOpening(const HitContext& hit){
    return (hit.playerAction==525&&hit.motion==400&&hit.hitInput==84)||
           (hit.playerAction==526&&hit.motion==401&&hit.hitInput==44)||
           (hit.playerAction==527&&hit.motion==402&&hit.hitInput==64);
}
inline bool dragonSwordComboEnd(const HitContext& hit){
    return hit.playerAction==532&&hit.motion==535&&hit.hitInput==64;
}
inline bool dragonSwordUnchargedRelease(const HitContext& hit){
    return hit.playerAction==612&&hit.motion==462&&hit.hitInput==120;
}
inline bool dragonSwordFlyingSwallow(const HitContext& hit){
    return hit.playerAction==1162&&hit.motion==494&&hit.hitInput==121;
}
inline bool swordSideStrikeNeedsClock(unsigned action,unsigned motion,unsigned context){
    return context==1&&((action==568&&motion==430)||(action==569&&motion==431));
}
inline bool alternateSwordDamageSource(uint16_t equipped,uint16_t source){
    // The upgraded Kitetsu inventory rows reference the same native weapon child.
    return alternateSwordKind(equipped)&&
        (source==equipped||((equipped==KitetsuLevel2||equipped==KitetsuLevel3)&&source==Kitetsu));
}
inline bool alternateSwordContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return alternateSwordDamageSource(equipped,source)&&
        (dragonSwordOpening(hit)||dragonSwordComboEnd(hit)||dragonSwordUnchargedRelease(hit)||dragonSwordFlyingSwallow(hit));
}
inline bool dualSwordOpening(uint16_t equipped,uint16_t source,const HitContext& hit,
                             unsigned side=4,unsigned context=1){
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&hit.playerAction==1866&&
        hit.motion==2700&&hit.hitInput==68&&!hit.category&&hit.direction==1&&
        hit.side==side&&hit.context==context&&hit.motionClass==2;
}
inline bool dualSwordDescent(uint16_t equipped,uint16_t source,const HitContext& hit){
    const bool aerial=hit.playerAction==1943&&hit.motion==2707&&hit.hitInput==187;
    // World 6142 and native 2742 are the same 63-frame pose.
    const bool matched=hit.playerAction==1878&&hit.motion==2742&&hit.hitInput==116;
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&
        (aerial||matched)&&!hit.category&&
        hit.direction==1&&hit.side==3&&hit.context==1&&hit.motionClass==2;
}
inline bool dualSwordThirdStrike(uint16_t equipped,uint16_t source,const HitContext& hit){
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&
        hit.playerAction==1868&&hit.motion==2702&&hit.hitInput==93&&!hit.category&&
        hit.direction==1&&hit.side==4&&hit.context==1&&hit.motionClass==2;
}
inline bool dualSwordFourthStrike(uint16_t equipped,uint16_t source,const HitContext& hit,unsigned context=1){
    // World 1742/6103 has one damage packet. Sigma's late input 69 is separate.
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&
        hit.playerAction==1869&&hit.motion==2703&&hit.hitInput==63&&!hit.category&&
        hit.direction==1&&(hit.side==3||hit.side==4)&&hit.context==context&&hit.motionClass==2;
}
inline bool dualSwordGroundedKnee(uint16_t equipped,uint16_t source,const HitContext& hit){
    // Sigma's grounded combo alternate uses its own mode-6 child and
    // input 50. The airborne descent and the short XY use other packets.
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&
        hit.playerAction==1925&&hit.motion==2760&&hit.hitInput==50&&!hit.category&&
        hit.direction==1&&hit.side==3&&hit.context==1&&hit.motionClass==2;
}
inline bool dualSwordAdvancingStrike(uint16_t equipped,uint16_t source,const HitContext& hit,unsigned context=1){
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&
        (hit.playerAction==1870||hit.playerAction==1871)&&hit.motion==2728&&hit.hitInput==116&&
        !hit.category&&hit.direction==1&&hit.side==3&&hit.context==context&&hit.motionClass==2;
}
inline bool dualSwordSecondStrike(uint16_t equipped,uint16_t source,const HitContext& hit,unsigned context=1){
    // World 1740 uses its continuation packet (234) on the same 67-frame pose.
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&
        hit.playerAction==1867&&hit.motion==2701&&hit.hitInput==52&&!hit.category&&
        hit.direction==1&&(hit.side==3||hit.side==4)&&hit.context==context&&hit.motionClass==2;
}
inline bool gallaDualSwordSecondStrike(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.side==4&&dualSwordSecondStrike(equipped,source,hit,5);
}
inline bool mechDualSwordSecondStrike(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.side==3&&dualSwordSecondStrike(equipped,source,hit);
}
inline bool gallaDualSwordFourthStrike(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.side==3&&dualSwordFourthStrike(equipped,source,hit,5);
}
inline bool gallaDualSwordContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.unreactiveGallaOpening&&
        (dualSwordOpening(equipped,source,hit,3,5)||gallaDualSwordSecondStrike(equipped,source,hit)||
         dualSwordAdvancingStrike(equipped,source,hit,5)||gallaDualSwordFourthStrike(equipped,source,hit));
}
inline bool dualSwordHumanoidContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return dualSwordOpening(equipped,source,hit)||dualSwordOpening(equipped,source,hit,3)||
        dualSwordSecondStrike(equipped,source,hit)||dualSwordThirdStrike(equipped,source,hit)||
        dualSwordFourthStrike(equipped,source,hit)||(hit.playerAction==1878&&dualSwordDescent(equipped,source,hit));
}
inline bool flailOpening(uint16_t equipped,uint16_t source,const HitContext& hit){
    const bool first=hit.playerAction==628&&hit.motion==1700&&hit.hitInput==68&&
        (hit.side==3||hit.side==4);
    const bool second=hit.playerAction==629&&hit.motion==1701&&hit.hitInput==69&&hit.side==4;
    return flailWeaponKind(equipped)&&source==equipped&&(first||second)&&!hit.category&&
        hit.direction==1&&hit.context==1&&hit.motionClass==2;
}
inline bool flailSweepingStrike(uint16_t equipped,uint16_t source,const HitContext& hit,unsigned context=1){
    return flailWeaponKind(equipped)&&source==equipped&&hit.playerAction==631&&hit.motion==1702&&
        (hit.hitInput==8||hit.hitInput==84)&&!hit.category&&hit.direction==1&&
        (hit.side==3||hit.side==4)&&hit.context==context&&hit.motionClass==2;
}
inline bool flailFinishingStrike(uint16_t equipped,uint16_t source,const HitContext& hit,unsigned context=1){
    // World 1400/1703 uses its middle packet. The first and last hits stay native.
    return flailWeaponKind(equipped)&&source==equipped&&hit.playerAction==633&&hit.motion==1703&&
        hit.hitInput==8&&!hit.category&&hit.direction==1&&(hit.side==3||hit.side==4)&&
        hit.context==context&&hit.motionClass==2;
}
inline bool flailArmCombo(uint16_t equipped,uint16_t source,const HitContext& hit,unsigned context=1){
    // The two original three-pulse poses have distinct native damage inputs.
    const bool normal=hit.playerAction==638&&hit.motion==1704&&hit.hitInput==69;
    const bool alternate=hit.playerAction==642&&hit.motion==1706&&hit.hitInput==68;
    return flailWeaponKind(equipped)&&source==equipped&&(normal||alternate)&&
        !hit.category&&hit.direction==1&&(hit.side==3||hit.side==4)&&hit.context==context&&hit.motionClass==2;
}
inline bool gallaFlailArmCombo(const HitContext& hit){
    return hit.side==3&&flailArmCombo(VigoorianFlail,VigoorianFlail,hit,5);
}
inline bool mechFlailArmCombo(const HitContext& hit){
    return hit.side==3&&flailArmCombo(VigoorianFlail,VigoorianFlail,hit);
}
inline bool flailClawContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return (flailOpening(equipped,source,hit)&&hit.side==4)||flailSweepingStrike(equipped,source,hit)||
        flailFinishingStrike(equipped,source,hit);
}
inline bool bladeFiendFlailOpening(uint16_t equipped,uint16_t source,const HitContext& hit){
    // World Arioch acquired the arm wound after the first damage pulse.
    return hit.playerAction==628&&hit.side==3&&hit.playerFrame>=8&&hit.playerFrame<11&&
        flailOpening(equipped,source,hit);
}
inline bool gallaFlailStrike(const HitContext& hit){
    // Native mode 30 is active for the last sweep from frame 15 to 21.
    return hit.playerAction==628&&hit.motion==1700&&hit.hitInput==68&&!hit.category&&
        hit.direction==1&&hit.side==4&&hit.context==5&&hit.motionClass==2&&
        hit.playerFrame>=15&&hit.playerFrame<21;
}
inline bool gallaFlailSweep(const HitContext& hit){
    return (flailSweepingStrike(VigoorianFlail,VigoorianFlail,hit,5)&&hit.side==(hit.hitInput==8?4:3))||
        (hit.side==3&&flailFinishingStrike(VigoorianFlail,VigoorianFlail,hit,5));
}
inline bool gallaFlailContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return flailWeaponKind(equipped)&&source==equipped&&hit.unreactiveGallaOpening&&
        (gallaFlailStrike(hit)||gallaFlailSweep(hit));
}
inline bool mechFlailSweepContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    // The currently fitted mechanized behavior has a right-arm path.
    return hit.side==3&&((hit.hitInput==84&&flailSweepingStrike(equipped,source,hit))||
        flailFinishingStrike(equipped,source,hit));
}
inline bool lunarDamageSource(uint16_t equipped,uint16_t source){
    // The original item catalog binds level 1 to child 297 and levels 2/3
    // to child 302. The native contact can also report the equipped item ID.
    return lunarStaffKind(equipped)&&(source==equipped||source==(equipped==LunarStaffLevel1?297:302));
}
inline bool lunarOpening(uint16_t equipped,uint16_t source,const HitContext& hit){
    const bool opening=hit.playerAction==1705&&hit.motion==2100&&hit.hitInput==84;
    const bool directional=hit.playerAction==1709&&hit.motion==2104&&hit.hitInput==84;
    const bool third=hit.playerAction==1707&&hit.motion==2102&&
        (hit.hitInput==5||(hit.hitInput==63&&equipped==LunarStaffLevel3));
    // The stock neutral swing carries this same damage packet on either contact side.
    // The directional attack and knee follow-up retain their individual side gates.
    return lunarDamageSource(equipped,source)&&(opening||directional||third)&&!hit.category&&hit.direction==1&&
        (hit.side==3||(opening&&hit.side==4))&&hit.context==1&&hit.motionClass==2;
}
inline bool lunarNeutralContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.playerAction==1705&&hit.side==3&&lunarOpening(equipped,source,hit);
}
inline bool lunarClawKneeContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.playerAction==1707&&lunarOpening(equipped,source,hit);
}
inline bool frontalGroundedContact(const HitContext& hit){
    return !hit.category&&hit.direction==1&&hit.context==1&&hit.motionClass==2;
}
enum class CutChoice { Arms, LeftArm, RightArm, LeftKnee, ShortKnee, FirstLeftArm };
struct WeaponContinuationRule {
    uint16_t action,motion,input,worldAction;
    uint8_t chance;
    CutChoice cut;
    bool kitetsu=true;
    bool receiverArmAliases=false;
    uint8_t firstFrame=0,lastFrame=0;
    uint8_t direction=1,side=0;
};

// The player pose matches all sampled axes. Only the paired native damage
// input is eligible when the original animation contains more than one hit.
inline constexpr WeaponContinuationRule swordContinuations[]{
    {528,409,46,940,50,CutChoice::Arms},
    {530,404,82,947,15,CutChoice::LeftKnee},
    {531,405,63,948,25,CutChoice::Arms},
    {539,488,63,957,30,CutChoice::LeftKnee,true,true},
    {542,537,76,960,40,CutChoice::LeftArm,false},
    {542,537,124,960,40,CutChoice::RightArm,false},
    {543,414,171,961,25,CutChoice::Arms},
    {544,415,113,962,25,CutChoice::Arms},
    {557,420,58,975,15,CutChoice::Arms,false,true},
    {558,422,58,976,15,CutChoice::Arms,false,true},
    {559,538,54,977,15,CutChoice::LeftKnee},
    {560,539,68,978,15,CutChoice::LeftKnee},
    // World 986/987 share the form-22/23 damage definitions, with a
    // different exact side and cutoff for each native child window.
    {568,430,114,986,15,CutChoice::LeftKnee,false,true,5,15,3,3},
    {569,431,117,987,15,CutChoice::LeftKnee,false,true,5,14,4,4},
    {570,432,117,989,25,CutChoice::LeftKnee,false,true},
    {571,433,114,990,25,CutChoice::LeftKnee,false,true},
    {574,438,114,993,25,CutChoice::LeftKnee,true,true},
    {575,439,117,994,25,CutChoice::LeftKnee,true,true},
    {576,442,117,995,25,CutChoice::LeftKnee,true,true},
    {577,443,114,996,25,CutChoice::LeftKnee,true,true},
    {595,423,68,1014,40,CutChoice::LeftKnee},
    {599,1422,11,1018,15,CutChoice::LeftKnee},
};
inline constexpr WeaponContinuationRule dualContinuations[]{
    {1872,2800,180,1748,40,CutChoice::ShortKnee},
    {1873,2729,103,1749,30,CutChoice::Arms,true,true},
    {1874,2805,171,1750,30,CutChoice::RightArm},
    {1874,2805,187,1750,30,CutChoice::RightArm},
    {1894,2833,46,1782,50,CutChoice::Arms},
    {1896,2769,180,1784,20,CutChoice::RightArm},
    {1897,2770,64,1785,30,CutChoice::LeftKnee},
    {1906,2816,120,1797,15,CutChoice::LeftKnee,true,true},
    {1908,2835,116,1798,50,CutChoice::FirstLeftArm,true,false,13,15},
    {1911,2837,134,1801,60,CutChoice::LeftKnee,true,true},
    {1913,2838,103,1803,20,CutChoice::Arms},
    {1914,2839,134,1804,35,CutChoice::LeftKnee,true,true},
    {1915,2840,78,1805,50,CutChoice::RightArm,true,true,14,17},
    {1915,2840,135,1805,50,CutChoice::LeftKnee,true,true,30,36},
    {1918,2773,99,1778,40,CutChoice::Arms},
    {1918,2773,62,1778,40,CutChoice::LeftKnee},
};
template<size_t Count>
inline const WeaponContinuationRule* weaponContinuation(const HitContext& hit,
    const WeaponContinuationRule (&rows)[Count],unsigned context=1){
    if(hit.category||(hit.side!=3&&hit.side!=4)||hit.context!=context||hit.motionClass!=2)return nullptr;
    const auto end=std::end(rows);
    const auto found=std::find_if(std::begin(rows),end,
        [&](const auto& row){
            return row.action==hit.playerAction&&row.motion==hit.motion&&row.input==hit.hitInput&&
                row.direction==hit.direction&&(!row.side||row.side==hit.side)&&
                (!row.lastFrame||(hit.playerFrame>=row.firstFrame&&hit.playerFrame<row.lastFrame));
        });
    return found==end?nullptr:found;
}
inline bool fiendDualContinuation(const WeaponContinuationRule& rule){
    return rule.receiverArmAliases||rule.worldAction==1784||rule.worldAction==1750;
}
inline bool gallaDualContinuation(const HitContext& hit){
    const auto rule=weaponContinuation(hit,dualContinuations,5);
    return hit.side==3&&rule&&fiendDualContinuation(*rule);
}
inline bool mechDualContinuation(const HitContext& hit){
    const auto rule=weaponContinuation(hit,dualContinuations);
    return hit.side==3&&rule&&fiendDualContinuation(*rule);
}
inline bool mechSwordContinuation(const HitContext& hit){
    const auto rule=weaponContinuation(hit,swordContinuations);
    if(hit.side!=3||!rule)return false;
    switch(rule->worldAction){
    case 977:case 978:case 986:case 1014:case 1018:return true;
    default:return false;
    }
}
inline bool mechSwordContact(const HitContext& hit){
    return (hit.side==3&&frontalGroundedContact(hit)&&
            (dragonSwordOpening(hit)||dragonSwordComboEnd(hit)))||mechSwordContinuation(hit);
}
inline bool dualContinuationNeedsClock(unsigned action,unsigned motion,unsigned context){
    if(action==1915&&motion==2840)return context==1||context==2||context==5;
    return context==1&&action==1908&&motion==2835;
}
inline bool dualContinuationContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return equipped==DualSwords&&(source==DualSwords||source==DualSwordsChild)&&
        weaponContinuation(hit,dualContinuations);
}
inline bool swordContinuationContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    if(!((dragonSwordKind(equipped)&&dragonSwordKind(source))||alternateSwordDamageSource(equipped,source)))
        return false;
    const auto match=weaponContinuation(hit,swordContinuations);
    const bool kitetsu=alternateSwordKind(equipped)&&equipped!=PlasmaSaberMk2;
    return match&&(!kitetsu||match->kitetsu);
}
inline bool lunarSecondContinuation(uint16_t equipped,uint16_t source,const HitContext& hit){
    const bool late=hit.hitInput==84&&(hit.side==3||hit.side==4);
    // The max-grade original 2040 also removes an arm on its first packet.
    const bool maxEarly=equipped==LunarStaffLevel3&&hit.hitInput==82&&(hit.side==3||hit.side==4);
    return lunarDamageSource(equipped,source)&&hit.playerAction==1706&&hit.motion==2101&&
        (late||maxEarly)&&frontalGroundedContact(hit);
}
inline bool lunarArmLight(uint16_t equipped,uint16_t source,const HitContext& hit){
    return (hit.playerAction!=1707&&lunarOpening(equipped,source,hit))||
        lunarSecondContinuation(equipped,source,hit);
}
inline bool lunarCatFollowup(uint16_t equipped,uint16_t source,const HitContext& hit){
    return (hit.side==4||(equipped==LunarStaffLevel3&&hit.hitInput==82))&&
        lunarSecondContinuation(equipped,source,hit);
}
inline bool gallaLunarStrike(const HitContext& hit){
    // The movement entry uses the native form-5 damage definition.
    return hit.playerAction==1709&&hit.motion==2104&&hit.hitInput==84&&!hit.category&&
        hit.direction==2&&hit.side==3&&hit.context==5&&hit.motionClass==2;
}
inline bool gallaLunarContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return lunarDamageSource(equipped,source)&&hit.unreactiveGallaOpening&&gallaLunarStrike(hit);
}
inline bool lunarFourthPacket(const HitContext& hit,unsigned context=1){
    return hit.playerAction==1708&&hit.motion==2103&&(hit.hitInput==132||hit.hitInput==127)&&
        !hit.category&&hit.direction==1&&(hit.side==3||hit.side==4)&&hit.context==context&&hit.motionClass==2;
}
inline bool lunarFourthContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return equipped!=LunarStaffLevel1&&lunarDamageSource(equipped,source)&&lunarFourthPacket(hit);
}
inline bool flailSpinPacket(const HitContext& hit,unsigned context=1){
    return hit.playerAction==656&&hit.motion==1738&&(hit.hitInput==68||hit.hitInput==19)&&
        !hit.category&&hit.direction==1&&(hit.side==3||hit.side==4)&&hit.context==context&&hit.motionClass==2;
}
inline bool flailKneeFollowupPacket(const HitContext& hit,unsigned context=1){
    return hit.playerAction==655&&hit.motion==1742&&hit.hitInput==8&&!hit.category&&
        hit.direction==1&&(hit.side==3||hit.side==4)&&hit.context==context&&hit.motionClass==2;
}
inline bool flailExtensionPacket(const HitContext& hit,unsigned context=1){
    return flailSpinPacket(hit,context)||flailKneeFollowupPacket(hit,context);
}
inline bool flailExtensionContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return flailWeaponKind(equipped)&&source==equipped&&flailExtensionPacket(hit);
}
inline bool gallaExtendedLunarOrFlail(const HitContext& hit){
    return hit.side==3&&(lunarFourthPacket(hit,5)||flailExtensionPacket(hit,5));
}
inline bool flailCatOpening(uint16_t equipped,uint16_t source,const HitContext& hit){
    // Sigma's 1726 combo strike precedes the later 9355 Flail variant.
    return flailWeaponKind(equipped)&&source==equipped&&
        hit.playerAction==643&&hit.motion==1726&&frontalGroundedContact(hit);
}
inline bool heavyBladeDamagePacket(const HitContext& hit){
    if(hit.playerAction==676)return hit.motion==1903&&hit.hitInput==185;
    constexpr unsigned inputs[]{46,185,124};
    if(hit.playerAction<667||hit.playerAction>669)return false;
    const auto step=hit.playerAction-667;
    return hit.motion==1900+step&&hit.hitInput==inputs[step];
}
inline bool heavyBladeOpening(uint16_t equipped,uint16_t source,const HitContext& hit){
    if(!heavyBladeKind(equipped)||source!=equipped||!frontalGroundedContact(hit)||!heavyBladeDamagePacket(hit))
        return false;
    // The native continuation after 669 has an explicit Dabilahro item gate.
    if(hit.playerAction==676)return equipped==Dabilahro&&hit.side==3;
    return hit.side==3||hit.side==4;
}
inline bool humanoidHeavyBladeContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.playerAction!=676&&heavyBladeOpening(equipped,source,hit);
}
inline bool gallaHeavyBladeStrike(const HitContext& hit){
    return !hit.category&&hit.direction==1&&hit.side==3&&hit.context==5&&hit.motionClass==2&&
        heavyBladeDamagePacket(hit);
}
inline bool mechHeavyBladeContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return hit.side==3&&heavyBladeOpening(equipped,source,hit);
}
inline bool gallaHeavyBladeContact(uint16_t equipped,uint16_t source,const HitContext& hit){
    return heavyBladeKind(equipped)&&source==equipped&&hit.unreactiveGallaOpening&&
        (hit.playerAction!=676||equipped==Dabilahro)&&gallaHeavyBladeStrike(hit);
}
struct LunarSourceLight { unsigned worldAction,sigmaAction,chance; bool alternateArm; };
inline LunarSourceLight lunarSourceLight(const HitContext& hit,uint16_t equipped){
    // World condition 0x83 uses the held slot's zero-based upgrade grade.
    // The fitted host level-two and level-three staves share damage child 302.
    const bool max=equipped==LunarStaffLevel3;
    switch(hit.playerAction){
    case 1705:return max?LunarSourceLight{2039,2258,20,true}:LunarSourceLight{2036,2255,10,false};
    case 1706:return max?LunarSourceLight{2040,2259,30,true}:LunarSourceLight{2037,2256,15,true};
    case 1707:return max?LunarSourceLight{2041,2260,30,false}:LunarSourceLight{2038,2257,20,false};
    default:return {2044,2263,40,true};
    }
}
inline LunarSourceLight lunarSourceFourth(uint16_t equipped){
    // The original selector checks minimum grade two before the grade-one alternatives.
    return equipped==LunarStaffLevel3?LunarSourceLight{2100,2319,50,false}:
        LunarSourceLight{2042,2261,20,false};
}
inline constexpr bool humanoidArmParameters(unsigned parameters){
    return parameters==1238||parameters==1265||parameters==1336;
}
inline constexpr std::array<unsigned,4> weaponArmRows(unsigned parameters){
    switch(parameters){
    case 1093:return {688,686,689,687};
    case 1089:return {483,481,484,482};
    case 1238:return {402,400,403,401};
    case 1265:return {495,493,496,494};
    case 1336:return {491,489,492,490};
    default:return {};
    }
}
inline constexpr unsigned weaponKneeRow(unsigned parameters){
    return parameters==1089?836u:parameters==1336?846u:parameters==1265?859u:
        parameters==1093?1037u:0u;
}
inline constexpr int DoubleNaturalCutOdds=-2;
inline constexpr unsigned naturalCutChance(unsigned chance,int configuredChance){
    if(configuredChance>=0)return static_cast<unsigned>(configuredChance);
    return configuredChance==DoubleNaturalCutOdds?std::min(100u,chance*2):chance;
}
inline unsigned weaponCutChance(WeaponOpening weapon,unsigned parameters,unsigned chance,int configuredChance){
    if(configuredChance>=0||!chance||chance>=100)return naturalCutChance(chance,configuredChance);
    // World item-key observations for the original Mechanized receiver.
    if(parameters==1181&&(weapon==WeaponOpening::None||weapon==WeaponOpening::SwordContinuation||
       weapon==WeaponOpening::DualMech||weapon==WeaponOpening::DualContinuation||
       weapon==WeaponOpening::FlailMech||weapon==WeaponOpening::FlailArms||weapon==WeaponOpening::FlailSpin||
       weapon==WeaponOpening::LunarFourth))
        return naturalCutChance(std::max(1u,chance*2u/100u),configuredChance);
    // Enma 33 uses type-70 key 2 in the original Sigma 2 Claw resources.
    if((parameters==1089&&weapon==WeaponOpening::HeavyBladeClaw)||
       (parameters==1336&&weapon==WeaponOpening::HeavyBladeHumanoid))
        return naturalCutChance(std::max(1u,chance*15u/100u),configuredChance);
    return naturalCutChance(chance,configuredChance);
}
template<class Roll> PartSelection selectWeaponOpening(const HitContext& hit,WeaponOpening weapon,
                                                        int chanceOverride,Roll&& roll,unsigned currentWounds,
                                                        unsigned parameters=1093,uint16_t equipped=0){
    if(currentWounds)return {};
    const auto staffItem=equipped==LunarStaffLevel3?LunarStaffLevel3:LunarStaff;
    PartSelection candidate;
    unsigned alternateReaction=0,alternatePart=PartCount;
    const auto admitted=[&](unsigned chance){
        return chance==100||(chance&&chance<100&&
            std::clamp(roll(),0.0f,0.99999f)<static_cast<float>(chance)/100.0f);
    };
    const auto selectArmRows=[&](unsigned action,unsigned baseChance,unsigned receiver,
                                 unsigned first=0,unsigned end=4)->PartSelection{
        const auto chance=weaponCutChance(weapon,receiver,baseChance,chanceOverride);
        // Enma's Sigma 2 entries have their own indices for the same ordered poses.
        const auto reactions=receiver==1093&&weapon==WeaponOpening::HeavyBlade?
            std::array<unsigned,4>{696,694,697,695}:weaponArmRows(receiver);
        for(unsigned i=first;i<end;++i)
            if(reactions[i]&&admitted(chance))return {i<2?LeftArm:RightArm,chance,action,reactions[i]};
        return {};
    };
    constexpr unsigned sourceHeavyLights[]{1706,1708,1709};
    // The actual World contact selected these kind-4 rows. The matching
    // Ryu 726 type-12 rows: Dual 0xcb110, Flail 0xcc2a4, Lunar 0xcc13c.
    if(weapon==WeaponOpening::SwordContinuation||weapon==WeaponOpening::DualContinuation){
        const bool dual=weapon==WeaponOpening::DualContinuation;
        const auto rule=dual?weaponContinuation(hit,dualContinuations,parameters==1110?5:1):
                             weaponContinuation(hit,swordContinuations);
        if(!rule)return {};
        const bool directionalSword=rule->worldAction==986||rule->worldAction==987;
        if(directionalSword&&humanoidArmParameters(parameters))return {};
        if(rule->cut==CutChoice::ShortKnee){
            const auto first=weaponKneeRow(parameters);
            if(!first)return {};
            candidate={LeftLeg,rule->chance,rule->worldAction,first-1};
        }else if(rule->cut==CutChoice::FirstLeftArm){
            return selectArmRows(rule->worldAction,rule->chance,parameters,0,1);
        }else if(!dual&&(parameters==1181||parameters==1110)){
            const bool galla=parameters==1110;
            if(galla?!directionalSword:!mechSwordContinuation(hit))return {};
            // The original group orders right then left in both banks.
            candidate={RightArm,rule->chance,rule->worldAction,galla?135u:83u};
            alternateReaction=galla?136:84;alternatePart=LeftArm;
        }else if(parameters==1110||parameters==1181){
            const bool galla=parameters==1110;
            if(!dual||!fiendDualContinuation(*rule)||hit.side!=3||
               (galla&&!hit.unreactiveGallaOpening))return {};
            const bool left=rule->receiverArmAliases&&rule->cut==CutChoice::Arms;
            const unsigned rightReaction=galla?135:83,leftReaction=galla?136:84;
            candidate={left?LeftArm:RightArm,rule->chance,rule->worldAction,left?leftReaction:rightReaction};
            if(rule->receiverArmAliases&&rule->cut!=CutChoice::RightArm){
                alternateReaction=left?rightReaction:leftReaction;
                alternatePart=left?RightArm:LeftArm;
            }
        }else if(parameters==1115||parameters==776){
            const bool cat=parameters==1115;
            if(cat&&rule->worldAction!=(dual?1784:940)&&!(dual&&rule->worldAction==1750)&&!rule->receiverArmAliases)
                return {};
            if(cat&&rule->receiverArmAliases&&rule->cut==CutChoice::LeftKnee){
                // This original Cat group maps the same contact to two ordered arms.
                candidate={RightArm,rule->chance,rule->worldAction,77};
                alternateReaction=78;alternatePart=LeftArm;
            }else if(rule->cut==CutChoice::LeftKnee)candidate={LeftLeg,rule->chance,rule->worldAction,111};
            else{
                const bool right=rule->cut==CutChoice::RightArm;
                const unsigned leftReaction=parameters==1115?78:72,rightReaction=parameters==1115?77:71;
                candidate={right?RightArm:LeftArm,rule->chance,rule->worldAction,right?rightReaction:leftReaction};
                if(rule->cut==CutChoice::Arms){alternateReaction=rightReaction;alternatePart=RightArm;}
            }
        }else if(rule->cut==CutChoice::LeftKnee){
            const auto first=weaponKneeRow(parameters);
            if(!first)return {};
            candidate={LeftLeg,rule->chance,rule->worldAction,first};
            alternateReaction=first-1;
        }else{
            const unsigned first=rule->cut==CutChoice::RightArm?2:0;
            const unsigned end=rule->cut==CutChoice::LeftArm?2:4;
            return selectArmRows(rule->worldAction,rule->chance,parameters,first,end);
        }
    }
    else if(weapon==WeaponOpening::Dual&&dualSwordOpening(DualSwords,DualSwords,hit))
        return selectArmRows(1739,10,1093);
    else if(weapon==WeaponOpening::Dual&&dualSwordThirdStrike(DualSwords,DualSwords,hit))
        // World 1741/6102 input 228 committed shared 500 after the normal third hit.
        candidate={LeftArm,15,1741,688};
    else if(weapon==WeaponOpening::Dual&&dualSwordDescent(DualSwords,DualSwords,hit)){
        // World 1810/6142 naturally severed the same arm on a living kind-4 receiver.
        candidate={LeftArm,20,1810,688};
        if(hit.playerAction==1878&&parameters==1093)alternateReaction=686;
    }
    else if(weapon==WeaponOpening::Dual&&parameters==1093&&
            dualSwordGroundedKnee(DualSwords,DualSwords,hit)){
        // Both World 1752/6245 knee entries use the same cut location.
        candidate={LeftLeg,10,1752,1037};
        alternateReaction=1036;
    }
    else if(weapon==WeaponOpening::DualClaw&&parameters==1089&&
            dualSwordGroundedKnee(DualSwords,DualSwords,hit)){
        // PC 1969/6245 matches World 785/501 then 784/505.
        candidate={LeftLeg,10,1969,836};
        alternateReaction=835;
    }
    else if(weapon==WeaponOpening::DualClaw&&parameters==1089&&
            dualSwordOpening(DualSwords,DualSwords,hit,3))
        // World kind8, ordinary 1739/6100, 800->740 and mask0->4.
        // A separate original first hit committed 476/510. Keep all four ordered responses.
        return selectArmRows(1739,10,1089);
    else if(weapon==WeaponOpening::DualClaw&&parameters==1089&&
            dualSwordThirdStrike(DualSwords,DualSwords,hit))
        // PC 1089 retains both arm durations in native receiver order.
        return selectArmRows(1959,15,1089);
    else if((weapon==WeaponOpening::Dual||weapon==WeaponOpening::DualClaw)&&
            parameters==(weapon==WeaponOpening::DualClaw?1089u:1093u)&&
            dualSwordAdvancingStrike(DualSwords,DualSwords,hit))
        // World 1746 belongs to the original living 0x0c01 arm group 133.
        return selectArmRows(1746,30,parameters);
    else if((weapon==WeaponOpening::Dual||weapon==WeaponOpening::DualClaw)&&
            parameters==(weapon==WeaponOpening::DualClaw?1089u:1093u)&&
            dualSwordSecondStrike(DualSwords,DualSwords,hit))
        // World 760 and 757 use the short and long right-arm outcomes in this order.
        return selectArmRows(1740,10,parameters,2,4);
    else if(weapon==WeaponOpening::DualCat&&parameters==1115&&
            dualSwordSecondStrike(DualSwords,DualSwords,hit))
        candidate={RightArm,10,1740,77};
    else if((weapon==WeaponOpening::Dual||weapon==WeaponOpening::DualClaw)&&
            parameters==(weapon==WeaponOpening::DualClaw?1089u:1093u)&&
            dualSwordFourthStrike(DualSwords,DualSwords,hit))
        return selectArmRows(1742,30,parameters,0,2);
    else if(weapon==WeaponOpening::DualCat&&parameters==1115&&dualSwordFourthStrike(DualSwords,DualSwords,hit))
        candidate={LeftArm,30,1742,78};
    else if(weapon==WeaponOpening::DualHumanoid&&humanoidArmParameters(parameters)&&
            dualSwordHumanoidContact(DualSwords,DualSwords,hit)){
        switch(hit.playerAction){
        case 1866:return selectArmRows(1957,10,parameters);
        case 1867:return selectArmRows(1958,10,parameters,2,4);
        case 1868:return selectArmRows(1959,15,parameters);
        case 1869:return selectArmRows(1960,30,parameters,0,2);
        case 1878:return selectArmRows(2029,20,parameters,0,2);
        }
    }
    else if(weapon==WeaponOpening::DualMech&&
            mechDualSwordSecondStrike(DualSwords,DualSwords,hit))
        candidate={RightArm,10,1740,83};
    else if(weapon==WeaponOpening::DualCat&&parameters==1115&&
            (dualSwordOpening(DualSwords,DualSwords,hit)||dualSwordThirdStrike(DualSwords,DualSwords,hit))){
        const bool later=hit.playerAction==1868;
        candidate={LeftArm,later?15u:10u,later?1959u:1957u,78};
        alternateReaction=77;alternatePart=RightArm;
    }
    else if(weapon==WeaponOpening::DualCat&&parameters==1115&&
            dualSwordAdvancingStrike(DualSwords,DualSwords,hit))
        // Native World 1746/6128 committed a living Werewolf's left arm.
        candidate={LeftArm,30,1746,78};
    else if(weapon==WeaponOpening::DualGalla&&gallaDualSwordContact(DualSwords,DualSwords,hit)){
        // World 1739 and the late strike of 1740 both committed right-arm
        // reaction 130/shared260, which maps to the existing PC1109 action 135.
        if(hit.playerAction==1869)candidate={LeftArm,30,1742,136};
        else if(hit.motion==2728)candidate={RightArm,30,1746,135};
        else candidate={RightArm,10,hit.playerAction==1867?1740u:1739u,135};
    }
    else if(weapon==WeaponOpening::DualBladeFiend){
        // World 776 supplies separate detached-arm and knee reactions for Arioch.
        if(dualSwordHumanoidContact(DualSwords,DualSwords,hit)){
            constexpr unsigned attacks[]{1739,1740,1741,1742};
            constexpr unsigned chances[]{10,10,15,30};
            if(hit.playerAction==1878)candidate={LeftArm,20,1810,72};
            else{
                const unsigned step=hit.playerAction-1866;
                const bool right=step==1;
                candidate={right?RightArm:LeftArm,chances[step],attacks[step],right?71u:72u};
                if(step==0||step==2){alternateReaction=71;alternatePart=RightArm;}
            }
        }else if(dualSwordGroundedKnee(DualSwords,DualSwords,hit))
            candidate={LeftLeg,10,1752,111};
    }
    else if(weapon==WeaponOpening::FlailBladeFiend){
        if(bladeFiendFlailOpening(VigoorianFlail,VigoorianFlail,hit))
            candidate={RightArm,5,1393,71};
        else if(flailSweepingStrike(VigoorianFlail,VigoorianFlail,hit)){
            const bool right=hit.hitInput==84;
            candidate={right?RightArm:LeftArm,15,1398,right?71u:72u};
        }else if(flailFinishingStrike(VigoorianFlail,VigoorianFlail,hit))
            candidate={LeftLeg,20,1400,111};
    }
    else if(weapon==WeaponOpening::LunarFourth||weapon==WeaponOpening::FlailSpin){
        const bool staff=weapon==WeaponOpening::LunarFourth;
        const bool kneeFollowup=!staff&&hit.playerAction==655;
        const bool first=kneeFollowup||hit.hitInput==(staff?132:68);
        const auto staffSource=lunarSourceFourth(equipped);
        const unsigned attack=staff?staffSource.worldAction:kneeFollowup?1424:1425;
        const unsigned chance=staff?staffSource.chance:kneeFollowup?20:15;
        if(parameters==1110){
            if(!hit.unreactiveGallaOpening||!gallaExtendedLunarOrFlail(hit))return {};
            candidate={RightArm,chance,attack,first&&!staff?135u:141u};
            if(first){alternateReaction=136;alternatePart=LeftArm;}
        }else if(parameters==1181){
            if(hit.side!=3)return {};
            candidate={RightArm,chance,attack,first&&!staff?83u:86u};
            if(first){alternateReaction=84;alternatePart=LeftArm;}
        }else if(parameters==1115){
            candidate={RightArm,chance,attack,77};
            if(first){alternateReaction=78;alternatePart=LeftArm;}
        }else if(parameters==776){
            // Original Arioch primary 778 uses category 1 and right-arm node 7
            // on short response 304. Category 2 and node 10 belong to 305.
            candidate=first?PartSelection{LeftLeg,chance,attack,staff?112u:111u}:
                            PartSelection{RightArm,chance,attack,74};
        }else if(first){
            switch(parameters){
            case 1093:candidate={LeftLeg,chance,attack,staff?1131u:1037u};if(!staff)alternateReaction=1036;break;
            case 1089:candidate={LeftLeg,chance,attack,staff?878u:836u};if(!staff)alternateReaction=835;break;
            case 1265:
                if(!kneeFollowup){candidate={LeftLeg,chance,attack,staff?901u:859u};if(!staff)alternateReaction=858;}
                break;
            case 1336:
                if(!kneeFollowup){candidate={LeftLeg,chance,attack,staff?888u:846u};if(!staff)alternateReaction=845;}
                break;
            }
        }else{
            switch(parameters){
            case 1093:candidate={RightArm,chance,attack,715};break;
            case 1089:candidate={RightArm,chance,attack,510};break;
            case 1238:candidate={RightArm,chance,attack,429};break;
            case 1265:candidate={RightArm,chance,attack,522};break;
            case 1336:candidate={RightArm,chance,attack,518};break;
            }
        }
    }
    else if(weapon==WeaponOpening::LunarBladeFiend){
        const auto source=lunarSourceLight(hit,equipped);
        if(lunarClawKneeContact(staffItem,staffItem,hit))candidate={LeftLeg,source.chance,source.worldAction,112};
        else if(lunarNeutralContact(staffItem,staffItem,hit)||
                lunarSecondContinuation(staffItem,staffItem,hit)){
            candidate={LeftArm,source.chance,source.worldAction,75};
            if(source.alternateArm){alternateReaction=74;alternatePart=RightArm;}
        }
    }
    else if(weapon==WeaponOpening::FlailArms){
        const bool alternate=hit.playerAction==642;
        const unsigned attack=alternate?1409:1405,chance=alternate?5:20;
        if(parameters==1110){
            if(!hit.unreactiveGallaOpening||!gallaFlailArmCombo(hit))return {};
            candidate={LeftArm,chance,attack,136};alternateReaction=135;alternatePart=RightArm;
        }else if(parameters==1181){
            if(!mechFlailArmCombo(hit))return {};
            candidate={LeftArm,chance,attack,84};alternateReaction=83;alternatePart=RightArm;
        }else if(flailArmCombo(VigoorianFlail,VigoorianFlail,hit)){
            if(parameters==1115||parameters==776){
                const bool arioch=parameters==776;
                candidate={LeftArm,chance,attack,arioch?72u:78u};
                alternateReaction=arioch?71:77;alternatePart=RightArm;
            }else return selectArmRows(attack,chance,parameters);
        }
    }
    else if(weapon==WeaponOpening::FlailHumanoid&&humanoidArmParameters(parameters)&&
            flailSweepingStrike(VigoorianFlail,VigoorianFlail,hit)){
        const unsigned first=hit.hitInput==84?2:0;
        return selectArmRows(1573,15,parameters,first,first+2);
    }
    else if(weapon==WeaponOpening::LunarHumanoid&&humanoidArmParameters(parameters)&&
            lunarArmLight(staffItem,staffItem,hit)){
        const auto source=lunarSourceLight(hit,equipped);
        // The original 550 and 560 entries use the short left- and right-arm poses.
        candidate={LeftArm,source.chance,source.sigmaAction,
                   parameters==1238?428u:parameters==1265?521u:517u};
        if(source.alternateArm){alternateReaction=candidate.sourceReaction+1;alternatePart=RightArm;}
    }
    else if(weapon==WeaponOpening::HeavyBladeHumanoid&&humanoidArmParameters(parameters)&&
            humanoidHeavyBladeContact(Dabilahro,Dabilahro,hit)){
        const unsigned step=hit.playerAction-667;
        return selectArmRows(sourceHeavyLights[step],step?20:15,parameters,0,step==2?4:2);
    }
    else if(weapon==WeaponOpening::Flail&&flailOpening(VigoorianFlail,VigoorianFlail,hit)){
        // The direct second hit uses the original 1037/shared 501 knee row.
        if(hit.playerAction==629)candidate={LeftLeg,10,1394,1037};
        else candidate=hit.side==3?PartSelection{RightArm,5,1393,689}:PartSelection{LeftArm,5,1393,686};
    }
    else if(weapon==WeaponOpening::Flail&&parameters==1093&&
            flailSweepingStrike(VigoorianFlail,VigoorianFlail,hit)){
        // World 1398 shares pose 1702. Its first and continuation hit rows
        // admit two left or two right responses, respectively.
        const unsigned first=hit.hitInput==84?2:0;
        return selectArmRows(1398,15,1093,first,first+2);
    }
    else if((weapon==WeaponOpening::Flail||weapon==WeaponOpening::FlailClaw)&&
            parameters==(weapon==WeaponOpening::FlailClaw?1089u:1093u)&&
            flailFinishingStrike(VigoorianFlail,VigoorianFlail,hit)){
        const bool claw=weapon==WeaponOpening::FlailClaw;
        candidate={LeftLeg,20,1400,claw?836u:1037u};
        alternateReaction=claw?835u:1036u;
    }
    else if(weapon==WeaponOpening::FlailClaw&&parameters==1089&&
            flailClawContact(VigoorianFlail,VigoorianFlail,hit)){
        // PC 1569/1701 selects Claw 836/shared 501 for the exact second hit.
        if(hit.playerAction==629)candidate={LeftLeg,10,1569,836};
        else if(hit.playerAction==631){
            const unsigned first=hit.hitInput==84?2:0;
            return selectArmRows(1398,15,1089,first,first+2);
        }
        // World alias group 133 orders 475,473,476,474. The fitted
        // PC actions retain the shared 500,504,510,511 clips.
        else return selectArmRows(1393,5,1089);
    }
    else if((weapon==WeaponOpening::Lunar||weapon==WeaponOpening::LunarClaw)&&
            parameters==(weapon==WeaponOpening::LunarClaw?1089u:1093u)){
        const bool claw=weapon==WeaponOpening::LunarClaw;
        const auto source=lunarSourceLight(hit,equipped);
        if(lunarClawKneeContact(staffItem,staffItem,hit))
            // The original 551 entry plays the shared 501 knee pose.
            candidate={LeftLeg,source.chance,source.worldAction,claw?878u:1079u};
        else if(lunarArmLight(staffItem,staffItem,hit)){
            candidate={LeftArm,source.chance,source.worldAction,claw?509u:714u};
            if(source.alternateArm){alternateReaction=claw?510:715;alternatePart=RightArm;}
        }
    }
    else if(weapon==WeaponOpening::FlailGalla&&gallaFlailContact(VigoorianFlail,VigoorianFlail,hit)){
        // The original last Flail pulse committed 130/shared 260 on Vangelf.
        if(hit.playerAction==631){
            const bool right=hit.hitInput==84;
            candidate={right?RightArm:LeftArm,15,1398,right?135u:136u};
        }else if(hit.playerAction==633){
            candidate={RightArm,20,1400,135};
            alternateReaction=136;alternatePart=LeftArm;
        }else candidate={RightArm,5,1393,135};
    }
    else if(weapon==WeaponOpening::FlailMech&&mechFlailSweepContact(VigoorianFlail,VigoorianFlail,hit))
        candidate=hit.playerAction==633?PartSelection{RightArm,20,1400,83}:PartSelection{RightArm,15,1398,83};
    else if(weapon==WeaponOpening::LunarGalla&&gallaLunarContact(LunarStaff,LunarStaff,hit))
        // World 2044/7604 produced 136/shared 265 and right-arm loss on Vangelf.
        candidate={RightArm,40,2044,141};
    else if(weapon==WeaponOpening::LunarCat&&parameters==1115){
        const auto source=lunarSourceLight(hit,equipped);
        if(lunarNeutralContact(staffItem,staffItem,hit)||lunarCatFollowup(staffItem,staffItem,hit))
            candidate={LeftArm,source.chance,source.worldAction,72};
    }
    else if(weapon==WeaponOpening::FlailCat&&parameters==1115&&flailCatOpening(VigoorianFlail,VigoorianFlail,hit))
        // World Werewolf reaction 68 and Sigma 2 reaction 77 both use 300.
        candidate={RightArm,40,1446,77};
    else if(weapon==WeaponOpening::FlailCat&&parameters==1115&&
            flailSweepingStrike(VigoorianFlail,VigoorianFlail,hit)){
        const bool right=hit.hitInput==84;
        candidate={right?RightArm:LeftArm,15,1398,right?77u:78u};
    }
    else if(weapon==WeaponOpening::FlailCat&&parameters==1115&&
            flailFinishingStrike(VigoorianFlail,VigoorianFlail,hit)){
        candidate={RightArm,20,1400,77};
        alternateReaction=78;alternatePart=LeftArm;
    }
    else if(weapon==WeaponOpening::HeavyBladeGalla||weapon==WeaponOpening::HeavyBladeMech){
        const bool galla=weapon==WeaponOpening::HeavyBladeGalla;
        if(galla?!gallaHeavyBladeContact(Dabilahro,Dabilahro,hit):!mechHeavyBladeContact(Dabilahro,Dabilahro,hit))
            return {};
        // Vangelf 1110 and mechanized 1181 have the same authored arm
        // order and separate receiver-specific reactions.
        const unsigned left=galla?136u:84u,right=galla?135u:83u;
        if(hit.playerAction==676){
            candidate={RightArm,25,1711,right};
            alternateReaction=left;alternatePart=LeftArm;
        }else{
            const auto step=hit.playerAction-667;
            candidate={LeftArm,step?20u:15u,sourceHeavyLights[step],left};
            if(step==2){alternateReaction=right;alternatePart=RightArm;}
        }
    }
    else if((weapon==WeaponOpening::HeavyBlade||weapon==WeaponOpening::HeavyBladeCat||
             weapon==WeaponOpening::HeavyBladeClaw)&&heavyBladeOpening(Dabilahro,Dabilahro,hit)){
        const bool cat=weapon==WeaponOpening::HeavyBladeCat;
        const bool claw=weapon==WeaponOpening::HeavyBladeClaw;
        if(parameters!=(cat?1115u:claw?1089u:1093u))return {};
        if(hit.playerAction==676){
            // Enma 1711/8103 selects each receiver's ordered left-knee rows.
            candidate={LeftLeg,25,1711,cat?150u:claw?836u:1089u};
            alternateReaction=cat?0u:claw?835u:1088u;
        }else{
            const auto step=hit.playerAction-667;
            const unsigned chance=step?20:15;
            if(!cat)return selectArmRows(sourceHeavyLights[step],chance,parameters,0,step==2?4:2);
            candidate={LeftArm,chance,sourceHeavyLights[step],78};
            if(step==2){alternateReaction=77;alternatePart=RightArm;}
        }
    }
    if(candidate.part==PartCount)return {};
    candidate.chance=weaponCutChance(weapon,parameters,candidate.chance,chanceOverride);
    if(admitted(candidate.chance))return candidate;
    if(alternateReaction&&admitted(candidate.chance)){
        if(alternatePart<PartCount)candidate.part=alternatePart;
        candidate.sourceReaction=alternateReaction;
        return candidate;
    }
    return {};
}
enum class FatalWeaponGear : uint8_t { Lunar, LunarStandard, LunarUpgraded, LunarMax, Flail, FlailHead, Dual, DualHead, DualClawDeath, SwordHead, HeavyBlade, Dabilahro, SwordContinuation, DualContinuation };
inline bool fatalHeadNeedsClock(unsigned action,unsigned motion){
    return (action==632&&motion==1710)||(action==636&&motion==1717)||
        (action==1872&&motion==2800)||(action==1917&&motion==2772);
}
inline bool fatalHeadGear(FatalWeaponGear gear){
    return gear==FatalWeaponGear::FlailHead||gear==FatalWeaponGear::DualHead||gear==FatalWeaponGear::SwordHead;
}
inline bool fatalHeadWindow(const HitContext& hit){
    const auto frame=hit.playerFrame;
    if(hit.playerAction==632)return frame>=14&&frame<18;
    if(hit.playerAction==636)return (frame>=6&&frame<13)||(frame>=14&&frame<17);
    if(hit.playerAction==1872)return frame>=29&&frame<32;
    if(hit.playerAction==1917)return frame>=21&&frame<24;
    return true;
}
struct FatalWeaponRule {
    uint16_t action,motion,input,reaction,offset;
    uint8_t side;
    FatalWeaponGear gear;
    uint16_t receiver=14;
    uint8_t existingWound=0;
    PartSelection cut{};
    bool kitetsu=false;
};
inline constexpr FatalWeaponRule fatalWeaponRules[]{
    // Original Genin 1819/6406 context-2 receiver stream at 0x6000.
    // Original World take c425b19e60fc. The already right-wounded
    // Genin lost the left arm on the same lethal neutral-first hit.
    {1705,2100,84,125,0x60b0,4,FatalWeaponGear::LunarStandard,14,2,{LeftArm,0,2036,410}},
    {1706,2101,84,125,0x60b0,4,FatalWeaponGear::Lunar},
    {1706,2101,82,124,0x6090,0,FatalWeaponGear::LunarMax},
    {1707,2102,5,124,0x6040,3,FatalWeaponGear::Lunar},
    {1707,2102,63,127,0x62b0,3,FatalWeaponGear::LunarMax},
    {1708,2103,132,179,0x6990,3,FatalWeaponGear::LunarUpgraded},
    {628,1700,68,124,0x6000,0,FatalWeaponGear::Flail},
    {631,1702,8,125,0x6070,0,FatalWeaponGear::Flail},
    {631,1702,84,125,0x60b0,0,FatalWeaponGear::Flail},
    {633,1703,8,125,0x6070,0,FatalWeaponGear::Flail},
    {638,1704,69,124,0x6010,0,FatalWeaponGear::Flail},
    {642,1706,68,124,0x6000,0,FatalWeaponGear::Flail},
    {655,1742,8,125,0x6070,4,FatalWeaponGear::Flail},
    {656,1738,68,124,0x6000,0,FatalWeaponGear::Flail},
    {632,1710,125,190,0x6850,0,FatalWeaponGear::FlailHead},
    {636,1717,69,124,0x6010,0,FatalWeaponGear::FlailHead},
    {660,1745,125,190,0x6850,0,FatalWeaponGear::FlailHead},
    {640,1705,124,184,0x6830,0,FatalWeaponGear::FlailHead},
    {541,536,52,126,0x6200,0,FatalWeaponGear::SwordHead},
    {1872,2800,131,181,0x6960,0,FatalWeaponGear::DualHead},
    {1890,2767,61,262,0x6290,0,FatalWeaponGear::DualHead},
    {1898,2771,46,238,0x61d0,0,FatalWeaponGear::DualHead},
    {1900,2777,124,184,0x6830,0,FatalWeaponGear::DualHead},
    {1908,2835,56,254,0x6230,0,FatalWeaponGear::DualHead},
    {1917,2772,180,133,0x64f0,0,FatalWeaponGear::DualHead},
    {1866,2700,68,124,0x6000,0,FatalWeaponGear::Dual},
    {1867,2701,52,126,0x6200,4,FatalWeaponGear::Dual},
    // World 1740 input234 on a left-arm-wounded Claw, source take 7b8c0bbf293b.
    {1867,2701,52,94,0x4ff4,3,FatalWeaponGear::DualClawDeath,17,4},
    {1868,2702,93,124,0x6310,0,FatalWeaponGear::Dual},
    {1869,2703,63,127,0x62b0,0,FatalWeaponGear::Dual},
    {667,1900,46,238,0x61d0,0,FatalWeaponGear::HeavyBlade},
    {668,1901,185,186,0x6920,0,FatalWeaponGear::HeavyBlade},
    {669,1902,124,184,0x6830,0,FatalWeaponGear::HeavyBlade},
    {676,1903,185,186,0x6920,3,FatalWeaponGear::Dabilahro},
    {539,488,63,127,0x62b0,0,FatalWeaponGear::SwordContinuation,14,0,{LeftLeg,0,957,417},true},
    {557,420,58,238,0x6260,0,FatalWeaponGear::SwordContinuation,14,0,{LeftArm,0,975,415},false},
    {558,422,58,238,0x6260,0,FatalWeaponGear::SwordContinuation,14,0,{LeftArm,0,976,415},false},
    {570,432,117,127,0x63a0,0,FatalWeaponGear::SwordContinuation,14,0,{LeftLeg,0,989,417},false},
    {571,433,114,126,0x6380,0,FatalWeaponGear::SwordContinuation,14,0,{LeftLeg,0,990,417},false},
    {574,438,114,126,0x6380,0,FatalWeaponGear::SwordContinuation,14,0,{LeftLeg,0,993,417},true},
    {575,439,117,127,0x63a0,0,FatalWeaponGear::SwordContinuation,14,0,{LeftLeg,0,994,417},true},
    {576,442,117,127,0x63a0,0,FatalWeaponGear::SwordContinuation,14,0,{LeftLeg,0,995,417},true},
    {577,443,114,126,0x6380,0,FatalWeaponGear::SwordContinuation,14,0,{LeftLeg,0,996,417},true},
    {1873,2729,103,178,0x6980,0,FatalWeaponGear::DualContinuation,14,0,{LeftArm,0,1749,415},false},
    {1906,2816,120,141,0x64e0,0,FatalWeaponGear::DualContinuation,14,0,{LeftLeg,0,1797,417},false},
    {1911,2837,134,190,0x69b0,0,FatalWeaponGear::DualContinuation,14,0,{LeftLeg,0,1801,417},false},
    {1914,2839,134,190,0x69b0,0,FatalWeaponGear::DualContinuation,14,0,{LeftLeg,0,1804,417},false},
    {1915,2840,135,190,0x69d0,0,FatalWeaponGear::DualContinuation,14,0,{LeftLeg,0,1805,417},false}
};
inline const FatalWeaponRule* extraDeathRule(const HitContext& hit){
    if(hit.category||hit.direction!=1||hit.motionClass!=2||(hit.context!=1&&hit.context!=2))return nullptr;
    for(const auto& row:fatalWeaponRules)
        if(hit.playerAction==row.action&&hit.motion==row.motion&&hit.hitInput==row.input&&
           (row.side?hit.side==row.side:hit.side==3||hit.side==4)&&
           (!fatalHeadGear(row.gear)||fatalHeadWindow(hit))&&
           (row.cut.sourceAttack!=1805||(hit.playerFrame>=30&&hit.playerFrame<36)))
            return &row;
    return nullptr;
}
inline bool fatalWeaponGearFits(FatalWeaponGear gear,uint16_t equipped){
    switch(gear){
    case FatalWeaponGear::Lunar: return lunarStaffKind(equipped);
    case FatalWeaponGear::LunarStandard: return equipped==LunarStaffLevel1||equipped==LunarStaff;
    case FatalWeaponGear::LunarUpgraded: return equipped==LunarStaff||equipped==LunarStaffLevel3;
    case FatalWeaponGear::LunarMax: return equipped==LunarStaffLevel3;
    case FatalWeaponGear::Flail: return flailWeaponKind(equipped);
    case FatalWeaponGear::FlailHead: return equipped==VigoorianFlail;
    case FatalWeaponGear::Dual: case FatalWeaponGear::DualHead:
    case FatalWeaponGear::DualClawDeath: return equipped==DualSwords;
    case FatalWeaponGear::SwordHead: return dragonSwordKind(equipped)||equipped==PlasmaSaberMk2;
    case FatalWeaponGear::SwordContinuation: return dragonSwordKind(equipped)||alternateSwordKind(equipped);
    case FatalWeaponGear::DualContinuation: return equipped==DualSwords;
    case FatalWeaponGear::HeavyBlade: return heavyBladeKind(equipped);
    case FatalWeaponGear::Dabilahro: return equipped==Dabilahro;
    }
    return false;
}
inline bool fatalLunarGear(FatalWeaponGear gear){
    return gear==FatalWeaponGear::Lunar||gear==FatalWeaponGear::LunarStandard||
        gear==FatalWeaponGear::LunarUpgraded||gear==FatalWeaponGear::LunarMax;
}
inline bool fatalHeavyBladeGear(FatalWeaponGear gear){
    return gear==FatalWeaponGear::HeavyBlade||gear==FatalWeaponGear::Dabilahro;
}
inline bool fatalWeaponRuleFits(const FatalWeaponRule& rule,uint16_t equipped){
    if(!fatalWeaponGearFits(rule.gear,equipped))return false;
    if(rule.gear!=FatalWeaponGear::SwordContinuation||dragonSwordKind(equipped)||equipped==PlasmaSaberMk2)
        return true;
    return rule.kitetsu;
}
inline bool fatalDualGear(FatalWeaponGear gear){
    return gear==FatalWeaponGear::Dual||gear==FatalWeaponGear::DualHead||
        gear==FatalWeaponGear::DualClawDeath||gear==FatalWeaponGear::DualContinuation;
}
inline bool stockFatalSwordKind(unsigned kind){
    return kind==68||kind==83||kind==107||kind==128;
}
inline bool sharedStockFatalRule(const FatalWeaponRule& rule){
    // The separate Sigma 2 heavy-blade donor has receiver-variant odds.
    return rule.receiver==14&&!rule.existingWound&&!fatalHeadGear(rule.gear)&&
        rule.gear!=FatalWeaponGear::HeavyBlade&&rule.gear!=FatalWeaponGear::Dabilahro;
}
inline bool fatalReceiverKind(const FatalWeaponRule& rule,unsigned kind,bool matchingStockSword){
    return kind==rule.receiver||
        (matchingStockSword&&stockFatalSwordKind(kind)&&sharedStockFatalRule(rule));
}
inline bool fatalReceiverEligible(const HitContext& hit,unsigned kind,unsigned mask,bool matchingStockSword=false){
    const auto rule=extraDeathRule(hit);
    return rule?fatalReceiverKind(*rule,kind,matchingStockSword)&&mask==rule->existingWound:kind==14;
}
inline bool fatalWeaponOpening(const HitContext& hit){
    return dragonSwordOpening(hit)||extraDeathRule(hit);
}
inline uint16_t hostFatalOpeningReaction(const HitContext& hit){
    if(const auto row=extraDeathRule(hit))return row->reaction;
    // The recurring class-3 death row is 386 for every direction. Other
    // selector outcomes, including conditional 387, keep their host behavior.
    if(hit.motionClass==3)return 386;
    return hit.direction==2?128:hit.motion==400?125:hit.motion==401?124:238;
}
inline bool matchesFatalOpening(const HitContext& contact,const HitContext& reaction){
    const auto exact=extraDeathRule(contact);
    if(!fatalWeaponOpening(contact)||!contact.beforeHp||reaction.beforeHp||
       (exact&&(contact.context!=1||reaction.side!=contact.side||extraDeathRule(reaction)!=exact))||
       (contact.context!=1&&contact.context!=6)||reaction.context!=2||
       contact.category||reaction.category||(contact.motionClass!=2&&contact.motionClass!=3)||
       reaction.motionClass!=contact.motionClass||
       contact.direction<1||contact.direction>4||reaction.direction!=contact.direction||
       reaction.playerAction!=contact.playerAction||reaction.motion!=contact.motion||
       reaction.hitInput!=contact.hitInput||reaction.index!=contact.index||
       reaction.generation!=contact.generation||reaction.resource!=contact.resource||
       reaction.model!=contact.model||reaction.tick<contact.tick||reaction.tick-contact.tick>250)
        return false;
    return reaction.nativeReaction==hostFatalOpeningReaction(reaction);
}
// World 0x823B32BC admits condition 0x1a immediately for a context-2 hit.
// The caller has already verified the exact native death receipt.
inline unsigned worldFatalCutChance(int overridePercent){
    return naturalCutChance(100u,overridePercent);
}
template<class Roll> PartSelection selectFatalSwordPart(const HitContext& hit,int chanceOverride,Roll&& roll){
    if(!dragonSwordOpening(hit)||hit.category||hit.context!=2||(hit.motionClass!=2&&hit.motionClass!=3)||
       hit.direction<1||hit.direction>4||hit.nativeReaction!=hostFatalOpeningReaction(hit))return {};
    const unsigned chance=worldFatalCutChance(chanceOverride);
    if(!chance||chance>100)return {};
    const auto admitted=[&](){
        return chance==100||static_cast<unsigned>(std::clamp(roll(),0.0f,0.99999f)*100)<chance;
    };
    const bool secondDirection=hit.direction==2;
    if(hit.motionClass==3){
        // Grounded fatal contacts use the same knee for each of the ordered
        // donor rows. The third light has two additional chances.
        const unsigned attempts=hit.motion==402?4:2;
        for(unsigned attempt=0;attempt<attempts;++attempt)
            if(admitted())return {LeftLeg,chance,1009u+(hit.motion-400u),secondDirection?1072u:1071u};
        return {};
    }
    // The direct context-2 cuts precede the donor's action-counter-dependent
    // alternatives. A miss leaves the native host death in control.
    if(hit.motion==400&&admitted())return {RightArm,chance,1009,secondDirection?417u:408u};
    if(hit.motion==401&&admitted())return {LeftLeg,chance,1010,secondDirection?418u:409u};
    if(hit.motion==402){
        if(admitted())return {LeftArm,chance,1011,secondDirection?416u:407u};
        if(admitted())return {RightArm,chance,1011,secondDirection?417u:408u};
    }
    return {};
}
template<class Roll> PartSelection selectFatalLunarPart(const HitContext& hit,int chanceOverride,Roll&& roll,
                                                       uint16_t equipped){
    const auto row=extraDeathRule(hit);
    if(!row||!fatalLunarGear(row->gear)||!fatalWeaponGearFits(row->gear,equipped)||
       hit.context!=2||hit.nativeReaction!=row->reaction)return {};
    const auto source=hit.playerAction==1708?lunarSourceFourth(equipped):lunarSourceLight(hit,equipped);
    const unsigned chance=worldFatalCutChance(chanceOverride);
    if(!chance||chance>100)return {};
    const auto admitted=[&](){
        return chance==100||std::clamp(roll(),0.0f,0.99999f)<static_cast<float>(chance)/100.0f;
    };
    // The original 267 is the blunt knee script. 265/266 handle the arms.
    if(hit.playerAction!=1706)return admitted()?PartSelection{LeftLeg,chance,source.worldAction,421}:PartSelection{};
    if(admitted())return {LeftArm,chance,source.worldAction,419};
    if(admitted())return {RightArm,chance,source.worldAction,420};
    return {};
}
template<class Roll> PartSelection selectFatalFlailPart(const HitContext& hit,int chanceOverride,Roll&& roll){
    const auto row=extraDeathRule(hit);
    if(!row||row->gear!=FatalWeaponGear::Flail||
       hit.context!=2||hit.nativeReaction!=row->reaction)return {};
    PartSelection cut;
    bool alternateArm=false;
    switch(hit.playerAction){
    case 628: cut={LeftArm,0,1393,415}; alternateArm=true; break;
    case 631: cut=hit.hitInput==8?PartSelection{LeftArm,0,1398,415}:PartSelection{RightArm,0,1398,416}; break;
    case 633: cut={LeftLeg,0,1400,417}; break;
    case 638: cut={LeftArm,0,1405,415}; alternateArm=true; break;
    case 642: cut={LeftArm,0,1409,415}; alternateArm=true; break;
    case 655: cut={LeftLeg,0,1424,417}; break;
    case 656: cut={LeftLeg,0,1425,417}; break;
    default: return {};
    }
    cut.chance=worldFatalCutChance(chanceOverride);
    const auto admitted=[&](){return cut.chance==100||(cut.chance&&cut.chance<100&&
        std::clamp(roll(),0.f,.99999f)<static_cast<float>(cut.chance)/100.f);};
    if(admitted())return cut;
    if(alternateArm&&admitted())return {RightArm,cut.chance,cut.sourceAttack,416};
    return {};
}
template<class Roll> PartSelection selectFatalHeadPart(const HitContext& hit,int chanceOverride,Roll&& roll){
    const auto row=extraDeathRule(hit);
    if(!row||!fatalHeadGear(row->gear)||hit.context!=2||hit.nativeReaction!=row->reaction)return {};
    PartSelection cut;
    switch(hit.playerAction){
    case 632: cut={Head,0,1399,418}; break;
    case 636: cut={Head,0,1403,418}; break;
    case 640: cut={Head,0,1407,418}; break;
    case 660: cut={Head,0,1430,418}; break;
    case 541: cut={Head,0,959,418}; break;
    case 1872: cut={Head,0,1748,418}; break;
    case 1890: cut={Head,0,1774,418}; break;
    case 1898: cut={Head,0,1787,418}; break;
    case 1900: cut={Head,0,1791,418}; break;
    case 1908: cut={Head,0,1798,418}; break;
    case 1917: cut={Head,0,1775,418}; break;
    default: return {};
    }
    cut.chance=worldFatalCutChance(chanceOverride);
    if(cut.chance==100||(cut.chance&&cut.chance<100&&
       std::clamp(roll(),0.f,.99999f)<static_cast<float>(cut.chance)/100.f))return cut;
    return {};
}
template<class Roll> PartSelection selectFatalDualPart(const HitContext& hit,int chanceOverride,Roll&& roll){
    const auto row=extraDeathRule(hit);
    if(!row||(row->gear!=FatalWeaponGear::Dual&&row->gear!=FatalWeaponGear::DualClawDeath)||
       hit.context!=2||hit.nativeReaction!=row->reaction)return {};
    const unsigned step=hit.playerAction-1866;
    const unsigned chance=worldFatalCutChance(chanceOverride);
    const auto admitted=[&](){return chance==100||(chance&&chance<100&&
        std::clamp(roll(),0.0f,0.99999f)<static_cast<float>(chance)/100.0f);};
    if(row->gear==FatalWeaponGear::DualClawDeath)
        return admitted()?PartSelection{RightArm,chance,1740,196}:PartSelection{};
    if(step!=1&&admitted())return {LeftArm,chance,1739+step,415};
    if(step!=3&&admitted())return {RightArm,chance,1739+step,416};
    return {};
}
template<class Roll> PartSelection selectFatalContinuationPart(const HitContext& hit,const FatalWeaponRule& row,
                                                                    int chanceOverride,Roll&& roll){
    if(hit.context!=2||hit.nativeReaction!=row.reaction)return {};
    auto cut=row.cut;
    cut.chance=worldFatalCutChance(chanceOverride);
    const auto admitted=[&](){return cut.chance==100||(cut.chance&&cut.chance<100&&
        std::clamp(roll(),0.f,.99999f)<static_cast<float>(cut.chance)/100.f);};
    if(admitted())return cut;
    if(cut.part==LeftArm&&!row.existingWound&&admitted())return {RightArm,cut.chance,cut.sourceAttack,416};
    return {};
}
template<class Roll> PartSelection selectFatalHeavyPart(const HitContext& hit,int chanceOverride,Roll&& roll){
    const auto row=extraDeathRule(hit);
    if(!row||!fatalHeavyBladeGear(row->gear)||hit.context!=2||hit.nativeReaction!=row->reaction)return {};
    const bool knee=row->gear==FatalWeaponGear::Dabilahro;
    constexpr unsigned sourceAction[]{1706,1708,1709};
    const unsigned original=knee?1711:sourceAction[hit.playerAction-667];
    const unsigned chance=naturalCutChance(knee?25:hit.playerAction==667?15:20,chanceOverride);
    const auto admitted=[&](){return chance==100||(chance&&chance<100&&
        std::clamp(roll(),0.0f,0.99999f)<static_cast<float>(chance)/100.0f);};
    if(admitted())return {knee?LeftLeg:LeftArm,chance,original,knee?418u:416u};
    if(hit.playerAction==669&&admitted())return {RightArm,chance,original,417};
    return {};
}
template<unsigned Reaction,class Roll> PartSelection selectAerialHead(const HitContext& h,int chanceOverride,Roll&& roll){
    // Original 3196/494 input 170. The host 1162/494 input 121 identifies
    // the separately mapped frontal contact in the living context.
    static_assert(Reaction==85||Reaction==79||Reaction==698);
    if(!dragonSwordFlyingSwallow(h)||h.category||
       h.direction!=1||h.context!=1||h.motionClass!=2)return {};
    const unsigned chance=naturalCutChance(30,chanceOverride);
    if(!chance||chance>100)return {};
    if(chance==100||std::clamp(roll(),0.0f,0.99999f)<static_cast<float>(chance)/100.0f)
        return {Head,chance,3196,Reaction};
    return {};
}
template<class Roll> PartSelection selectGallaArm(const HitContext& h,int chanceOverride,Roll&& roll,
                                                 unsigned damage=0) {
    if(h.category||h.direction!=1||h.motionClass!=2)return {};
    const bool firstLight=h.playerAction==525&&h.motion==400&&h.hitInput==84;
    // Sigma 1 Gahrula can take this direct hit on its native no-stagger
    // response. Only the verified same-hit reaction row admits that case.
    if(h.context!=1&&!(h.context==5&&firstLight&&h.unreactiveGallaOpening&&damage))return {};
    PartSelection first;
    unsigned alternate=0;
    const bool side=h.side==3||h.side==4;
    if(firstLight)first={RightArm,10,1009,135};
    else if(h.playerAction==526&&h.motion==401&&h.hitInput==44){
        first={RightArm,15,1010,135};
        if(side)alternate=136;
    }else if(h.playerAction==527&&h.motion==402&&h.hitInput==64){
        first={LeftArm,20,1011,136};
        if(side)alternate=135;
    }else if(dragonSwordComboEnd(h)&&damage&&side){
        // Source World action 949 uses independent left and right outcomes.
        // Keep the original Sigma 1 hit damage for every matching child.
        first={LeftArm,60,949,136};
        alternate=135;
    }
    if(first.part==PartCount)return {};
    first.chance=naturalCutChance(first.chance,chanceOverride);
    const auto admitted=[&](){return first.chance==100||(first.chance&&first.chance<100&&
        std::clamp(roll(),0.0f,0.99999f)<static_cast<float>(first.chance)/100.0f);};
    if(admitted())return first;
    if(alternate&&admitted())return {alternate==135?RightArm:LeftArm,first.chance,first.sourceAttack,alternate};
    return {};
}
template<class Roll> PartSelection selectBladeFiendPart(const HitContext& h,int chanceOverride,Roll&& roll,
                                                       unsigned damage=0,bool alternateSword=false) {
    if(h.category||h.direction!=1||h.context!=1||h.motionClass!=2)return {};
    PartSelection first;
    // These are the first authored rows for original logical type 12.
    if(h.playerAction==525&&h.motion==400&&h.hitInput==84)first={RightArm,10,1009,77};
    else if(h.playerAction==526&&h.motion==401&&h.hitInput==44)first={LeftLeg,15,1010,150};
    else if(h.playerAction==527&&h.motion==402&&h.hitInput==64)first={LeftArm,20,1011,78};
    else if(dragonSwordComboEnd(h)&&(h.side==3||h.side==4)&&(alternateSword?damage!=0:damage==150))
        // World 949/535 on Arioch uses the ordered 301 and 300 markers.
        first={LeftArm,60,949,72};
    if(first.part==PartCount)return {};
    first.chance=naturalCutChance(first.chance,chanceOverride);
    const auto admitted=[&](){return first.chance==100||(first.chance&&first.chance<100&&
        std::clamp(roll(),0.0f,0.99999f)<static_cast<float>(first.chance)/100.0f);};
    if(admitted())return first;
    if(first.sourceAttack==949&&admitted())return {RightArm,first.chance,949,71};
    return {};
}
// Art/ownership diagnostics only. A selected exact motion also requires an
// explicit chance; the normal contact adapter never consumes this override.
// This selects from real post-damage sword contacts, not synthetic hits.
inline unsigned selectedDiagnosticChance(unsigned motion,int part,int exactMotion,int chanceOverride){
    if(chanceOverride==DoubleNaturalCutOdds)chanceOverride=-1;
    if(part<0||part>static_cast<int>(PartCount)||chanceOverride< -1||chanceOverride>100)return 0;
    if(exactMotion>=0){
        if(exactMotion>65534||chanceOverride<0||motion!=static_cast<unsigned>(exactMotion))return 0;
        return static_cast<unsigned>(chanceOverride);
    }
    if(exactMotion!= -1)return 0;
    const unsigned chance=motion==400?10:motion==401?15:0;
    return chance&&chanceOverride>=0?static_cast<unsigned>(chanceOverride):chance;
}
// Original parameter-local outputs for the same six authored shared sever
// phases. Whole native selectors and conditional rows were compared using
// captured source contacts; these numbers never name host actions.
inline constexpr unsigned familySeverReaction(unsigned reaction,unsigned parameters){
    unsigned phase=6;
    switch(reaction){case 697:phase=0;break;case 695:phase=1;break;
        case 696:phase=2;break;case 694:phase=3;break;
        case 1089:phase=4;break;case 1088:phase=5;break;}
    if(phase==6)return reaction;
    constexpr unsigned claw[]={484,482,483,481,836,835};
    constexpr unsigned enhanced[]={492,490,491,489,846,845};
    constexpr unsigned sai[]={496,494,495,493,859,858};
    constexpr unsigned samuraiArms[]={403,401,402,400};
    constexpr unsigned werewolfArms[]={77,77,78,78};
    constexpr unsigned mechArms[]={83,83,84,84};
    if(parameters==1181&&phase<4)return mechArms[phase];
    if(parameters==1238&&phase<4)return samuraiArms[phase];
    if(parameters==1115&&phase<4)return werewolfArms[phase];
    return parameters==1089?claw[phase]:parameters==1336?enhanced[phase]:
           parameters==1265?sai[phase]:reaction;
}
inline constexpr unsigned severParameters(const WoundProfile& rig){
    if(samuraiKind(rig.kind))return 1238;
    if((rig.kind==85&&rig.name=="cat")||(rig.kind==109&&rig.name=="g_cat"))return 1115;
    return (rig.kind==17&&rig.name=="kage")||(rig.kind==22&&rig.name=="kagex")?1089:
        rig.kind==95&&rig.name=="s_kag"?1336:rig.kind==23&&rig.name=="yonin"?1265:1093;
}
inline constexpr unsigned weaponSeverParameters(const WoundProfile& rig){
    switch(rig.kind){
    case 33:return 1110;
    case 77:return 776;
    case 92:return 1181;
    default:return severParameters(rig);
    }
}
template<class Roll> PartSelection selectContactPart(const HitContext& h,int chanceOverride,Roll&& roll,
    unsigned currentWounds=0,unsigned actualDamage=0,unsigned parameters=1093,bool alternateSword=false){
    if(h.category||h.direction<1||h.direction>4||(h.context!=1&&h.context!=6)||h.motionClass!=2)
        return {};
    // With its original supported knee posture, each of these living
    // source contacts selects a grounded reaction without a new cut.
    if(h.groundedBrownKnee&&(currentWounds&16))return {};
    const bool mech=parameters==1181;
    if(mech&&!mechSwordContact(h))return {};
    unsigned chance=0,attack=0,count=0;
    struct Entry {unsigned part,reaction;};Entry entries[4]{};
    // Owned source1093 ordered direct class0/action rows, verified through the
    // native selector with826 and logical1/3135. A failed roll advances to the
    // next authored row. Selecting an already-lost category is suppressed by
    // the caller, rather than rerolling until a new part is obtained.
    if(h.playerAction==525&&h.motion==400&&h.hitInput==84){
        attack=1009;chance=10;count=2;entries[0]={RightArm,697};entries[1]={RightArm,695};
    }else if(h.playerAction==526&&h.motion==401&&h.hitInput==44){
        // Grounded Samurai has no fitted knee response on this hit.
        if(parameters==1238)return {};
        chance=15;count=2;
        if(parameters==1115){
            if(currentWounds||!actualDamage||h.direction!=1||h.side!=3||h.context!=1)return {};
            // World action 938 uses ordinary arm markers on the healthy
            // Werewolf bank. Match its direct input without borrowing a knee.
            attack=938;entries[0]={RightArm,697};entries[1]={LeftArm,696};
        }else{
            attack=1010;
            if(mech){entries[0]={RightArm,697};entries[1]={LeftArm,696};}
            else{entries[0]={LeftLeg,1089};entries[1]={LeftLeg,1088};}
        }
    }else if(h.playerAction==527&&h.motion==402&&h.hitInput==64){
        attack=1011;chance=20;count=4;
        entries[0]={LeftArm,696};entries[1]={LeftArm,694};entries[2]={RightArm,697};entries[3]={RightArm,695};
    }else if(dragonSwordComboEnd(h)){
        // Source XXY1021/script535/input259: four original1093 arm rows,
        // each at 60%, on a healthy receiver. Sigma's corresponding
        // action/motion/input distinguishes this strike from heavy charge.
        // Matching alternate swords use the same grounded contact with
        // their own native damage. The caller verifies ownership and HP loss.
        if(currentWounds||h.context!=1||(alternateSword?!actualDamage:actualDamage!=150))return {};
        attack=1021;chance=60;count=4;
        entries[0]={LeftArm,696};entries[1]={LeftArm,694};entries[2]={RightArm,697};entries[3]={RightArm,695};
    }else if(dragonSwordUnchargedRelease(h)){
        // Real idle-Y source1099/460 ->2369/9308, hit241, exact694 row30%.
        // Host uncharged release612/462 publishes120. These are explicit
        // cross-game action/input adapters, not identical clip/raw IDs.
        // Only the healthy/context1 source path has been qualified.
        // Scope the stock Dragon Sword to the observed 120/188 damage.
        // The exact same release with an owned alternate blade uses its
        // native power and scaling. Other charge actions stay separate.
        const bool releaseDamage=alternateSword?actualDamage!=0:actualDamage==120||actualDamage==188;
        // The original Werewolf receiver returns an ordinary hit here.
        if(parameters==1115||currentWounds||h.context!=1||!releaseDamage)return {};
        attack=2369;chance=30;count=1;entries[0]={LeftArm,694};
    }else return {};
    chance=weaponCutChance(WeaponOpening::None,parameters,chance,chanceOverride);
    if(!chance||chance>100)return {};
    unsigned previousReaction=0;
    for(unsigned i=0;i<count;++i){
        // The Cat and Mechanized banks have one marker per arm. Other
        // original receivers can try two distinct rows for the same limb.
        const auto reaction=familySeverReaction(entries[i].reaction,parameters);
        if(reaction==previousReaction)continue;
        previousReaction=reaction;
        if(chance==100||static_cast<unsigned>(std::clamp(roll(),0.0f,0.99999f)*100)<chance)
            return {entries[i].part,chance,attack,reaction};
    }
    return {};
}
}
