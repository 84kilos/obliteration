#pragma once
#include <cstddef>
#include <cstdint>

namespace OtAudio {
using Logger=void(*)(const char*);
void initialize(const wchar_t* directory,Logger logger);
void shutdown();
void update();
void cancel(uint64_t owner);
void sustainChainsaw(unsigned slot,uint64_t generation);
void stopChainsaw(unsigned slot,bool playRelease=false);
void stopChainsaws();
void advance(unsigned action,unsigned role,float frame,uint64_t owner,std::size_t& next,
             unsigned firstFrame=1);
void sever(unsigned action,unsigned frame,uint64_t owner);
}
