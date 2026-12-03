#pragma once
#include <array>
#include <cstdint>
#include "sever_parts.h"
#include "sever_policy.h"
#include "wound_surface.h"
struct ID3D11Device;
struct ID3D11Buffer;
namespace Wounds {
using Draw=void(*)(unsigned char*,unsigned char*);
using CutEffect=void(*)(unsigned,uint64_t,uintptr_t,unsigned,const float*,const float*,bool,const float*,bool,bool);
using CapSurface=void(*)(ID3D11Buffer*,ID3D11Buffer*,unsigned,WoundSurface::Palette);
using SamuraiCap=bool(*)(unsigned,bool,ID3D11Device*,ID3D11Buffer*,ID3D11Buffer*,unsigned,const float*,float);
inline thread_local unsigned severEffectDepth=0;
inline thread_local bool severEffectGreen=false;
class ScopedSeverEffect {
    const bool previousGreen;
public:
    explicit ScopedSeverEffect(bool green=false):previousGreen(severEffectGreen){
        severEffectGreen=green;
        ++severEffectDepth;
    }
    ~ScopedSeverEffect(){severEffectGreen=previousGreen;--severEffectDepth;}
    ScopedSeverEffect(const ScopedSeverEffect&)=delete;
    ScopedSeverEffect& operator=(const ScopedSeverEffect&)=delete;
};
const WoundProfile* profileForModel(unsigned char*,uint16_t);
void initialize(unsigned char*,const wchar_t*,void(*)(const char*),
                bool(*)(unsigned char*,unsigned)=nullptr,bool(*)(unsigned char*,unsigned)=nullptr,
                bool enableGallaArms=false,bool(*)(unsigned char*)=nullptr,CutEffect=nullptr,
                bool(*)(unsigned char*,unsigned)=nullptr,bool enableEnhancedClawKnee=false,CapSurface=nullptr,SamuraiCap=nullptr);
bool groundedSamurai(unsigned slot);
bool injured(unsigned slot);
uint8_t woundMask(unsigned slot);
bool readBleedSocket(unsigned slot,uint64_t generation,uintptr_t model,unsigned part,float* matrix);
bool supportsArmBehavior(unsigned slot);
bool otEligible(unsigned slot);
bool blocksWeapon(unsigned char* source);
unsigned ownedNinjaKatana(unsigned slot);
unsigned ownedRemainingSai(unsigned slot);
bool controlRemainingSai(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t mode);
unsigned ownedRightClaw(unsigned slot);
bool controlRightClaw(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t mode);
unsigned ownedLeftClaw(unsigned slot);
bool controlLeftClaw(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t active);
void configureLeftClawHandoff(bool (*ready)(unsigned));
bool ownsInfantryFirearm(unsigned slot,unsigned member);
unsigned ownedSamuraiSword(unsigned slot);
bool controlSamuraiSword(unsigned parent,unsigned child,uint64_t childGeneration,uint8_t mode);
void maintainEquipment(unsigned slot);
void prepareCommonCapBuffer(ID3D11Device* device);
bool playerDragonSwordSource(unsigned char* source);
bool playerFatalCutSource(unsigned char* source,const HitContext& hit);
bool onFatalWeaponHit(unsigned char* victim,const HitContext& hit,uint16_t equipped=0,bool matchingStockSword=false);
bool onSwordHit(unsigned char* victim,unsigned char* source,uint16_t before,uint16_t motion,
                const HitContext* hit=nullptr,uint16_t* sourceReaction=nullptr,
                bool(*stockSwordNinja)(unsigned)=nullptr);
enum class CutStyle { Standard, ArioWaist, ArioForearm, MechFoot, MechHand, MechBody, GallaWaist, CatForearm, MechForearm };
bool pairedCutReady(unsigned slot,Part part,CutStyle style=CutStyle::Standard);
bool applyPairedCut(unsigned slot,uint64_t generation,Part part,CutStyle style=CutStyle::Standard,bool crushed=false);
struct ImpactSocket {
    unsigned part=PartCount;
    std::array<float,16> basis{};
    std::array<float,3> position{},normal{};
};
bool readImpactSocket(unsigned slot,uint64_t generation,uintptr_t model,uint8_t entryMask,
                      ImpactSocket& socket);
bool nativeDetachedNode(unsigned char* node,unsigned char* effect,unsigned char* owner,unsigned char* geometry);
bool ariochTorsoReady(unsigned slot);
bool applyPairedAriochTorso(unsigned slot,uint64_t generation);
// Draw-only correction; never overwrite the native physics node's matrix.
// A null submission suppresses both the detached model and its extra draws.
unsigned char* prepareDraw(unsigned char* node,bool fragment=true);
void drawExtra(unsigned char* node,unsigned char* options,Draw original);
}
