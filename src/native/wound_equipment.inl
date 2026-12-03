// Included inside Wounds after the native ownership and wound helpers.
// Held inventory membership and attachment bones identify detached equipment.
struct DetachedItem {
    uint64_t parentGeneration=0,childGeneration=0;
    unsigned parent=64;Byte index=255,bone=255;uint16_t kind=65535;
    uintptr_t resource=0,model=0;
};
static std::array<DetachedItem,64> detachedItems{};
static bool detachedArmBone(const WoundProfile& rig,unsigned bone,uint8_t mask){
    if(bone>=rig.bones)return false;
    for(const auto part:{RightArm,LeftArm}){
        const auto cut=partForRig(rig,part);
        if((mask&(1u<<cut.category))&&descendant(rig,bone,cut.root))return true;
    }
    return false;
}
static bool detachedItemLease(Byte* child,unsigned parent,const WoundProfile& rig,uint8_t mask){
    const auto slot=ActorLifetime::slotOf(child);if(slot>=64)return false;
    const auto& lease=detachedItems[slot];const auto p=actor(parent);
    return lease.parent==parent&&lease.parentGeneration==ActorLifetime::generation(parent)&&
        lease.childGeneration==ActorLifetime::generation(slot)&&lease.index==p[0x288c]&&
        lease.resource==at<uintptr_t>(p,0x26d0)&&lease.model==at<uintptr_t>(p,0x26e8)&&
        lease.kind==at<uint16_t>(child,0x2810)&&child[0x282a]==2&&child[0x283c]==parent&&
        ownerOf(child[0x2832])==parent&&detachedArmBone(rig,lease.bone,mask);
}
static bool ownedDetachedItem(Byte* child,unsigned parent,const WoundProfile& rig,uint8_t mask){
    const auto p=actor(parent);const auto slot=ActorLifetime::slotOf(child);
    if(slot>=64||p[0x282a]!=0||p[0x288c]>=32||child[0x282a]!=2||child[0x283c]!=parent||
       ownerOf(child[0x2832])!=parent||!detachedArmBone(rig,child[0x283f],mask))return false;
    const auto registry=base+0xdf62e0+p[0x288c]*32;
    for(unsigned member:{0u,1u})if(registry[4+member]==slot&&
        at<uint16_t>(registry,14+member*2)==at<uint16_t>(child,0x2810))return true;
    return false;
}
static void retireDetachedItems(unsigned parent,const WoundProfile& rig,unsigned transferringClaw=64){
    if(!requestChildMode||!ownerOf)return;
    const auto p=actor(parent);if(p[0x282a]!=0||p[0x288c]>=32)return;
    const auto generation=ActorLifetime::generation(parent);const auto index=p[0x288c];
    const auto resource=at<uintptr_t>(p,0x26d0),model=at<uintptr_t>(p,0x26e8);
    const auto kind=at<uint16_t>(p,0x2810);auto registry=base+0xdf62e0+index*32;
    for(unsigned member:{0u,1u}){
        const auto mask=woundMask(parent);const unsigned slot=registry[4+member];
        if(!mask||slot>=64||slot==transferringClaw||!ownedDetachedItem(actor(slot),parent,rig,mask)||
           detachedItemLease(actor(slot),parent,rig,mask))continue;
        auto child=actor(slot);auto& lease=detachedItems[slot];
        lease={generation,ActorLifetime::generation(slot),parent,index,child[0x283f],
            at<uint16_t>(child,0x2810),resource,model};
        const auto result=requestChildMode(static_cast<uint8_t>(parent),4,static_cast<uint16_t>(member));
        if(result>=255&&registry[4+member]==slot)lease={}; // Native refusal may be retried, never forced.
        if(ActorLifetime::generation(parent)!=generation||p[0x288c]!=index||p[0x282a]!=0||
           at<uint16_t>(p,0x2810)!=kind||at<uintptr_t>(p,0x26d0)!=resource||at<uintptr_t>(p,0x26e8)!=model)return;
    }
}
