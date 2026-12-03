#pragma once
#include <windows.h>
#include <cstddef>
#include <cstdint>

namespace NativeMemory {
struct ReadableRegion {
    uintptr_t begin=0;
    size_t size=0;
    size_t available(const void* address) const {
        const auto position=reinterpret_cast<uintptr_t>(address);
        if(position<begin)return 0;
        const auto offset=position-begin;
        return offset<size?size-offset:0;
    }
};
inline ReadableRegion readableRegion(const void* address){
    MEMORY_BASIC_INFORMATION region{};
    if(!address||!VirtualQuery(address,&region,sizeof(region))||region.State!=MEM_COMMIT||
       (region.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return {};
    return {reinterpret_cast<uintptr_t>(region.BaseAddress),region.RegionSize};
}
inline size_t readableBytes(const void* address){
    return readableRegion(address).available(address);
}
}
