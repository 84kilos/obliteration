#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstddef>

namespace ActorLifetime {
// A native record reset is an identity boundary even if every pointer, health
// index and kind is reused. Do not infer a generation from HP or a pose timer.
inline unsigned char* image=nullptr;
inline std::array<std::atomic<uint64_t>,64> serials{};
inline void initialize(unsigned char* base){image=base;}
inline unsigned slotOf(const unsigned char* actor){
    if(!image||!actor)return 64;
    const auto first=reinterpret_cast<uintptr_t>(image)+0xcc0ab0u;
    const auto address=reinterpret_cast<uintptr_t>(actor);
    if(address<first||address-first>=64u*0x2890u||(address-first)%0x2890u)return 64;
    return static_cast<unsigned>((address-first)/0x2890u);
}
inline uint64_t generation(unsigned slot){
    return slot<serials.size()?serials[slot].load(std::memory_order_acquire):0;
}
inline void observeReset(const unsigned char* actor){
    const auto slot=slotOf(actor);
    if(slot<serials.size())serials[slot].fetch_add(1,std::memory_order_acq_rel);
}
}
