#pragma once
#include <array>
#include <cstdint>
namespace OtCamera {
using Byte=unsigned char;
using Logger=void(*)(const char*);
using ShotVisibility=float(*)(const std::array<float,3>&,const std::array<float,3>&);
struct PairState {
    uint64_t stamp=0,grappleSequence=0;float frame=0;
    std::array<float,16> basis{};
    std::array<float,3> origin{};
    unsigned sourceAction=1218;
    unsigned phaseEnd=0;
    bool continuous=false;
    ShotVisibility shotVisibility=nullptr;
};
using PairReader=bool(*)(PairState&);
using Collision=void(*)(Byte*);
using Publisher=uint64_t(*)(uint32_t);
void initialize(Byte* image,const wchar_t* directory,PairReader reader,Logger logger);
void collision(Byte* view,Collision original);
uint64_t publish(uint32_t index,Publisher original);
}
