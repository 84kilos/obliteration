#pragma once
#include <cstdint>
#include <cstddef>
#include <optional>
#include "wounded_contract.h"

// Ninja wound poses and resource-specific action choices. The engine continues
// to own hit reactions, grounded movement, death and action completion.
namespace WoundedBehavior {
using Byte=unsigned char;
struct Host {
    Byte* image;
    uint8_t (*woundMask)(unsigned);
    Byte* (*actionRecord)(Byte*,uint16_t);
    Byte* (*animation)(unsigned);
    void (*log)(const char*);
    bool (*groundedStep)(Byte*,float,float);
    float (*targetDirection)(Byte*,float& x,float& z);
    bool (*startStrike)(unsigned)=nullptr;
    bool kneeDecisionHook=true;
    unsigned (*ownedKatana)(unsigned)=nullptr;
    void (*stopKatana)(unsigned)=nullptr;
    bool kneeBlastAvailable=false;
    bool kneeShurikenAvailable=false;
    void (*stockKneeKatanaAudio)(unsigned,float,std::size_t&)=nullptr;
    void (*armedKatanaAudio)(unsigned,unsigned,float,std::size_t&)=nullptr;
    bool (*stockSwordNinja)(unsigned)=nullptr;
    // Qualified native carrier map, independent of the imported pose family.
    const WoundedContract::Actions* (*actions)(unsigned)=nullptr;
    bool clawContactReady=false;
    unsigned (*ownedSai)(unsigned)=nullptr;
    bool (*saiMode)(unsigned,unsigned,uint64_t,uint8_t)=nullptr;
    bool saiLowGrapples=false;
    bool clawLowBlast=false;
    bool (*ownsBodyStrike)(unsigned)=nullptr;
    bool clawLowHold=false;
    bool enhancedClawLow=false;
    unsigned (*ownedClaw)(unsigned)=nullptr;
    bool (*clawMode)(unsigned,unsigned,uint64_t,uint8_t)=nullptr;
    void (*clawAttackAudio)(unsigned,float,std::size_t&)=nullptr;
    bool (*clawThrowReady)(unsigned)=nullptr;
    void (*launchClawThrow)(unsigned)=nullptr;
    unsigned (*ownedLeftClaw)(unsigned)=nullptr;
    bool (*leftClawMode)(unsigned,unsigned,uint64_t,uint8_t)=nullptr;
};
enum class Strike { None, Hand, Lunge, Blast, Shuriken, Claw, Samurai, ClawLowBlast, ClawKick, ClawLowHold, AriochGrab, SamuraiClose, SaiLowLunge };
inline constexpr float StockKneeShurikenReach=30.0f;
bool initialize(const Host&,const wchar_t* directory);
bool enhancedClawKneeReady();
bool leftClawFollowReady(unsigned slot);
void notifyInjury(unsigned slot,uint16_t sourceReaction=0);
uint32_t groundedHitSequence(unsigned slot);
void notifyDamage(unsigned slot,std::optional<uint32_t> priorGroundedHit=std::nullopt);
void cancel(unsigned slot);
void beforeActorUpdate(unsigned slot);
void advanceAudio(unsigned slot);
void advanceBladeContact(unsigned slot);
void advanceClawThrow(unsigned slot);
std::optional<uint16_t> decideWoundedAction(unsigned slot);
bool hasStockKneeEscape(unsigned slot);
bool queueKneeEscapeLanding(unsigned slot);
std::optional<uint16_t> decideKneeEscapeRecovery(unsigned slot);
bool ownsKneeDecision(unsigned slot);
bool allowsNativeKneeSelection(unsigned slot);
void noteNativeKneeSelection(unsigned slot,uint16_t action);
bool hasLowKneePose(unsigned slot);
void beforeRootUpdate(Byte* actor);
// Publish the established navigation bearing after native carrier setup.
bool publishNavigationHeading(unsigned slot);
bool ownsMovementRoot(unsigned slot);
bool adaptKneeMovement(Byte* actor,Byte* movementBasis,float& side,float& forward);
std::optional<uint16_t> filterAction(Byte* actor,uint16_t requested);
bool takeCombinedCollapse(Byte* actor,uint16_t requested);
bool beforeSetAction(Byte* actor);
void initializeMotion(Byte* actor,Byte* animationState);
Strike activeStrike(unsigned slot);
unsigned clawKickStage(unsigned slot);
bool strikeInProgress(unsigned slot);
float stockKneeShurikenFrame(unsigned slot);
void* lookup(uint8_t slot,int16_t key);
}
