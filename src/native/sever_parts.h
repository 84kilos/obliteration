#pragma once
#include <array>
#include <cstdint>
#include <string_view>

// Exact supported genin136 logical hierarchy. These are host adapter records,
// not a claim that another humanoid family shares the same render nodes.
namespace Wounds {
enum Part : unsigned {RightArm,LeftArm,LeftLeg,RightLeg,RightThigh,LeftForearm,Torso,Head,PartCount};
static constexpr unsigned CapPartCount=PartCount,CapCount=CapPartCount*2;
static constexpr unsigned MaxRenderNodes=46,MaxRigBones=22,GeninRenderNodes=31;
struct PartProfile {const char* name;const wchar_t* file;uint8_t root,bodyAnchor,category;bool fatal;};
inline constexpr std::array<PartProfile,PartCount> partProfiles{{
    {"right-arm",L"right-arm",14,0,1,false},
    {"left-arm",L"left-arm",8,0,2,false},
    {"left-leg",L"left-leg",7,6,4,false},
    {"right-leg",L"right-leg",13,12,3,false},
    {"right-thigh",L"right-thigh",12,2,3,false},
    {"left-forearm",L"left-forearm",4,8,2,false},
    {"torso",L"torso",0,2,5,true},
    {"head",L"head",1,0,0,true}
}};
inline constexpr std::array<int,MaxRenderNodes> geninParents{{
    2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,8,4,3,5,7,6,1,14,10,9,11,13,12,0
}};
// The original Sigma 1 TMCs supply each full connector tree and cap layout.
// Death actions come from the parameter bank bound to each host kind.
struct WoundProfile {
    std::string_view name;
    uint16_t kind;
    uint32_t modelSize;
    unsigned count;
    std::array<int,MaxRenderNodes> parents;
    uint16_t deathAction=45;
    uint16_t capStride=52;
    uint8_t capTemplateNode=15;
    uint8_t capParts=(1u<<RightArm)|(1u<<LeftArm)|(1u<<LeftLeg);
    uint8_t bones=15;
    uint8_t weaponNode=14;
    uint8_t capMaterial=0;
};
// Standard Shadow right knees are fitted for paired cuts. Ordinary hits
// still use the existing receiver policies.
inline constexpr uint8_t ShadowCapParts=(1u<<RightArm)|(1u<<LeftArm)|(1u<<LeftLeg)|(1u<<RightLeg);
inline constexpr std::array<WoundProfile,19> woundProfiles{{
    {"genin",14,1489352,31,geninParents},
    {"kage",17,836232,30,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,8,4,6,7,5,1,14,10,12,13,11,0,-1},39,52,15,ShadowCapParts},
    {"kagex",22,707160,23,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,4,7,8,10,13,14},39,52,15,ShadowCapParts},
    {"yonin",23,993120,22,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,1,0,0,6,8,12,14},40},
    {"jonin",68,174984,31,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,8,4,3,7,6,5,1,14,10,9,13,12,11,0}},
    {"army",13,1460568,27,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,8,4,7,6,1,14,10,13,12,0},74,48},
    {"swat",19,666320,31,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,1,8,4,3,5,7,6,14,10,9,11,13,12,0},73,48},
    {"m_swa",92,572320,19,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,8,14},73,52,0},
    {"s_swa",46,2590336,21,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,7,6,13,12},35,48,15,1u<<LeftLeg},
    {"s_kag",95,591464,24,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,8,4,1,14,10,0,-1},39,48,15},
    {"r_nin",107,154744,27,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,0,1,4,6,7,8,10,12,13,14},45,32},
    {"blnin",128,326184,29,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,1,1,0,1,4,6,7,8,10,12,13,14}},
    {"cat",85,1169008,31,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,3,8,4,7,6,5,9,14,10,13,12,11,0,-1},3,32},
    {"g_cat",109,1271248,31,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,3,8,4,7,6,5,9,14,10,13,12,11,0,-1},3,32},
    {"ario",77,527152,26,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,1,5,6,7,8,11,12,13,14},30},
    {"m_arm",94,630104,21,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,7,6,13,12},74,52,4,1u<<LeftLeg},
    {"garra",33,1266896,46,{-1,0,1,2,1,4,5,1,7,8,0,10,11,12,0,14,15,16,0,18,19,20,
        2,18,19,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21},
     367,52,22,(1u<<RightArm)|(1u<<LeftArm)|(1u<<LeftLeg)|(1u<<Head),22,255},
    {"rider",40,656552,31,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,0,1,3,4,5,6,7,8,9,10,11,12,13,14},
     49,28,15,(1u<<RightArm)|(1u<<LeftArm),15,14,1},
    {"g_rid",108,848632,31,{2,0,-1,7,8,4,2,6,0,13,14,10,2,12,0,0,1,0,1,3,4,5,6,7,8,9,10,11,12,13,14},
     49,28,15,(1u<<RightArm)|(1u<<LeftArm),15,14,1}
}};
inline constexpr unsigned WoundProfileCount=woundProfiles.size();
inline constexpr bool hasGreenBlood(uint16_t kind){return kind==17||kind==22||kind==77||kind==85||kind==95||kind==109;}
inline constexpr PartProfile partForRig(const WoundProfile& rig,unsigned part) {
    auto result=partProfiles[part];
    if(rig.kind==33){
        if(part==RightArm){result.root=4;result.bodyAnchor=1;}
        if(part==LeftArm){result.root=7;result.bodyAnchor=1;}
        if(part==LeftLeg){result.root=15;result.bodyAnchor=14;}
        if(part==RightLeg){result.root=11;result.bodyAnchor=10;}
        if(part==Torso){result.root=1;result.bodyAnchor=0;}
        if(part==Head){result.root=2;result.bodyAnchor=1;}
    }
    return result;
}
inline constexpr bool ninjaKind(uint16_t kind) {
    return kind==83||kind==14||kind==17||kind==22||kind==23||kind==68||
        kind==95||kind==107||kind==128;
}
inline constexpr uint16_t SamuraiMageKind=23;
inline constexpr uint8_t LeftKneeWound=1u<<partProfiles[LeftLeg].category;
inline constexpr uint8_t DisarmedKneeWound=LeftKneeWound|
    (1u<<partProfiles[RightArm].category)|(1u<<partProfiles[LeftArm].category);
inline constexpr bool samuraiKind(uint16_t kind){return kind==40||kind==108;}
inline constexpr bool swordNinjaRig(const WoundProfile& rig,uint16_t kind){
    return (rig.name=="genin"&&(kind==14||kind==68||kind==83))||
        (rig.name=="jonin"&&kind==68)||(rig.name=="r_nin"&&kind==107)||
        (rig.name=="blnin"&&kind==128);
}
inline constexpr bool matchingWoundKind(unsigned family,uint16_t kind) {
    return woundProfiles[family].kind==kind||(family==0&&(kind==68||kind==83))||
        (woundProfiles[family].kind==19&&kind>=123&&kind<=125)||
        (woundProfiles[family].kind==92&&kind>=129&&kind<=131);
}
inline constexpr uint16_t otDeathAction(uint16_t kind) {
    for(unsigned family=0;family<WoundProfileCount;++family)
        if(matchingWoundKind(family,kind))return woundProfiles[family].deathAction;
    return 0xffff;
}
inline constexpr bool woundKind(uint16_t kind){return otDeathAction(kind)!=0xffff;}
inline constexpr bool descendant(const WoundProfile& model,unsigned node,unsigned root){
    for(unsigned guard=0;guard<model.count;++guard){
        if(node==root)return true;
        if(node>=model.count||model.parents[node]<0)return false;
        node=static_cast<unsigned>(model.parents[node]);
    }
    return false;
}
inline constexpr bool descendant(unsigned node,unsigned root){
    for(unsigned guard=0;guard<GeninRenderNodes;++guard){
        if(node==root)return true;
        if(node>=GeninRenderNodes||geninParents[node]<0)return false;
        node=static_cast<unsigned>(geninParents[node]);
    }
    return false;
}
}
