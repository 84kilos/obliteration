#pragma once
#include <cstdint>
#include <cstring>
#include "sever_parts.h"

// Host actions are local to their original parameter bank. These contracts
// describe the inspected native carriers; qualification does not enable a
// source pose, attack, grapple, or missing sever part by itself.
namespace WoundedContract {
struct Actions {
    uint16_t bank,count,recovery,crawl,strike,strikeMotion,reaction,death;
    uint8_t recoveryCategory,crawlCategory;
    uint32_t hash;
};
inline constexpr Actions Sword{1819,402,2,3,52,400,106,45,2,9,0x12bb856f};
inline constexpr bool standardShadowKind(uint16_t kind) {
    return kind==17||kind==22;
}
// The standard trial Shadows use their own armed strike instead.
inline constexpr bool allowsClawExplosiveGrapple(uint16_t kind) {
    return kind==95;
}
inline constexpr Actions Claw{1828,374,1,4,41,400,74,39,2,9,0xbf378767};
inline constexpr Actions EnhancedClaw{3334,376,1,4,41,400,77,39,2,9,0xc0196643};
inline constexpr Actions Sai{1851,342,2,4,44,420,56,40,2,9,0xcb4ff80c};
inline constexpr Actions Soldier{1809,425,10,29,97,410,127,74,0,9,0x7014ddbc};
inline constexpr Actions Swat{1847,452,8,17,105,410,136,73,2,9,0xf9df26cb};
inline constexpr Actions EnhancedSwat{6109,456,8,17,105,410,136,73,2,9,0xc6d38537};
inline constexpr Actions Samurai{1837,401,2,11,54,400,94,49,2,255,0x94f22a7f};
// Cat's motion132 is a different locomotion carrier, not ninja motion6.
inline constexpr Actions Cat{3230,347,1,0xffff,42,400,55,3,2,255,0xb3b5b7cf};

inline const Actions* model(const Wounds::WoundProfile* p,uint16_t kind) {
    if(!p||p->bones!=15)return nullptr;
    const auto name=p->name;
    if((kind==14&&name=="genin")||((kind==68||kind==83)&&name=="genin")||
       (kind==68&&name=="jonin")||(kind==107&&name=="r_nin")||
       (kind==128&&name=="blnin"))return &Sword;
    if((kind==17&&name=="kage")||(kind==22&&name=="kagex"))return &Claw;
    if(kind==95&&name=="s_kag")return &EnhancedClaw;
    if(kind==23&&name=="yonin")return &Sai;
    if((kind==13&&name=="army")||(kind==94&&name=="m_arm"))return &Soldier;
    if((kind==19&&name=="swat")||(kind==92&&name=="m_swa"))return &Swat;
    if((kind>=123&&kind<=125&&name=="swat")||
       (kind>=129&&kind<=131&&name=="m_swa"))return &EnhancedSwat;
    if((kind==40&&name=="rider")||(kind==108&&name=="g_rid"))return &Samurai;
    if((kind==85&&name=="cat")||(kind==109&&name=="g_cat"))return &Cat;
    return nullptr;
}
inline uint16_t word(const unsigned char* p) {uint16_t n;std::memcpy(&n,p,2);return n;}
inline bool row(const unsigned char* rows,uint16_t action,uint16_t fallback,
                uint16_t motion,uint8_t category,uint8_t flags) {
    const auto r=rows+action*12;
    return word(r)==fallback&&word(r+2)==motion&&!word(r+4)&&r[6]==category&&r[7]==flags;
}
inline bool validate(const Actions& a,const unsigned char* rows,unsigned count) {
    if(!rows||count!=a.count)return false;
    uint32_t hash=2166136261u;
    for(unsigned i=0;i<count*12;++i)hash=(hash^rows[i])*16777619u;
    if(hash!=a.hash)return false;
    return row(rows,0,0,1,0,255)&&
        row(rows,a.recovery,0,799,a.recoveryCategory,2)&&
        (a.crawl==0xffff||row(rows,a.crawl,0,6,a.crawlCategory,2))&&
        row(rows,a.strike,0,a.strikeMotion,13,2)&&
        row(rows,a.reaction,a.recovery,209,103,2)&&rows[a.death*12+6]==110;
}
}
