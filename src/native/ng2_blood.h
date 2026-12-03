#pragma once
#include <array>
#include <cstdint>
#include "wound_surface.h"
struct ID3D11Device;
struct ID3D11Buffer;

namespace Ng2Blood {
using Byte = unsigned char;
using Terrain = uint8_t(*)(Byte*,const float*,const float*,float*,float*,void*,void*);
using Anchor = bool(*)(unsigned,uint64_t,uintptr_t,unsigned,float*);
using Logger = void(*)(const char*);
enum Prop : unsigned {
    NoProp, Blade, Kunai, Shuriken, AriochChainsaw,
    MechBlade21, MechBlade22, MechBlade23, MechBlade24, MechBlade25, MechBlade26, ChainsawOptic, PropCount
};
struct PropView {Prop kind=NoProp;std::array<float,16> transform{};};
struct PropScene {std::array<PropView,64> objects{};unsigned count=0;};

void initialize(Byte* image,const wchar_t* directory,Terrain terrain,Anchor anchor,Logger logger);
// Move hook setup into loading when the world worker and shaders are resident.
// The normal gameplay readiness check covers the remaining launch paths.
void prepareWorldRenderer();
void registerWoundSurface(ID3D11Buffer* vertices,ID3D11Buffer* indices,unsigned count,WoundSurface::Palette);
bool queueSamuraiCap(unsigned key,bool color,ID3D11Device*,ID3D11Buffer*,ID3D11Buffer*,
                     unsigned count,const float* matrix,float opacity);
void cut(unsigned slot,uint64_t generation,uintptr_t model,unsigned node,
         const float* cutPosition,const float* anchorMatrix,bool repeat=false,
         const float* surfaceNormal=nullptr,bool crushed=false,bool green=false);
void grappleSpray(const float* origin,const float* direction,unsigned interpolation);
void grappleFlash(const float* origin);
void grappleBlast(const float* origin);
enum class SurfaceShock : unsigned { SamuraiTakeoff, CatLanding, Count };
void surfaceShock(Byte* owner,const float* jointPosition,SurfaceShock style);
void equipmentSparks(const float* transform,float bladeOffset,bool saw,bool impact=false);
bool shurikenAvailable();
bool propLoaded(Prop kind);
bool equipmentRendererReady();
void update(Byte* player,uint64_t generation,bool gameplayView,const PropScene& props={});
void publishView(bool gameplayView);
// Returns a reference to the verified world device for immutable cap buffers.
ID3D11Device* acquireWorldDevice();
}
